#include "whatgrew.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

// One line for each folder and big file: how deep, what, bytes, name. A child follows its parent.

namespace whatgrew {
namespace {

std::string escape(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

std::string unescape(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '\\' || i + 1 == text.size()) { out += text[i]; continue; }
        const char c = text[++i];
        out += c == 'n' ? '\n' : c == 'r' ? '\r' : c;
    }
    return out;
}

void write(std::ostream& out, const Node& top) {
    std::vector<std::pair<const Node*, int>> todo{{&top, 0}};
    while (!todo.empty()) {
        const auto [node, depth] = todo.back();
        todo.pop_back();
        out << depth << ' ' << (node->file ? 'f' : node->unreadable ? 'x' : 'd') << ' ' << node->own << ' ' << escape(node->name) << '\n';
        for (const auto& child : node->children) todo.push_back({child.get(), depth + 1});
    }
}

/// The same folder gives the same name, also when it is written in other letters on Windows.
std::string key(std::string root) {
#ifdef _WIN32
    for (char& c : root) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
#endif
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : root) hash = (hash ^ c) * 1099511628211ULL;
    std::string out;
    for (int i = 0; i < 16; i++, hash >>= 4) out += "0123456789abcdef"[hash & 15];
    return out;
}

} // namespace

fs::path snapshot_name(const fs::path& store, const std::string& root, int64_t time) {
    std::string number = std::to_string(time);
    number.insert(0, number.size() < 12 ? 12 - number.size() : 0, '0');
    return store / (key(root) + "-" + number + ".txt");
}

std::vector<fs::path> snapshots(const fs::path& store, const std::string& root) {
    std::vector<fs::path> out;
    if (!fs::exists(store)) return out;
    const std::string start = key(root) + "-";
    for (const auto& entry : fs::directory_iterator(store)) {
        const std::string name = utf8(entry.path().filename());
        if (name.rfind(start, 0) == 0 && entry.path().extension() == ".txt") out.push_back(entry.path());
    }
    std::sort(out.begin(), out.end());
    return out;
}

void save(const Snapshot& snapshot, const fs::path& file) {
    fs::create_directories(file.parent_path());
    fs::path half = file;
    half += ".half";
    {
        std::ofstream out(half, std::ios::binary);
        out << "whatgrew 1\n" << snapshot.time << ' ' << snapshot.files << ' ' << snapshot.unreadable << ' ' << escape(snapshot.root) << '\n';
        write(out, snapshot.top);
        out << "end\n";
        out.close();
        if (!out) {
            std::error_code ignored;
            fs::remove(half, ignored);
            throw std::runtime_error("cannot write " + utf8(file));
        }
    }
#ifndef _WIN32
    // the list of all your files is nobody else's business
    fs::permissions(half, fs::perms::owner_read | fs::perms::owner_write);
#endif
    fs::rename(half, file);
}

Snapshot load(const fs::path& file) {
    const std::runtime_error damaged("damaged snapshot: " + utf8(file));
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!std::getline(in, line) || line != "whatgrew 1") throw damaged;
    Snapshot snapshot;
    if (!(in >> snapshot.time >> snapshot.files >> snapshot.unreadable) || in.get() != ' ' || !std::getline(in, line)) throw damaged;
    snapshot.root = unescape(line);
    std::vector<Node*> above;
    while (std::getline(in, line)) {
        if (line == "end" && !above.empty()) {
            add_up(snapshot.top);
            return snapshot;
        }
        try {
            size_t at = 0, more = 0;
            const unsigned long depth = std::stoul(line, &at);
            const char kind = line.at(at + 1);
            const int64_t own = std::stoll(line.substr(at + 3), &more);
            if (depth > above.size() || (depth == 0) != above.empty()) throw damaged;
            Node* node = &snapshot.top;
            if (depth > 0) {
                above.resize(depth);
                above.back()->children.push_back(std::make_unique<Node>());
                node = above.back()->children.back().get();
            }
            node->file = kind == 'f';
            node->unreadable = kind == 'x';
            node->own = own;
            node->name = unescape(line.substr(at + 3 + more + 1));
            above.push_back(node);
        } catch (const std::logic_error&) {
            throw damaged;
        }
    }
    throw damaged; // cut off
}

} // namespace whatgrew
