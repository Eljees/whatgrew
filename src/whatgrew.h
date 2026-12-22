#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace whatgrew {

namespace fs = std::filesystem;

/// A folder, or a file of at least 1 MB. Smaller files are only counted in their folder.
struct Node {
    std::string name; // UTF-8
    bool file = false;
    bool unreadable = false;
    int64_t own = 0;    // bytes of the file, or of the small files right in the folder
    int64_t total = 0;  // with everything below
    int64_t recent = 0; // bytes of files that are new or changed since the day asked for
    std::vector<std::unique_ptr<Node>> children;
};

struct Snapshot {
    std::string root;
    int64_t time = 0; // seconds since 1970
    int64_t files = 0;
    int64_t unreadable = 0;
    Node top;
};

constexpr int64_t kOwnEntry = 1 << 20;

// scan.cpp
Snapshot scan(const fs::path& root, int64_t recent_since = 0);
void add_up(Node& node);
std::string utf8(const fs::path& path);

// snapshot.cpp
void save(const Snapshot& snapshot, const fs::path& file);
Snapshot load(const fs::path& file); // throws std::runtime_error
/// All snapshots of this folder, oldest first.
std::vector<fs::path> snapshots(const fs::path& store, const std::string& root);
fs::path snapshot_name(const fs::path& store, const std::string& root, int64_t time);

// compare.cpp
struct Change {
    std::string path;
    int64_t bytes = 0;
    int64_t files = 0; // more than one: that many big files right in this folder
    bool fresh = false, gone = false;
    bool others = false; // only what the other lines do not tell already
};
struct Changes {
    std::vector<Change> list; // biggest growth first, then what became smaller
    int64_t total = 0;
    int64_t rest = 0; // the sum of everything too small for the list
    int64_t skipped = 0; // folders that could be read only one of the two times
};
Changes compare(const Snapshot& before, const Snapshot& now, int64_t min);
Changes recent(const Snapshot& now, int64_t min);
/// Largest positive net change of an immediate subfolder, excluding unreadable data.
std::optional<Change> largest_folder_growth(const Snapshot& before, const Snapshot& now);

// words.cpp
extern bool turkish;
std::string text(const char* en, const char* tr);
std::string size(int64_t bytes);
std::optional<int64_t> parse_size(const std::string& text);
/// What a well-known place is, and how to make it smaller safely.
std::string hint(const std::string& path);

} // namespace whatgrew
