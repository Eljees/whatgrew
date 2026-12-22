#include "whatgrew.h"

#include <algorithm>
#include <limits>
#include <map>

namespace whatgrew {
namespace {

#ifdef _WIN32
constexpr char kSlash = '\\';
#else
constexpr char kSlash = '/';
#endif

std::string join(const std::string& folder, const std::string& name) {
    return !folder.empty() && folder.back() == kSlash ? folder + name : folder + kSlash + name;
}

/// Every byte of growth is told exactly once, as deep in the tree as it is still worth a line.
class Walk {
public:
    Walk(Changes& out, int64_t min) : out_(out), min_(min) {}

    /// Returns how many bytes are explained by lines in the list.
    int64_t compare(const Node* before, const Node* now, const std::string& path, bool top) {
        if (before && now && before->unreadable != now->unreadable) {
            out_.skipped++;
            // what cannot be compared is taken out of the sums above
            hidden_ += now->total - before->total;
            return now->total - before->total;
        }
        const int64_t delta = (now ? now->total : 0) - (before ? before->total : 0);
        if (!top && (!before || !now)) return add(path, delta, 0, !before, !now);
        if ((before ? before : now)->file) return add(path, delta, 0, false, false);
        std::map<std::pair<std::string, bool>, std::pair<const Node*, const Node*>> pairs;
        for (const auto& child : before->children) pairs[{child->name, child->file}].first = child.get();
        for (const auto& child : now->children) pairs[{child->name, child->file}].second = child.get();
        const size_t start = out_.list.size();
        int64_t told = 0;
        for (const auto& [key, pair] : pairs) told += compare(pair.first, pair.second, join(path, key.first), false);
        return told + rest(path, delta, told, start, top);
    }

    int64_t recent(const Node& node, const std::string& path, bool top) {
        if (node.recent < min_) return 0;
        // almost everything in it is new: one line for all of it
        if (node.file || (!top && node.recent >= node.total / 10 * 9)) return add(path, node.recent, 0, false, false);
        const size_t start = out_.list.size();
        int64_t told = 0;
        for (const auto& child : node.children) told += recent(*child, join(path, child->name), false);
        return told + rest(path, node.recent, told, start, top);
    }

    int64_t hidden() const { return hidden_; }

private:
    int64_t add(const std::string& path, int64_t bytes, int64_t files, bool fresh, bool gone) {
        if (bytes < min_ && -bytes < min_) return 0;
        out_.list.push_back({path, bytes, files, fresh, gone, false});
        return bytes;
    }

    /// Joins many files of one folder to one line, and adds what no child explains.
    int64_t rest(const std::string& path, int64_t delta, int64_t told, size_t start, bool top) {
        for (const int sign : {1, -1}) {
            const auto direct = [&](const Change& c) {
                return c.files == 0 && (c.bytes > 0) == (sign > 0) && c.path.size() > path.size() && c.path.find(kSlash, path.size() + 1) == std::string::npos;
            };
            const auto from = out_.list.begin() + static_cast<std::ptrdiff_t>(start);
            const auto count = std::count_if(from, out_.list.end(), direct);
            if (count <= 3 || top) continue;
            Change sum;
            sum.path = path;
            sum.files = count;
            for (auto it = from; it != out_.list.end(); ++it) if (direct(*it)) sum.bytes += it->bytes;
            out_.list.erase(std::remove_if(from, out_.list.end(), direct), out_.list.end());
            out_.list.push_back(sum);
        }
        const int64_t left = delta - told;
        if (left < min_ && -left < min_) return 0;
        for (auto it = out_.list.begin() + static_cast<std::ptrdiff_t>(start); it != out_.list.end(); ++it) {
            if (it->path == path && (it->bytes > 0) == (left > 0)) {
                it->bytes += left;
                return left;
            }
        }
        const int64_t added = add(path, left, 0, false, false);
        out_.list.back().others = told != 0;
        return added;
    }

    Changes& out_;
    int64_t min_;
    int64_t hidden_ = 0;
};

void finish(Changes& changes, int64_t told) {
    changes.rest = changes.total - told;
    std::stable_sort(changes.list.begin(), changes.list.end(), [](const Change& a, const Change& b) {
        if ((a.bytes > 0) != (b.bytes > 0)) return a.bytes > 0;
        if (a.bytes != b.bytes) return a.bytes > 0 ? a.bytes > b.bytes : a.bytes < b.bytes;
        return a.path < b.path;
    });
}

} // namespace

Changes compare(const Snapshot& before, const Snapshot& now, int64_t min) {
    Changes out;
    Walk walk(out, min);
    const int64_t told = walk.compare(&before.top, &now.top, now.root, true);
    out.total = now.top.total - before.top.total - walk.hidden();
    finish(out, told - walk.hidden());
    return out;
}

Changes recent(const Snapshot& now, int64_t min) {
    Changes out;
    Walk walk(out, min);
    out.total = now.top.recent;
    finish(out, walk.recent(now.top, now.root, true));
    return out;
}

std::optional<Change> largest_folder_growth(const Snapshot& before, const Snapshot& now) {
    if (before.top.unreadable || now.top.unreadable) return std::nullopt;
    std::map<std::string, const Node*> old_folders;
    for (const auto& child : before.top.children) {
        if (!child->file) old_folders.emplace(child->name, child.get());
    }

    std::optional<Change> best;
    for (const auto& child : now.top.children) {
        if (child->file || child->unreadable) continue;
        const auto old = old_folders.find(child->name);
        const Node* previous = old == old_folders.end() ? nullptr : old->second;
        const std::string path = join(now.root, child->name);
        // Reuse the normal comparison's coverage rules without collecting its individual rows.
        Changes ignored;
        Walk walk(ignored, std::numeric_limits<int64_t>::max());
        walk.compare(previous, child.get(), path, false);
        const int64_t growth = child->total - (previous ? previous->total : 0) - walk.hidden();
        if (growth > 0 && (!best || growth > best->bytes || (growth == best->bytes && path < best->path))) {
            best = Change{path, growth};
        }
    }
    return best;
}

} // namespace whatgrew
