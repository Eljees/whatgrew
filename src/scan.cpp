#include "whatgrew.h"

#include <algorithm>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace whatgrew {
namespace {

using Path = fs::path::string_type;

struct Task {
    Path path;
    Node* node;
};

/// Reads folders with several threads. Every folder is written by one thread only.
class Scanner {
public:
    explicit Scanner(int64_t since) : since_(since) {}

    void run(const Path& root, Node& top) {
        prepare(root);
        tasks_.push_back({root, &top});
        const unsigned count = std::min(8u, std::max(2u, std::thread::hardware_concurrency()));
        std::vector<std::thread> threads;
        for (unsigned i = 0; i < count; i++) threads.emplace_back([this] { work(); });
        for (auto& thread : threads) thread.join();
    }

    int64_t files = 0, unreadable = 0;

private:
    void work() {
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            ready_.wait(lock, [this] { return !tasks_.empty() || busy_ == 0; });
            if (tasks_.empty()) return;
            // the newest first keeps the list short
            Task task = std::move(tasks_.back());
            tasks_.pop_back();
            busy_++;
            lock.unlock();
            std::vector<Task> found;
            int64_t count = 0;
            const bool readable = read(task, found, count);
            lock.lock();
            files += count;
            if (!readable) {
                task.node->unreadable = true;
                unreadable++;
            }
            for (auto& one : found) tasks_.push_back(std::move(one));
            busy_--;
            ready_.notify_all();
        }
    }

    void add_file(Node& folder, std::string name, int64_t bytes, bool is_recent) {
        Node* target = &folder;
        if (bytes >= kOwnEntry) {
            folder.children.push_back(std::make_unique<Node>());
            target = folder.children.back().get();
            target->name = std::move(name);
            target->file = true;
        }
        target->own += bytes;
        if (is_recent) target->recent += bytes;
    }

    Node* add_folder(Node& folder, std::string name) {
        folder.children.push_back(std::make_unique<Node>());
        folder.children.back()->name = std::move(name);
        return folder.children.back().get();
    }

#ifdef _WIN32
    void prepare(const Path&) {}

    static Path join(const Path& folder, const wchar_t* name) {
        return folder.back() == L'\\' ? folder + name : folder + L'\\' + name;
    }

    static int64_t seconds(const FILETIME& t) {
        return static_cast<int64_t>((static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10000000) - 11644473600LL;
    }

    bool read(const Task& task, std::vector<Task>& found, int64_t& count) {
        WIN32_FIND_DATAW data;
        HANDLE handle = FindFirstFileExW(join(task.path, L"*").c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (handle == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
        do {
            const std::wstring_view name = data.cFileName;
            if (name == L"." || name == L"..") continue;
            const DWORD kind = data.dwFileAttributes;
            if (kind & FILE_ATTRIBUTE_DIRECTORY) {
                // links and mount points would count things twice, folders of OneDrive are no links
                const bool link = (kind & FILE_ATTRIBUTE_REPARSE_POINT) && (data.dwReserved0 == IO_REPARSE_TAG_SYMLINK || data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
                if (!link) found.push_back({join(task.path, data.cFileName), add_folder(*task.node, utf8(data.cFileName))});
                continue;
            }
            count++;
            int64_t bytes = static_cast<int64_t>(static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow);
            if (kind & (FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) {
                // what is really on the disk, for files in the cloud this is nothing
                DWORD high = 0;
                SetLastError(NO_ERROR);
                const DWORD low = GetCompressedFileSizeW(join(task.path, data.cFileName).c_str(), &high);
                if (low != INVALID_FILE_SIZE || GetLastError() == NO_ERROR) bytes = static_cast<int64_t>(static_cast<uint64_t>(high) << 32 | low);
            }
            const bool is_recent = since_ && std::max(seconds(data.ftCreationTime), seconds(data.ftLastWriteTime)) >= since_;
            add_file(*task.node, bytes >= kOwnEntry ? utf8(data.cFileName) : std::string(), bytes, is_recent);
        } while (FindNextFileW(handle, &data));
        const bool complete = GetLastError() == ERROR_NO_MORE_FILES;
        FindClose(handle);
        return complete;
    }
#else
    dev_t device_ = 0;
    std::set<std::pair<dev_t, ino_t>> links_;
    std::mutex links_mutex_;

    void prepare(const Path& root) {
        struct stat info;
        if (stat(root.c_str(), &info) == 0) device_ = info.st_dev;
    }

    bool read(const Task& task, std::vector<Task>& found, int64_t& count) {
        DIR* folder = opendir(task.path.c_str());
        if (!folder) return errno == ENOENT;
        for (;;) {
            errno = 0;
            const dirent* entry = readdir(folder);
            if (!entry) break;
            const std::string name = entry->d_name;
            if (name == "." || name == "..") continue;
            struct stat info;
            if (fstatat(dirfd(folder), name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) continue;
            if (S_ISDIR(info.st_mode)) {
                // other disks and /proc are not part of this one
                if (info.st_dev == device_) found.push_back({task.path.back() == '/' ? task.path + name : task.path + '/' + name, add_folder(*task.node, name)});
                continue;
            }
            count++;
            if (info.st_nlink > 1) {
                std::lock_guard<std::mutex> lock(links_mutex_);
                if (!links_.insert({info.st_dev, info.st_ino}).second) continue;
            }
            add_file(*task.node, name, static_cast<int64_t>(info.st_blocks) * 512, since_ && info.st_ctime >= since_);
        }
        const bool complete = errno == 0;
        closedir(folder);
        return complete;
    }
#endif

    int64_t since_;
    std::deque<Task> tasks_;
    std::mutex mutex_;
    std::condition_variable ready_;
    int busy_ = 0;
};

} // namespace

std::string utf8(const fs::path& path) {
#ifdef _WIN32
    const std::wstring& wide = path.native();
    if (wide.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), length, nullptr, nullptr);
    return out;
#else
    return path.native();
#endif
}

void add_up(Node& node) {
    node.total = node.own;
    for (auto& child : node.children) {
        add_up(*child);
        node.total += child->total;
        node.recent += child->recent;
    }
}

Snapshot scan(const fs::path& root, int64_t recent_since) {
    fs::path full = fs::canonical(root);
    if (!fs::is_directory(full)) throw fs::filesystem_error("not a folder", root, std::make_error_code(std::errc::not_a_directory));
    Snapshot snapshot;
    snapshot.root = utf8(full);
    snapshot.time = static_cast<int64_t>(std::time(nullptr));
    Path start = full.native();
#ifdef _WIN32
    // allows paths longer than 260 characters
    if (start.rfind(L"\\\\", 0) == 0) start = L"\\\\?\\UNC\\" + start.substr(2);
    else start = L"\\\\?\\" + start;
#endif
    Scanner scanner(recent_since);
    scanner.run(start, snapshot.top);
    snapshot.files = scanner.files;
    snapshot.unreadable = scanner.unreadable;
    add_up(snapshot.top);
    return snapshot;
}

} // namespace whatgrew
