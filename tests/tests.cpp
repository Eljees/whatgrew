#include "../src/whatgrew.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

#ifndef _WIN32
#include <unistd.h>
#endif

using namespace whatgrew;

static int checks = 0, failed = 0;

template <class A, class B> static void same(const A& wanted, const B& got, const std::string& what) {
    checks++;
    if (wanted == got) return;
    failed++;
    std::cout << "FAILED " << what << "\n  wanted " << wanted << "\n  got    " << got << "\n";
}

static void fill(const fs::path& file, int64_t bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    const std::string block(1 << 16, 'x');
    for (int64_t left = bytes; left > 0; left -= static_cast<int64_t>(block.size())) out.write(block.data(), static_cast<std::streamsize>(std::min<int64_t>(left, static_cast<int64_t>(block.size()))));
}

constexpr int64_t MB = 1 << 20;

/// "+5 a/b new" for every line, sizes in MB, paths without the root.
static std::string lines(const Changes& changes, const std::string& root) {
    std::string out;
    for (const auto& c : changes.list) {
        std::string path = c.path.size() > root.size() ? c.path.substr(root.size() + 1) : ".";
        for (char& letter : path) if (letter == '\\') letter = '/';
        out += (out.empty() ? "" : ", ") + std::string(c.bytes < 0 ? "-" : "+") + std::to_string(((c.bytes < 0 ? -c.bytes : c.bytes) + MB / 2) / MB) + " " + path + (c.files ? " x" + std::to_string(c.files) : "") + (c.fresh ? " new" : "") + (c.gone ? " gone" : "") + (c.others ? " rest" : "");
    }
    return out;
}

