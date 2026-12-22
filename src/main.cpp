#include "whatgrew.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iostream>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using namespace whatgrew;

namespace {

constexpr size_t kKeep = 20;

const char* kHelp = R"(whatgrew: tells what fills your disk

  whatgrew [FOLDER]            what grew since the last time, and remember today
  whatgrew [FOLDER] --days 7   what is new or changed in the last 7 days
  whatgrew [FOLDER] --history  show saved totals and biggest-growing subfolder

  --since DAYS   compare with the state of at least that many days ago
  --min SIZE     smallest growth worth a line, 50M at first
  --no-save      do not remember today
  --en, --tr     language
  --version

Without FOLDER it looks at the disk of Windows, or at your home folder on Linux and macOS.
It only reads. The only thing it writes is its own memory: )";

fs::path environment(const char* name) {
#ifdef _WIN32
    const std::wstring wide(name, name + std::char_traits<char>::length(name));
    const wchar_t* value = _wgetenv(wide.c_str());
    return value ? fs::path(value) : fs::path();
#else
    const char* value = std::getenv(name);
    return value ? fs::path(value) : fs::path();
#endif
}

fs::path store() {
    const fs::path own = environment("WHATGREW_HOME");
    if (!own.empty()) return own;
#ifdef _WIN32
    return environment("LOCALAPPDATA") / "whatgrew";
#else
    const fs::path data = environment("XDG_DATA_HOME");
    return (data.empty() ? environment("HOME") / ".local" / "share" : data) / "whatgrew";
#endif
}

std::string date(int64_t time) {
    const std::time_t t = static_cast<std::time_t>(time);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char out[32];
    std::strftime(out, sizeof out, "%Y-%m-%d %H:%M", &local);
    return out;
}