int main() {
    const fs::path base = fs::canonical(fs::temp_directory_path()) / ("whatgrew-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path root = base / "disk", store = base / "store";
    const std::string top = utf8(root);

    fill(root / "docs" / "letter.txt", 1000);
    fill(root / "docs" / "big.bin", 5 * MB);
    fill(root / "old" / "a.bin", 20 * MB);
    fill(root / "logs" / "app.log", 3 * MB);
    for (int i = 0; i < 30; i++) fill(root / "cache" / ("d" + std::to_string(i)) / "x", 1000);
    const fs::path strange = root / fs::u8path(u8"şarkı ğ 日本");
    fill(strange / "one", 2 * MB);
#ifndef _WIN32
    fill(root / "line\nbreak\\" / "one", 2 * MB);
#endif
    const Snapshot first = scan(root);
#ifdef _WIN32
    same(30 * MB + 31000, first.top.total, "sum");
#else
    // blocks on the disk, a little more than the bytes in the files
    same(true, first.top.total >= 32 * MB + 31000 && first.top.total < 33 * MB, "sum " + std::to_string(first.top.total));
#endif
    same(0, first.unreadable, "all readable");

    save(first, snapshot_name(store, first.root, first.time));
    same(size_t(1), snapshots(store, first.root).size(), "one snapshot");
    same(size_t(0), snapshots(store, first.root + "x").size(), "not for other folders");
    const Snapshot loaded = load(snapshots(store, first.root)[0]);
    same(first.root, loaded.root, "root comes back");
    same(first.top.total, loaded.top.total, "sum comes back");
    same(std::string(), lines(compare(loaded, first, 1), top), "a saved state equals itself, strange names too");

    fill(root / "logs" / "app.log", 40 * MB);
    for (int i = 0; i < 30; i++) fill(root / "cache" / ("d" + std::to_string(i)) / "y", 900 * 1024);
    fill(root / "game" / "data" / "1.pak", 30 * MB);
    fill(root / "game" / "data" / "2.pak", 30 * MB);
    for (int i = 0; i < 5; i++) fill(root / "docs" / ("photo" + std::to_string(i)), 11 * MB);
    fill(strange / "one", 14 * MB);
    fs::remove_all(root / "old");
    const Snapshot second = scan(root);
    const Changes changes = compare(loaded, second, 10 * MB);
    same("+60 game new, +55 docs x5, +37 logs/app.log, +26 cache, +12 " + utf8(strange.filename()) + "/one, -20 old gone", lines(changes, top), "changes");
    int64_t sum = changes.rest;
    for (const auto& c : changes.list) sum += c.bytes;
    same(changes.total, sum, "every byte is told once");
    same(second.top.total - first.top.total, changes.total, "total");
    same("-60 game gone", lines(compare(second, loaded, 10 * MB), top).substr(lines(compare(second, loaded, 10 * MB), top).find("-60"), 13), "the other way round");
    const auto biggest = largest_folder_growth(loaded, second);
    same(utf8(root / "game"), biggest ? biggest->path : "", "history picks the largest-growing immediate folder");
    same(60 * MB, biggest ? biggest->bytes : -1, "history shows its net growth");
    same(false, largest_folder_growth(loaded, first).has_value(), "history has no winner if nothing changes");

    // what is new, without an older state
    const Snapshot dated = scan(root, second.time - 3600);
    same(dated.top.total, dated.top.recent, "everything is from today");
#ifndef _WIN32
    const Snapshot later = scan(root, second.time + 3600);
    same(int64_t(0), later.top.recent, "nothing is from tomorrow");
#endif
    same("+60 docs, +60 game, +40 logs, +26 cache, +14 " + utf8(strange.filename()), lines(recent(dated, 10 * MB), top), "new things");

    // small things next to a big one
    for (int i = 0; i < 20; i++) fill(root / "mixed" / ("small" + std::to_string(i)), 900 * 1024);
    fill(root / "mixed" / "big", 2 * MB);
    const Snapshot third = scan(root);
    for (int i = 0; i < 20; i++) fill(root / "mixed" / ("more" + std::to_string(i)), 900 * 1024);
    fill(root / "mixed" / "big", 32 * MB);
    same("+30 mixed/big, +18 mixed rest", lines(compare(third, scan(root), 10 * MB), top), "the rest of a folder");

    // links must not count twice
    const int64_t plain = scan(root).top.total;
    std::error_code error;
    fs::create_directory_symlink(root / "game", root / "link", error);
    if (!error) same(plain, scan(root).top.total, "link to a folder");
    fs::create_directory_symlink(root, root / "loop", error);
    if (!error) same(plain, scan(root).top.total, "link in a circle");
#ifndef _WIN32
    fs::create_hard_link(root / "game" / "data" / "1.pak", root / "game" / "data" / "same.pak");
    same(plain, scan(root).top.total, "second name of a file");
    { std::ofstream(root / "holes").close(); fs::resize_file(root / "holes", 500 * MB); }
    same(true, scan(root).top.total < plain + MB, "a file with holes takes no space");

    if (geteuid() != 0) {
        const Snapshot before = scan(root);
        fs::permissions(root / "game", fs::perms::none);
        const Snapshot blind = scan(root);
        fs::permissions(root / "game", fs::perms::owner_all);
        same(1, blind.unreadable, "one folder cannot be read");
        const Changes half = compare(before, blind, MB);
        same(std::string(), lines(half, top), "a folder that cannot be read is not gone");
        same(1, half.skipped, "but it is mentioned");
        same(int64_t(0), half.total, "and it is not in the sum");
        same(false, largest_folder_growth(blind, before).has_value(), "restored visibility is not growth");
    }
#endif

    // History ranks folders by net (not individual file) growth and ignores root-level files.
    Snapshot old_history, new_history;
    old_history.root = new_history.root = top;
    const auto child = [](Node& parent, const std::string& name, int64_t own, bool file = false, bool unreadable = false) -> Node& {
        parent.children.push_back(std::make_unique<Node>());
        auto& node = *parent.children.back();
        node.name = name;
        node.own = own;
        node.file = file;
        node.unreadable = unreadable;
        return node;
    };
    Node& old_docs = child(old_history.top, "docs", 0);
    child(old_docs, "old-file", 50 * MB, true);
    child(old_docs, "formerly-hidden", 0, false, true);
    Node& new_docs = child(new_history.top, "docs", 0);
    child(new_docs, "new-file", 55 * MB, true);
    child(new_docs, "formerly-hidden", 80 * MB);
    child(new_history.top, "cache", 10 * MB);
    child(new_history.top, "backup", 10 * MB);
    child(new_history.top, "root-file", 200 * MB, true);
    add_up(old_history.top);
    add_up(new_history.top);
    const auto ranked = largest_folder_growth(old_history, new_history);
    same(utf8(root / "backup"), ranked ? ranked->path : "", "history ignores unreadable data and breaks ties by path");
    same(10 * MB, ranked ? ranked->bytes : -1, "history excludes the largest individual file");

    // very long paths
    fs::path deep = root;
    for (int i = 0; i < 12; i++) deep /= std::string(40, static_cast<char>('a' + i));
#ifdef _WIN32
    const fs::path real = fs::path(L"\\\\?\\" + deep.native());
#else
    const fs::path real = deep;
#endif
    const int64_t shallow = scan(root).top.total;
    fill(real / "file", 3 * MB);
    same(true, scan(root).top.total >= shallow + 3 * MB, "very long path");

    // damaged snapshots
    const fs::path file = snapshots(store, first.root)[0];
    const auto length = fs::file_size(file);
    const auto refused = [&](const std::string& what) {
        bool thrown = false;
        try { load(file); } catch (const std::runtime_error&) { thrown = true; }
        same(true, thrown, what);
    };
    fs::resize_file(file, length / 2);
    refused("half a snapshot");
    { std::ofstream(file) << "whatgrew 1\n1 1 0 /x\n0 d 0 \n5 d 1 a\nend\n"; }
    refused("a child without a parent");
    { std::ofstream(file) << "hello"; }
    refused("another file");
    { std::ofstream(file) << ""; }
    refused("an empty file");

    same("50 MB", size(50 * MB), "size");
    same("1.5 GB", size(1536 * MB), "size with a dot");
    same(50 * MB, parse_size("50M").value_or(-1), "50M");
    same(1536 * MB, parse_size("1.5 gb").value_or(-1), "1.5 gb");
    same(false, parse_size("x").has_value() || parse_size("5q").has_value() || parse_size("-1").has_value() || parse_size("").has_value() || parse_size("nan").has_value(), "no sizes");
    same(true, hint("C:\\hiberfil.sys").find("powercfg") != std::string::npos, "hint for a file");
    same(true, hint("C:\\Windows\\WinSxS\\Backup").find("DISM") != std::string::npos, "hint for a folder");
    same(true, hint("/var/log/journal").find("journalctl") != std::string::npos, "the closer hint wins");
    same(std::string(), hint("/home/me/windows/photos"), "no hint");

#ifdef _WIN32
    fs::remove_all(fs::path(L"\\\\?\\" + base.native()), error);
#else
    fs::remove_all(base, error);
#endif
    std::cout << checks << " checks, " << failed << " failed\n";
    return failed ? 1 : 0;
}