std::string one_line(const std::string& path) {
    std::string out;
    for (char c : path) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

void print_history(const fs::path& folder) {
    const std::string root = utf8(fs::weakly_canonical(fs::absolute(folder)));
    std::optional<Snapshot> before;
    for (const auto& file : snapshots(store(), root)) {
        try {
            Snapshot current = load(file);
            std::cout << date(current.time) << "  " << size(current.top.total);
            if (before) {
                const auto best = largest_folder_growth(*before, current);
                if (best) std::cout << "  +" << size(best->bytes) << "  " << one_line(best->path);
                else std::cout << text("  No subfolder grew", "  Hiçbir alt klasör büyümedi");
            }
            std::cout << "\n";
            before = std::move(current);
        } catch (const std::runtime_error& error) {
            std::cerr << "whatgrew: " << error.what() << "\n";
        }
    }
    if (!before) std::cout << text("No saved snapshots.", "Kayıtlı durum yok.") << "\n";
}

void print(const Changes& changes, bool sign) {
    bool smaller = false;
    size_t shown = 0;
    for (const auto& change : changes.list) {
        if (change.bytes < 0 && !smaller) {
            smaller = true;
            shown = 0;
            std::cout << "\n" << text("Smaller now:", "Küçülenler:") << "\n";
        }
        if (++shown > (smaller ? 5u : 20u)) continue;
        std::string amount = (sign ? change.bytes < 0 ? "-" : "+" : "") + size(change.bytes);
        std::cout << std::string(amount.size() < 9 ? 9 - amount.size() : 0, ' ') << amount << "  " << change.path;
        if (change.files > 1) std::cout << "  (" << change.files << " " << text("things in it", "şey içinde") << ")";
        if (change.others) std::cout << "  (" << text("the rest in it", "içindeki geri kalanlar") << ")";
        if (change.fresh) std::cout << "  (" << text("new", "yeni") << ")";
        if (change.gone) std::cout << "  (" << text("gone", "silinmiş") << ")";
        std::cout << "\n";
        const std::string about = change.bytes > 0 ? hint(change.path) : std::string();
        if (!about.empty()) std::cout << "           " << about << "\n";
    }
}

int run(const std::vector<fs::path>& args) {
    fs::path folder;
    int64_t min = 50LL << 20, days = 0, since = 0;
    bool remember = true, history = false, custom_min = false;
    for (size_t i = 0; i < args.size(); i++) {
        const std::string arg = utf8(args[i]);
        if (arg == "--en" || arg == "--tr") { turkish = arg == "--tr"; continue; }
        if (arg == "--no-save") { remember = false; continue; }
        if (arg == "--history") { history = true; continue; }
        if (arg == "--version") { std::cout << "whatgrew 0.1.0\n"; return 0; }
        if (arg == "--help" || arg == "-h") { std::cout << kHelp << utf8(store()) << "\n"; return 0; }
        if (arg == "--min" || arg == "--days" || arg == "--since") {
            const auto value = i + 1 < args.size() ? parse_size(utf8(args[++i])) : std::nullopt;
            if (!value || *value < 1 || (arg != "--min" && *value > 36500)) { std::cerr << "whatgrew: " << arg << text(" needs a number", " bir sayı ister") << "\n"; return 2; }
            (arg == "--min" ? min : arg == "--days" ? days : since) = *value;
            custom_min |= arg == "--min";
            continue;
        }
        if (arg.rfind("--", 0) == 0 || !folder.empty()) { std::cerr << "whatgrew: " << text("what is ", "bu ne: ") << arg << "? --help\n"; return 2; }
        folder = args[i];
    }
#ifdef _WIN32
    if (folder.empty()) folder = environment("SystemDrive") / L"\\";
    else if (folder.native().size() == 2 && folder.native()[1] == L':') folder += L"\\";
#else
    if (folder.empty()) folder = environment("HOME");
#endif
    if (history) {
        if (days || since || custom_min) {
            std::cerr << "whatgrew: " << text("--history cannot be combined with --days, --since or --min", "--history; --days, --since veya --min ile birlikte kullanılamaz") << "\n";
            return 2;
        }
        print_history(folder);
        return 0;
    }
    std::cerr << text("Reading ", "Okunuyor: ") << utf8(folder) << " ..." << std::endl;
    const auto started = std::chrono::steady_clock::now();
    const Snapshot now = scan(folder, days ? static_cast<int64_t>(std::time(nullptr)) - days * 86400 : 0);
    const auto took = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count();
    std::cout << now.root << ": " << size(now.top.total) << ", " << now.files << text(" files, read in ", " dosya, okuma süresi ") << took << " s\n";
    if (now.unreadable) std::cout << now.unreadable << text(" folders could not be read. As administrator or root you see more.", " klasör okunamadı. Yönetici olarak daha fazlasını görürsün.") << "\n";
    std::cout << "\n";

    if (days) {
        const Changes changes = recent(now, min);
        std::cout << text("New or changed in the last ", "Son ") << days << text(" days: ", " günde yeni ya da değişmiş: ") << size(changes.total) << "\n";
        print(changes, false);
        std::cout << text("\nThis is no growth yet: a changed file was perhaps just as big before.", "\nBu henüz büyüme değil: değişen bir dosya önceden de bu kadar büyük olabilir.") << "\n";
    }

    const fs::path home = store();
    auto all = snapshots(home, now.root);
    std::optional<Snapshot> before;
    // the newest one that is old enough and whole
    for (auto it = all.rbegin(); it != all.rend() && !before && !days; ++it) {
        try {
            Snapshot old = load(*it);
            if (old.time <= now.time - since * 86400) before = std::move(old);
        } catch (const std::runtime_error& error) {
            std::cerr << "whatgrew: " << error.what() << "\n";
        }
    }
    if (before) {
        const Changes changes = compare(*before, now, min);
        std::cout << text("Since ", "Şu zamandan beri: ") << date(before->time) << ": " << (changes.total < 0 ? "-" : "+") << size(changes.total) << "\n";
        print(changes, true);
        if (changes.rest >= min / 2 || -changes.rest >= min / 2) std::cout << "\n" << text("Many small changes together: ", "Çok sayıda küçük değişiklik, toplam: ") << (changes.rest < 0 ? "-" : "+") << size(changes.rest) << "\n";
        if (changes.list.empty()) std::cout << text("No place grew by ", "Hiçbir yer şu kadar büyümedi: ") << size(min) << text(" or more.", ".") << "\n";
        if (changes.skipped) std::cout << changes.skipped << text(" folders could be read only one of the two times and are left out.", " klasör iki seferden yalnızca birinde okunabildi, hesaba katılmadı.") << "\n";
    } else if (!days) {
        std::cout << (since ? text("There is no state that old yet.", "O kadar eski bir kayıt henüz yok.") : text("This is the first time, there is nothing to compare with yet.", "Bu ilk sefer, henüz karşılaştıracak bir şey yok.")) << "\n"
                  << text("Run it again in some days. Until then, this shows what is new:  whatgrew --days 7", "Birkaç gün sonra yeniden çalıştır. O zamana kadar yenileri şu gösterir:  whatgrew --days 7") << "\n";
    }
    if (remember) {
        save(now, snapshot_name(home, now.root, now.time));
        all = snapshots(home, now.root);
        std::error_code ignored;
        for (size_t i = 0; i + kKeep < all.size(); i++) fs::remove(all[i], ignored);
    }
    return 0;
}

int guarded(const std::vector<fs::path>& args) {
    try {
        return run(args);
    } catch (const std::exception& error) {
        std::cerr << "whatgrew: " << error.what() << "\n";
        return 2;
    }
}

} // namespace

#ifdef _WIN32
int wmain(int count, wchar_t** values) {
    SetConsoleOutputCP(CP_UTF8);
    turkish = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH;
    return guarded(std::vector<fs::path>(values + 1, values + count));
}
#else
int main(int count, char** values) {
    for (const char* name : {"LANG", "LC_MESSAGES", "LC_ALL"}) {
        const char* value = std::getenv(name);
        if (value && *value) turkish = std::string(value).rfind("tr", 0) == 0;
    }
    return guarded(std::vector<fs::path>(values + 1, values + count));
}
#endif
