#include "agent.hpp"

#include "common/json.hpp"
#include "common/settings_io.hpp"
#include "common/signature.hpp"
#include "common/version.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>

namespace cae::agent {

namespace fs = std::filesystem;

namespace {

std::string lower_ascii(std::string text);

fs::path to_path(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

std::string path_text(const fs::path& path) {
    const auto bytes = path.generic_u8string();
    return std::string(bytes.begin(), bytes.end());
}

std::string trim(std::string text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' ||
                             text.front() == '\n')) {
        text.erase(text.begin());
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
                             text.back() == '\n')) {
        text.pop_back();
    }
    return text;
}

bool starts_with(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

std::string parse_semver_at(const std::string& text, size_t at, size_t* end_out = nullptr) {
    size_t i = at;
    auto digits = [&](size_t& out) -> bool {
        const size_t begin = i;
        while (i < text.size() && is_digit(text[i])) ++i;
        if (i == begin) return false;
        out = i - begin;
        return true;
    };
    size_t d1 = 0, d2 = 0, d3 = 0;
    if (!digits(d1)) return {};
    if (i >= text.size() || text[i] != '.') return {};
    ++i;
    if (!digits(d2)) return {};
    if (i >= text.size() || text[i] != '.') return {};
    ++i;
    if (!digits(d3)) return {};
    if (i < text.size() && (is_digit(text[i]) ||
                            (text[i] == '.' && i + 1 < text.size() && is_digit(text[i + 1])))) {
        return {};
    }
    if (end_out) *end_out = i;
    return text.substr(at, i - at);
}

bool valid_semver(const std::string& text) {
    size_t end = 0;
    return !parse_semver_at(text, 0, &end).empty() && end == text.size();
}

std::string replace_all(std::string text, const std::string& from, const std::string& to) {
    if (from.empty()) return text;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

bool replace_first(std::string& text, const std::string& from, const std::string& to) {
    const size_t pos = text.find(from);
    if (pos == std::string::npos) return false;
    text.replace(pos, from.size(), to);
    return true;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        const size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

std::string join_lines(const std::vector<std::string>& lines, bool trailing_newline) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out += '\n';
        out += lines[i];
    }
    if (trailing_newline) out += '\n';
    return out;
}

std::string line_ending_of(const std::vector<std::string>& lines) {
    if (!lines.empty() && !lines.front().empty() && lines.front().back() == '\r') return "\r";
    return {};
}

std::optional<std::string> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!in.good() && !in.eof()) return std::nullopt;
    return buffer.str();
}

bool write_file_atomic(const fs::path& path, const std::string& text, std::string& error) {
    error.clear();
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    fs::path temp = path;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "could not write " + path_text(path);
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) {
            error = "could not finish " + path_text(path);
            return false;
        }
    }
    fs::rename(temp, path, ec);
    if (ec) {
        std::error_code remove_error;
        fs::remove(path, remove_error);
        ec.clear();
        fs::rename(temp, path, ec);
    }
    if (ec) {
        std::error_code remove_error;
        fs::remove(temp, remove_error);
        error = "could not replace " + path_text(path);
        return false;
    }
    return true;
}

long long now_epoch_seconds() {
    return static_cast<long long>(std::time(nullptr));
}

struct FileCache {
    std::map<std::string, std::optional<std::string>> files;

    const std::optional<std::string>& read(const fs::path& path) {
        const std::string key = path_text(path);
        const auto it = files.find(key);
        if (it != files.end()) return it->second;
        return files.emplace(key, read_file(path)).first->second;
    }
};

std::optional<fs::path> git_dir_for(const fs::path& root) {
    std::error_code ec;
    const fs::path dot_git = root / ".git";
    if (fs::is_directory(dot_git, ec)) return dot_git;
    if (!fs::is_regular_file(dot_git, ec)) return std::nullopt;
    const auto text = read_file(dot_git);
    if (!text) return std::nullopt;
    const std::string line = trim(*text);
    if (!starts_with(line, "gitdir:")) return std::nullopt;
    fs::path target = to_path(trim(line.substr(7)));
    if (target.is_relative()) target = root / target;
    return target;
}

std::string read_git_head(const fs::path& root) {
    const auto git_dir = git_dir_for(root);
    if (!git_dir) return "unknown";
    const auto head = read_file(*git_dir / "HEAD");
    if (!head) return "unknown";
    const std::string text = trim(*head);
    if (!starts_with(text, "ref: ")) {
        return text.size() >= 8 ? "detached @ " + text.substr(0, 8) : "unknown";
    }
    const std::string ref = trim(text.substr(5));
    fs::path common = *git_dir;
    if (const auto common_text = read_file(*git_dir / "commondir")) {
        fs::path dir = to_path(trim(*common_text));
        if (dir.is_relative()) dir = *git_dir / dir;
        common = dir;
    }
    std::string sha;
    if (const auto ref_text = read_file(*git_dir / to_path(ref))) {
        sha = trim(*ref_text);
    } else if (const auto common_ref = read_file(common / to_path(ref))) {
        sha = trim(*common_ref);
    }
    if (sha.empty()) {
        const auto packed = read_file(common / "packed-refs");
        if (packed) {
            for (const std::string& raw : split_lines(*packed)) {
                const std::string line = trim(raw);
                if (line.empty() || line.front() == '#') continue;
                const size_t space = line.find(' ');
                if (space == std::string::npos) continue;
                if (trim(line.substr(space + 1)) == ref) {
                    sha = line.substr(0, space);
                    break;
                }
            }
        }
    }
    std::string branch = ref;
    if (starts_with(branch, "refs/heads/")) branch = branch.substr(11);
    if (sha.size() > 8) sha = sha.substr(0, 8);
    if (sha.empty()) return branch;
    return branch + " @ " + sha;
}

std::string compact_timestamp() {
    const std::string now = iso_utc_now();
    std::string out;
    for (const char c : now) {
        if (is_digit(c) || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) out += c;
    }
    return out.empty() ? "now" : out;
}

std::string join_list(const std::vector<std::string>& items, const std::string& separator) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += separator;
        out += items[i];
    }
    return out;
}

std::vector<std::string> split_by(const std::string& text, const std::string& separator) {
    std::vector<std::string> out;
    if (separator.empty()) {
        out.push_back(text);
        return out;
    }
    size_t start = 0;
    while (start <= text.size()) {
        const size_t pos = text.find(separator, start);
        if (pos == std::string::npos) {
            out.push_back(text.substr(start));
            break;
        }
        out.push_back(text.substr(start, pos - start));
        start = pos + separator.size();
    }
    return out;
}

std::string extract_cmake_version(const std::string& cmake) {
    const std::string marker = "project(caesium VERSION ";
    const size_t pos = cmake.find(marker);
    if (pos == std::string::npos) return {};
    return parse_semver_at(cmake, pos + marker.size());
}

std::string extract_after_marker(const std::string& text, const std::string& marker) {
    const size_t pos = text.find(marker);
    if (pos == std::string::npos) return {};
    return parse_semver_at(text, pos + marker.size());
}

std::vector<std::string> extract_prefixed_versions(const std::string& text,
                                                   const std::string& marker,
                                                   const std::string& suffix) {
    std::vector<std::string> out;
    size_t pos = 0;
    while ((pos = text.find(marker, pos)) != std::string::npos) {
        const size_t at = pos + marker.size();
        const std::string version = parse_semver_at(text, at);
        if (!version.empty() && text.compare(at + version.size(), suffix.size(), suffix) == 0) {
            out.push_back(version);
        }
        pos = at;
    }
    return out;
}

// First markdown heading `## <semver> - ...` in a file.
std::string first_heading_version(const std::string& text, const std::string& prefix) {
    const std::vector<std::string> lines = split_lines(text);
    for (const std::string& raw : lines) {
        const std::string line = trim(raw);
        if (!starts_with(line, prefix)) continue;
        const std::string version = parse_semver_at(line, prefix.size());
        if (!version.empty()) return version;
        if (line.size() > prefix.size() + 1) return {};  // first heading is not a version
    }
    return {};
}

bool rewrite_heading_version(std::string& text, const std::string& prefix, const std::string& version) {
    std::vector<std::string> lines = split_lines(text);
    bool trailing = !text.empty() && text.back() == '\n';
    for (std::string& raw : lines) {
        std::string line = raw;
        std::string cr;
        if (!line.empty() && line.back() == '\r') {
            cr = "\r";
            line.pop_back();
        }
        const std::string stripped = trim(line);
        if (!starts_with(stripped, prefix)) continue;
        const std::string found = parse_semver_at(stripped, prefix.size());
        if (found.empty()) return false;
        line = prefix + version + stripped.substr(prefix.size() + found.size()) + cr;
        raw = line;
        text = join_lines(lines, trailing);
        return true;
    }
    return false;
}

bool rewrite_leading_version(std::string& text, const std::string& version) {
    std::vector<std::string> lines = split_lines(text);
    if (lines.empty()) return false;
    bool trailing = !text.empty() && text.back() == '\n';
    std::string line = lines.front();
    std::string cr;
    if (!line.empty() && line.back() == '\r') {
        cr = "\r";
        line.pop_back();
    }
    const std::string found = parse_semver_at(line, 0);
    if (found.empty()) return false;
    lines.front() = version + line.substr(found.size()) + cr;
    text = join_lines(lines, trailing);
    return true;
}

bool rewrite_after_marker(std::string& text, const std::string& marker, const std::string& suffix,
                          const std::string& version) {
    size_t pos = 0;
    while ((pos = text.find(marker, pos)) != std::string::npos) {
        const size_t at = pos + marker.size();
        const std::string found = parse_semver_at(text, at);
        if (!found.empty() && text.compare(at + found.size(), suffix.size(), suffix) == 0) {
            text.replace(at, found.size(), version);
            return true;
        }
        pos = at;
    }
    return false;
}

std::string count_render_pngs(const fs::path& root, int& count, std::string& error) {
    count = 0;
    error.clear();
    const fs::path dir = root / "docs" / "renders";
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        error = "docs/renders is missing";
        return error;
    }
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string ext = path_text(it->path().extension());
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".png") ++count;
    }
    if (ec) error = "could not list docs/renders";
    return error;
}

// Finds `(` digits ` renders)` in README.
std::optional<int> find_readme_render_claim(const std::string& text, size_t* start = nullptr,
                                            size_t* length = nullptr) {
    const std::string open = "(";
    const std::string close = " renders)";
    size_t pos = 0;
    while ((pos = text.find(open, pos)) != std::string::npos) {
        size_t i = pos + 1;
        const size_t begin = i;
        while (i < text.size() && is_digit(text[i])) ++i;
        if (i > begin && text.compare(i, close.size(), close) == 0) {
            if (start) *start = begin;
            if (length) *length = i - begin;
            return std::atoi(text.substr(begin, i - begin).c_str());
        }
        pos = pos + 1;
    }
    return std::nullopt;
}

std::optional<int> find_number_after(const std::string& text, const std::string& marker,
                                     const std::string& suffix, size_t* start = nullptr,
                                     size_t* length = nullptr) {
    size_t pos = 0;
    while ((pos = text.find(marker, pos)) != std::string::npos) {
        size_t i = pos + marker.size();
        const size_t begin = i;
        while (i < text.size() && is_digit(text[i])) ++i;
        if (i > begin && text.compare(i, suffix.size(), suffix) == 0) {
            if (start) *start = begin;
            if (length) *length = i - begin;
            return std::atoi(text.substr(begin, i - begin).c_str());
        }
        pos = pos + 1;
    }
    return std::nullopt;
}

bool update_number_at(std::string& text, size_t start, size_t length, int value) {
    if (start + length > text.size()) return false;
    text.replace(start, length, std::to_string(value));
    return true;
}

std::vector<std::string> linked_round_versions(const std::string& readme) {
    std::vector<std::string> out;
    const std::string marker = "](docs/research/round-";
    size_t pos = 0;
    while ((pos = readme.find(marker, pos)) != std::string::npos) {
        const size_t at = pos + marker.size();
        const std::string version = parse_semver_at(readme, at);
        if (!version.empty() && readme.compare(at + version.size(), 4, ".md)") == 0) {
            if (std::find(out.begin(), out.end(), version) == out.end()) out.push_back(version);
        }
        pos = at;
    }
    return out;
}

std::vector<std::string> round_doc_versions(const fs::path& root) {
    std::vector<std::string> out;
    const fs::path dir = root / "docs" / "research";
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return out;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string name = path_text(it->path().filename());
        if (!starts_with(name, "round-") || !ends_with(name, ".md")) continue;
        const std::string version = name.substr(6, name.size() - 6 - 3);
        if (valid_semver(version)) out.push_back(version);
    }
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        const auto va = parse_version(a);
        const auto vb = parse_version(b);
        if (!va || !vb) return a < b;
        return compare_versions(*va, *vb) < 0;
    });
    return out;
}

std::string round_doc_description(const fs::path& root, const std::string& version) {
    const fs::path file = root / "docs" / "research" / ("round-" + version + ".md");
    const auto text = read_file(file);
    if (text) {
        const std::vector<std::string> lines = split_lines(*text);
        for (const std::string& raw : lines) {
            const std::string line = trim(raw);
            if (!starts_with(line, "# ")) continue;
            const std::string round_prefix = "# Round " + version + " - ";
            if (starts_with(line, round_prefix)) {
                const std::string title = trim(line.substr(round_prefix.size()));
                if (title.empty()) break;
                const std::string lower = [&] {
                    std::string t = title;
                    for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    return t;
                }();
                if (ends_with(lower, "round")) return "sources and changes for the " + title + ".";
                return "sources and changes for the " + title + " round.";
            }
            if (starts_with(line, "# Research note - round " + version)) {
                return "research note for round " + version + ".";
            }
            break;
        }
    }
    return "sources and changes for round " + version + ".";
}

// ---- memory file parsing --------------------------------------------------

Memory parse_memory(const std::string& text) {
    Memory memory;
    std::string error;
    const auto root = json::parse(text, error);
    if (!root || !root->is_object()) return memory;
    if (const auto* version = root->find("version"); version && version->is_number()) {
        memory.version = static_cast<int>(version->as_number());
    }
    if (const auto* cycles = root->find("cycles"); cycles && cycles->is_number()) {
        memory.cycles = static_cast<int>(cycles->as_number());
    }
    if (const auto* last = root->find("last_observation"); last && last->is_object()) {
        LastObservation seen;
        if (const auto* field = last->find("ts"); field && field->is_string()) {
            seen.ts = field->as_string();
        }
        if (const auto* field = last->find("version"); field && field->is_string()) {
            seen.version = field->as_string();
        }
        if (const auto* field = last->find("checks"); field && field->is_number()) {
            seen.checks = static_cast<int>(field->as_number());
        }
        if (const auto* field = last->find("passed"); field && field->is_number()) {
            seen.passed = static_cast<int>(field->as_number());
        }
        if (const auto* field = last->find("failed"); field && field->is_number()) {
            seen.failed = static_cast<int>(field->as_number());
        }
        if (const auto* field = last->find("duration_ms"); field && field->is_number()) {
            seen.duration_ms = static_cast<long long>(field->as_number());
        }
        if (const auto* field = last->find("top"); field && field->is_string()) {
            seen.top = field->as_string();
        }
        if (const auto* field = last->find("slowest_check"); field && field->is_string()) {
            seen.slowest_check = field->as_string();
        }
        if (const auto* field = last->find("slowest_check_ms"); field && field->is_number()) {
            seen.slowest_check_ms = static_cast<long long>(field->as_number());
        }
        memory.last_observation = seen;
    }
    auto parse_stat = [](const json::Value& value) {
        Stat stat;
        if (const auto* field = value.find("wins"); field && field->is_number()) {
            stat.wins = static_cast<int>(field->as_number());
        }
        if (const auto* field = value.find("losses"); field && field->is_number()) {
            stat.losses = static_cast<int>(field->as_number());
        }
        if (const auto* field = value.find("tries"); field && field->is_number()) {
            stat.tries = static_cast<int>(field->as_number());
        }
        if (const auto* field = value.find("streak"); field && field->is_number()) {
            stat.streak = static_cast<int>(field->as_number());
        }
        if (const auto* field = value.find("last"); field && field->is_string()) {
            stat.last = field->as_string();
        }
        return stat;
    };
    if (const auto* stats = root->find("stats"); stats && stats->is_object()) {
        for (const auto& [kind, value] : stats->fields()) {
            if (!value.is_object()) continue;
            memory.stats[kind] = parse_stat(value);
        }
    }
    if (const auto* contexts = root->find("contexts"); contexts && contexts->is_object()) {
        for (const auto& [kind, by_context] : contexts->fields()) {
            if (!by_context.is_object()) continue;
            for (const auto& [context, value] : by_context.fields()) {
                if (!value.is_object()) continue;
                memory.contexts[kind][context] = parse_stat(value);
            }
        }
    }
    if (const auto* blocked = root->find("blocked"); blocked && blocked->is_array()) {
        for (const auto& item : blocked->items()) {
            if (!item.is_object()) continue;
            Blocked entry;
            if (const auto* field = item.find("kind"); field && field->is_string()) {
                entry.kind = field->as_string();
            }
            if (const auto* field = item.find("context"); field && field->is_string()) {
                entry.context = field->as_string();
            }
            if (const auto* field = item.find("failures"); field && field->is_number()) {
                entry.failures = static_cast<int>(field->as_number());
            }
            if (const auto* field = item.find("since"); field && field->is_string()) {
                entry.since = field->as_string();
            }
            if (const auto* field = item.find("retry_after"); field && field->is_string()) {
                entry.retry_after = field->as_string();
            }
            if (!entry.kind.empty()) memory.blocked.push_back(entry);
        }
    }
    if (const auto* history = root->find("history"); history && history->is_array()) {
        for (const auto& item : history->items()) {
            if (!item.is_object()) continue;
            HistoryEntry entry;
            if (const auto* field = item.find("ts"); field && field->is_string()) {
                entry.ts = field->as_string();
            }
            if (const auto* field = item.find("kind"); field && field->is_string()) {
                entry.kind = field->as_string();
            }
            if (const auto* field = item.find("context"); field && field->is_string()) {
                entry.context = field->as_string();
            }
            if (const auto* field = item.find("score"); field && field->is_number()) {
                entry.score = field->as_number();
            }
            if (const auto* field = item.find("ok"); field && field->is_bool()) {
                entry.ok = field->as_bool();
            }
            if (const auto* field = item.find("detail"); field && field->is_string()) {
                entry.detail = field->as_string();
            }
            memory.history.push_back(entry);
        }
    }
    return memory;
}

struct MemoryFileState {
    bool existed = false;
    bool valid = false;
    std::string error;
    Memory memory;
};

MemoryFileState read_memory_file(const std::string& path) {
    MemoryFileState state;
    if (path.empty()) {
        state.error = "no memory path";
        return state;
    }
    std::error_code ec;
    if (!fs::exists(to_path(path), ec)) {
        state.error = "agent-memory.json is missing";
        return state;
    }
    state.existed = true;
    const auto text = read_file(to_path(path));
    if (!text) {
        state.error = "agent-memory.json could not be read";
        return state;
    }
    std::string parse_error;
    const auto root = json::parse(*text, parse_error);
    if (!root || !root->is_object()) {
        state.error = "agent-memory.json is not valid json";
        return state;
    }
    if (const auto* version = root->find("version");
        !version || !version->is_number() || static_cast<int>(version->as_number()) != 1) {
        state.error = "agent-memory.json version is not 1";
        return state;
    }
    const auto* stats = root->find("stats");
    const auto* blocked = root->find("blocked");
    const auto* history = root->find("history");
    if (!stats || !stats->is_object() || !blocked || !blocked->is_array() || !history ||
        !history->is_array()) {
        state.error = "agent-memory.json is missing stats, blocked or history";
        return state;
    }
    state.memory = parse_memory(*text);
    state.valid = true;
    state.error.clear();
    return state;
}

json::Value stat_json(const Stat& stat, double recent = -1.0, double learned = -1.0) {
    json::Value item = json::Value::object();
    item.set("wins", json::Value(stat.wins));
    item.set("losses", json::Value(stat.losses));
    item.set("tries", json::Value(stat.tries));
    item.set("streak", json::Value(stat.streak));
    item.set("rate", json::Value((stat.wins + 1.0) / (stat.wins + stat.losses + 2.0)));
    if (recent >= 0.0) item.set("recent", json::Value(recent));
    if (learned >= 0.0) item.set("learned", json::Value(learned));
    item.set("confidence", json::Value(stat_confidence(stat)));
    item.set("last", json::Value(stat.last));
    return item;
}

json::Value last_observation_json(const LastObservation& seen) {
    json::Value item = json::Value::object();
    item.set("ts", json::Value(seen.ts));
    item.set("version", json::Value(seen.version));
    item.set("checks", json::Value(seen.checks));
    item.set("passed", json::Value(seen.passed));
    item.set("failed", json::Value(seen.failed));
    item.set("duration_ms", json::Value(static_cast<double>(seen.duration_ms)));
    item.set("top", json::Value(seen.top));
    item.set("slowest_check", json::Value(seen.slowest_check));
    item.set("slowest_check_ms", json::Value(static_cast<double>(seen.slowest_check_ms)));
    return item;
}

json::Value memory_summary_json(const MemorySummary& summary) {
    json::Value root = json::Value::object();
    root.set("hit_rate", json::Value(summary.hit_rate));
    root.set("wins", json::Value(summary.wins));
    root.set("tries", json::Value(summary.tries));
    root.set("cycles", json::Value(summary.cycles));
    if (!summary.last_observation.ts.empty()) {
        root.set("last_observation", last_observation_json(summary.last_observation));
    } else {
        root.set("last_observation", json::Value(nullptr));
    }
    root.set("report_line", json::Value(summary.report_line));
    json::Value per_kind = json::Value::object();
    for (const auto& [kind, stat] : summary.per_kind) {
        const auto recent_it = summary.recent.find(kind);
        const auto learned_it = summary.learned.find(kind);
        per_kind.set(kind, stat_json(stat, recent_it == summary.recent.end() ? -1.0 : recent_it->second,
                                     learned_it == summary.learned.end() ? -1.0 : learned_it->second));
    }
    root.set("per_kind", per_kind);
    json::Value contexts = json::Value::object();
    for (const auto& [kind, by_context] : summary.contexts) {
        json::Value kind_item = json::Value::object();
        for (const auto& [context, stat] : by_context) {
            kind_item.set(context, stat_json(stat));
        }
        contexts.set(kind, kind_item);
    }
    root.set("contexts", contexts);
    json::Value blocked = json::Value::array();
    for (const Blocked& entry : summary.blocked) {
        json::Value item = json::Value::object();
        item.set("kind", json::Value(entry.kind));
        item.set("context", json::Value(entry.context));
        item.set("failures", json::Value(entry.failures));
        item.set("since", json::Value(entry.since));
        item.set("retry_after", json::Value(entry.retry_after));
        blocked.push_back(item);
    }
    root.set("blocked", blocked);
    return root;
}

// ---- checks ---------------------------------------------------------------

Check check_version_consistency(const fs::path& root, const std::string& built_version,
                                FileCache& cache) {
    Check check;
    check.name = "version_consistency";
    std::vector<std::string> problems;

    const auto& cmake = cache.read(root / "CMakeLists.txt");
    const std::string cmake_version = cmake ? extract_cmake_version(*cmake) : std::string();
    if (cmake_version.empty()) {
        check.ok = false;
        check.detail = "CMakeLists.txt has no project version";
        return check;
    }
    if (!built_version.empty() && built_version != cmake_version) {
        problems.push_back("build is " + built_version + ", CMakeLists says " + cmake_version);
    }

    const auto& readme = cache.read(root / "README.md");
    if (!readme) {
        problems.push_back("README.md missing");
    } else {
        const std::string badge = extract_after_marker(*readme, "Download Caesium ");
        if (badge.empty()) problems.push_back("README badge has no version");
        else if (badge != cmake_version) problems.push_back("README badge says " + badge);
        const auto setup = extract_prefixed_versions(*readme, "caesium-", "-setup.exe");
        if (setup.empty()) problems.push_back("README has no setup download name");
        for (const std::string& version : setup) {
            if (version != cmake_version) problems.push_back("README setup says " + version);
        }
        const auto zip = extract_prefixed_versions(*readme, "caesium-", ".zip");
        if (zip.empty()) problems.push_back("README has no zip name");
        for (const std::string& version : zip) {
            if (version != cmake_version) problems.push_back("README zip says " + version);
        }
    }

    const auto& notes = cache.read(root / "docs" / "RELEASE_NOTES.md");
    if (!notes) {
        problems.push_back("docs/RELEASE_NOTES.md missing");
    } else {
        const std::vector<std::string> lines = split_lines(*notes);
        const std::string first = lines.empty() ? std::string() : trim(lines.front());
        const std::string version = parse_semver_at(first, 0);
        if (version.empty()) problems.push_back("release notes have no leading version");
        else if (version != cmake_version) problems.push_back("release notes say " + version);
    }

    const auto& changelog = cache.read(root / "CHANGELOG.md");
    if (!changelog) {
        problems.push_back("CHANGELOG.md missing");
    } else {
        const std::string version = first_heading_version(*changelog, "## ");
        if (version.empty()) problems.push_back("changelog has no version heading");
        else if (version != cmake_version) problems.push_back("changelog says " + version);
    }

    const auto& limits = cache.read(root / "docs" / "limitations.md");
    if (!limits) {
        problems.push_back("docs/limitations.md missing");
    } else {
        const std::string version = extract_after_marker(*limits, "Caesium ");
        if (version.empty()) problems.push_back("limitations have no version line");
        else if (version != cmake_version) problems.push_back("limitations say " + version);
    }

    const auto& features = cache.read(root / "docs" / "FEATURES.md");
    if (!features) {
        problems.push_back("docs/FEATURES.md missing");
    } else {
        const std::string version = first_heading_version(*features, "## ");
        if (version.empty()) problems.push_back("features has no version heading");
        else if (version != cmake_version) problems.push_back("features say " + version);
    }

    if (problems.empty()) {
        check.ok = true;
        check.detail = "README, release notes, changelog, limitations and features name " + cmake_version;
    } else {
        check.ok = false;
        check.detail = join_list(problems, "; ");
    }
    return check;
}

Check check_readme_truth(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "readme_truth";
    const auto& readme = cache.read(root / "README.md");
    if (!readme) {
        check.ok = false;
        check.detail = "README.md missing";
        return check;
    }
    std::vector<std::string> missing;
    int links = 0;
    size_t pos = 0;
    const std::string marker = "](";
    while ((pos = readme->find(marker, pos)) != std::string::npos) {
        const size_t start = pos + marker.size();
        const size_t end = readme->find(')', start);
        if (end == std::string::npos) break;
        std::string target = trim(readme->substr(start, end - start));
        pos = end + 1;
        if (target.empty() || starts_with(target, "http://") || starts_with(target, "https://") ||
            starts_with(target, "mailto:") || target.front() == '#') {
            continue;
        }
        const size_t hash = target.find('#');
        if (hash != std::string::npos) target.resize(hash);
        if (target.empty()) continue;
        ++links;
        std::error_code ec;
        if (!fs::exists(root / to_path(target), ec)) missing.push_back(target);
    }
    if (missing.empty()) {
        check.ok = true;
        check.detail = std::to_string(links) + " relative links resolve";
    } else {
        check.ok = false;
        check.detail = "missing: " + join_list(missing, ", ");
    }
    return check;
}

Check check_render_count(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "render_count";
    int actual = 0;
    std::string error;
    count_render_pngs(root, actual, error);
    if (!error.empty()) {
        check.ok = false;
        check.detail = error;
        return check;
    }
    std::vector<std::string> mismatches;
    int claims = 0;
    const auto& readme = cache.read(root / "README.md");
    if (readme) {
        if (const auto claim = find_readme_render_claim(*readme)) {
            ++claims;
            if (*claim != actual) mismatches.push_back("README says " + std::to_string(*claim));
        }
    }
    const auto& build = cache.read(root / "docs" / "BUILD.md");
    if (build) {
        if (const auto claim = find_number_after(*build, ": ", " frames across")) {
            ++claims;
            if (*claim != actual) mismatches.push_back("BUILD says " + std::to_string(*claim));
        }
        if (const auto claim = find_number_after(*build, "draws ", " real workspace frames")) {
            ++claims;
            if (*claim != actual) mismatches.push_back("BUILD says " + std::to_string(*claim));
        }
    }
    if (claims == 0) {
        check.ok = false;
        check.detail = "no render count claim found";
    } else if (mismatches.empty()) {
        check.ok = true;
        check.detail = "README and BUILD name " + std::to_string(actual) + " renders";
    } else {
        check.ok = false;
        check.detail = join_list(mismatches, ", ") + ", docs/renders has " + std::to_string(actual);
    }
    return check;
}

struct RoundEntry {
    std::string version;
    size_t start_line = 0;
    size_t end_line = 0;
    std::string description;
};

std::vector<RoundEntry> parse_readme_round_entries(const std::string& readme) {
    std::vector<RoundEntry> out;
    std::vector<std::string> lines = split_lines(readme);
    for (std::string& line : lines) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
    }
    const std::string head = "- [docs/research/round-";
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        if (!starts_with(line, head)) continue;
        const std::string version = parse_semver_at(line, head.size());
        if (version.empty()) continue;
        const std::string suffix = ".md](docs/research/round-" + version + ".md)";
        if (line.compare(head.size() + version.size(), suffix.size(), suffix) != 0) continue;
        RoundEntry entry;
        entry.version = version;
        entry.start_line = i;
        entry.end_line = i;
        const size_t desc_at = head.size() + version.size() + suffix.size();
        if (line.compare(desc_at, 3, " - ") == 0) {
            entry.description = trim(line.substr(desc_at + 3));
        }
        size_t j = i + 1;
        while (j < lines.size() && starts_with(lines[j], "  ")) {
            const std::string more = trim(lines[j]);
            if (!more.empty()) {
                if (!entry.description.empty()) entry.description += " ";
                entry.description += more;
            }
            entry.end_line = j;
            ++j;
        }
        out.push_back(std::move(entry));
        i = j - 1;
    }
    return out;
}

std::vector<std::string> wrap_round_entry_lines(const std::string& version,
                                                const std::string& description,
                                                const std::string& eol) {
    const std::string prefix = "- [docs/research/round-" + version + ".md](docs/research/round-" +
                               version + ".md) - ";
    const size_t width = 80;
    std::vector<std::string> out;
    std::string line = prefix;
    size_t words_on_line = 0;
    size_t pos = 0;
    while (pos < description.size()) {
        while (pos < description.size() && description[pos] == ' ') ++pos;
        if (pos >= description.size()) break;
        size_t end = description.find(' ', pos);
        if (end == std::string::npos) end = description.size();
        const std::string word = description.substr(pos, end - pos);
        pos = end;
        if (words_on_line > 0 && line.size() + 1 + word.size() > width) {
            out.push_back(line + eol);
            line = "  " + word;
        } else {
            if (words_on_line > 0) line += " ";
            line += word;
        }
        ++words_on_line;
    }
    out.push_back(line + eol);
    return out;
}

Check check_docs_index(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "docs_index";
    const std::vector<std::string> docs = round_doc_versions(root);
    if (docs.empty()) {
        check.ok = false;
        check.detail = "docs/research has no round notes";
        return check;
    }
    const auto& readme = cache.read(root / "README.md");
    if (!readme) {
        check.ok = false;
        check.detail = "README.md missing";
        return check;
    }
    const std::vector<RoundEntry> entries = parse_readme_round_entries(*readme);
    std::vector<std::string> present;
    std::vector<std::string> duplicates;
    std::vector<std::string> empty_desc;
    for (const RoundEntry& entry : entries) {
        if (std::find(present.begin(), present.end(), entry.version) != present.end()) {
            if (std::find(duplicates.begin(), duplicates.end(), entry.version) == duplicates.end()) {
                duplicates.push_back(entry.version);
            }
        } else {
            present.push_back(entry.version);
        }
        if (entry.description.empty()) empty_desc.push_back(entry.version);
    }
    std::vector<std::string> missing;
    for (const std::string& version : docs) {
        if (std::find(present.begin(), present.end(), version) == present.end()) {
            missing.push_back(version);
        }
    }
    bool sorted = true;
    for (size_t i = 1; i < entries.size(); ++i) {
        const auto prev = parse_version(entries[i - 1].version);
        const auto cur = parse_version(entries[i].version);
        if (prev && cur && compare_versions(*prev, *cur) > 0) {
            sorted = false;
            break;
        }
    }
    std::vector<std::string> problems;
    if (!missing.empty()) problems.push_back("missing from README: " + join_list(missing, ", "));
    if (!duplicates.empty()) problems.push_back("duplicate: " + join_list(duplicates, ", "));
    if (!sorted) problems.push_back("round docs are out of order");
    if (!empty_desc.empty()) {
        problems.push_back("no description: " + join_list(empty_desc, ", "));
    }
    if (problems.empty()) {
        check.ok = true;
        check.detail = std::to_string(docs.size()) + " round docs linked in README in order";
    } else {
        check.ok = false;
        check.detail = join_list(problems, "; ");
    }
    return check;
}

struct DocLink {
    std::string target;
    std::string anchor;
    size_t start = 0;
    size_t length = 0;
    size_t anchor_start = 0;
    size_t anchor_length = 0;
    bool anchor_only = false;
};

void add_markdown_files(const fs::path& dir, std::vector<fs::path>& files) {
    std::error_code local;
    if (!fs::is_directory(dir, local)) return;
    for (fs::directory_iterator it(dir, local), end; !local && it != end; it.increment(local)) {
        if (!it->is_regular_file(local)) continue;
        if (lower_ascii(path_text(it->path().extension())) != ".md") continue;
        files.push_back(it->path());
    }
}

void sort_doc_files(const fs::path& root, std::vector<fs::path>& files) {
    std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
        std::error_code local;
        return path_text(fs::relative(a, root, local)) < path_text(fs::relative(b, root, local));
    });
}

std::vector<fs::path> doc_link_files(const fs::path& root) {
    std::vector<fs::path> files;
    std::error_code ec;
    const fs::path readme = root / "README.md";
    if (fs::is_regular_file(readme, ec)) files.push_back(readme);
    add_markdown_files(root / "docs", files);
    add_markdown_files(root / "docs" / "research", files);
    sort_doc_files(root, files);
    return files;
}

std::vector<fs::path> doc_path_files(const fs::path& root) {
    std::vector<fs::path> files;
    std::error_code ec;
    const fs::path readme = root / "README.md";
    if (fs::is_regular_file(readme, ec)) files.push_back(readme);
    add_markdown_files(root / "docs", files);
    sort_doc_files(root, files);
    return files;
}

std::vector<DocLink> scan_all_doc_links(const std::string& text) {
    std::vector<DocLink> out;
    bool in_fence = false;
    size_t line_start = 0;
    while (line_start <= text.size()) {
        size_t line_end = text.find('\n', line_start);
        if (line_end == std::string::npos) line_end = text.size();
        std::string line = text.substr(line_start, line_end - line_start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string stripped = trim(line);
        if (starts_with(stripped, "```") || starts_with(stripped, "~~~")) {
            in_fence = !in_fence;
            line_start = line_end + 1;
            continue;
        }
        if (in_fence) {
            line_start = line_end + 1;
            continue;
        }
        size_t pos = 0;
        while ((pos = line.find("](", pos)) != std::string::npos) {
            const size_t close = line.find(')', pos + 2);
            if (close == std::string::npos) break;
            // Skip links inside inline code spans on this line.
            size_t ticks = 0;
            for (size_t k = 0; k < pos; ++k) {
                if (line[k] == '`') ++ticks;
            }
            if (ticks % 2 == 0) {
                const std::string field = line.substr(pos + 2, close - pos - 2);
                const size_t lead_pos = field.find_first_not_of(" \t");
                const size_t lead = lead_pos == std::string::npos ? 0 : lead_pos;
                std::string raw = trim(field);
                const bool angle = raw.size() >= 2 && raw.front() == '<' && raw.back() == '>';
                if (angle) raw = raw.substr(1, raw.size() - 2);
                const size_t hash = raw.find('#');
                const std::string target =
                    trim(hash == std::string::npos ? raw : raw.substr(0, hash));
                const std::string anchor_raw =
                    hash == std::string::npos ? std::string() : raw.substr(hash + 1);
                const size_t anchor_lead = anchor_raw.find_first_not_of(" \t");
                const std::string anchor =
                    anchor_lead == std::string::npos ? std::string() : trim(anchor_raw);
                const bool external = starts_with(target, "http://") ||
                                      starts_with(target, "https://") ||
                                      starts_with(target, "mailto:") ||
                                      starts_with(target, "data:");
                if (!external && (!target.empty() || !anchor.empty())) {
                    DocLink link;
                    link.target = target;
                    link.anchor = anchor;
                    link.anchor_only = target.empty();
                    link.start = line_start + pos + 2 + lead + (angle ? 1 : 0);
                    link.length = target.size();
                    if (!anchor.empty() && hash != std::string::npos) {
                        link.anchor_start = link.start + hash + 1 + anchor_lead;
                        link.anchor_length = anchor.size();
                    }
                    out.push_back(link);
                }
            }
            pos = close + 1;
        }
        if (line_end >= text.size()) break;
        line_start = line_end + 1;
    }
    return out;
}

std::vector<DocLink> scan_doc_links(const std::string& text) {
    std::vector<DocLink> out;
    for (const DocLink& link : scan_all_doc_links(text)) {
        if (link.anchor_only) continue;
        out.push_back(link);
    }
    return out;
}

std::string heading_slug(const std::string& heading) {
    std::string slug;
    for (const char raw : heading) {
        const unsigned char c = static_cast<unsigned char>(raw);
        if (c == ' ' || c == '\t') {
            slug += '-';
        } else if (c == '-' || c == '_') {
            slug += static_cast<char>(c);
        } else if (c >= 'A' && c <= 'Z') {
            slug += static_cast<char>(c - 'A' + 'a');
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0x80) {
            slug += static_cast<char>(c);
        }
    }
    return slug;
}

std::vector<std::string> markdown_heading_slugs(const std::string& text) {
    std::vector<std::string> slugs;
    std::map<std::string, int> seen;
    bool in_fence = false;
    for (const std::string& raw_line : split_lines(text)) {
        std::string line = raw_line;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string stripped = trim(line);
        if (starts_with(stripped, "```") || starts_with(stripped, "~~~")) {
            in_fence = !in_fence;
            continue;
        }
        if (in_fence) continue;
        size_t i = 0;
        while (i < line.size() && i < 3 && line[i] == ' ') ++i;
        size_t hashes = 0;
        while (i + hashes < line.size() && line[i + hashes] == '#') ++hashes;
        if (hashes == 0 || hashes > 6) continue;
        if (i + hashes < line.size() && line[i + hashes] != ' ' && line[i + hashes] != '\t') {
            continue;
        }
        std::string title = trim(line.substr(i + hashes));
        while (!title.empty() && title.back() == '#') title.pop_back();
        title = trim(title);
        if (title.empty()) continue;
        const std::string base = heading_slug(title);
        if (base.empty()) continue;
        const int count = seen[base]++;
        slugs.push_back(count == 0 ? base : base + "-" + std::to_string(count));
    }
    return slugs;
}

bool anchor_resolves(const std::vector<std::string>& slugs, const std::string& anchor) {
    return std::find(slugs.begin(), slugs.end(), anchor) != slugs.end();
}

std::string match_anchor_slug(const std::vector<std::string>& slugs, const std::string& anchor) {
    const std::string want = lower_ascii(anchor);
    std::string match;
    int count = 0;
    for (const std::string& slug : slugs) {
        if (lower_ascii(slug) != want) continue;
        match = slug;
        ++count;
    }
    return count == 1 ? match : std::string();
}

struct AnchorIssue {
    fs::path file;
    std::string label;
    std::string target;
    std::string anchor;
    bool anchor_only = false;
    size_t start = 0;
    size_t length = 0;
    std::string fixed;
};

struct AnchorScan {
    int anchors = 0;
    int docs = 0;
    std::vector<AnchorIssue> broken;
};

AnchorScan scan_doc_anchors(const fs::path& root, const std::vector<fs::path>& files,
                            FileCache& cache) {
    AnchorScan scan;
    std::map<std::string, std::vector<std::string>> slug_cache;
    auto slugs_for = [&](const fs::path& path) -> const std::vector<std::string>& {
        const std::string key = path_text(path);
        const auto found = slug_cache.find(key);
        if (found != slug_cache.end()) return found->second;
        const auto& text = cache.read(path);
        std::vector<std::string> slugs;
        if (text) slugs = markdown_heading_slugs(*text);
        return slug_cache.emplace(key, std::move(slugs)).first->second;
    };
    for (const fs::path& file : files) {
        const auto& text = cache.read(file);
        if (!text) continue;
        std::error_code rel_ec;
        const std::string label = path_text(fs::relative(file, root, rel_ec));
        bool has_anchor = false;
        for (const DocLink& link : scan_all_doc_links(*text)) {
            if (link.anchor.empty()) continue;
            fs::path target_file = file;
            if (!link.anchor_only) {
                target_file = file.parent_path() / to_path(link.target);
                std::error_code target_ec;
                // A missing target file is reported by docs_links.
                if (!fs::is_regular_file(target_file, target_ec)) continue;
            }
            ++scan.anchors;
            has_anchor = true;
            const std::vector<std::string>& slugs = slugs_for(target_file);
            if (anchor_resolves(slugs, link.anchor)) continue;
            AnchorIssue issue;
            issue.file = file;
            issue.label = label;
            issue.target = link.anchor_only ? std::string() : link.target;
            issue.anchor = link.anchor;
            issue.anchor_only = link.anchor_only;
            issue.start = link.anchor_start;
            issue.length = link.anchor_length;
            issue.fixed = match_anchor_slug(slugs, link.anchor);
            scan.broken.push_back(std::move(issue));
        }
        if (has_anchor) ++scan.docs;
    }
    return scan;
}

std::string anchor_issue_text(const AnchorIssue& issue) {
    return issue.label + " -> " + (issue.anchor_only ? std::string() : issue.target) + "#" +
           issue.anchor;
}

Check check_docs_anchors(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "docs_anchors";
    const AnchorScan scan = scan_doc_anchors(root, doc_link_files(root), cache);
    if (scan.broken.empty()) {
        check.ok = true;
        check.detail = std::to_string(scan.anchors) + " anchors resolve in " +
                       std::to_string(scan.docs) + " docs";
    } else {
        check.ok = false;
        std::vector<std::string> broken;
        for (const AnchorIssue& issue : scan.broken) broken.push_back(anchor_issue_text(issue));
        check.detail = "broken: " + join_list(broken, "; ");
    }
    return check;
}

bool doc_link_broken(const fs::path& file, const std::string& target) {
    if (target.find('\\') != std::string::npos) return true;
    std::error_code ec;
    return !fs::exists(file.parent_path() / to_path(target), ec);
}

Check check_docs_links(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "docs_links";
    int files = 0;
    int links = 0;
    std::vector<std::string> broken;
    for (const fs::path& file : doc_link_files(root)) {
        const auto& text = cache.read(file);
        if (!text) continue;
        ++files;
        std::error_code ec;
        const std::string label = path_text(fs::relative(file, root, ec));
        for (const DocLink& link : scan_doc_links(*text)) {
            ++links;
            if (doc_link_broken(file, link.target)) {
                broken.push_back(label + " -> " + link.target);
            }
        }
    }
    if (broken.empty()) {
        check.ok = true;
        check.detail = std::to_string(links) + " relative links resolve in " +
                       std::to_string(files) + " docs";
    } else {
        check.ok = false;
        check.detail = "broken: " + join_list(broken, "; ");
    }
    return check;
}

struct DocPath {
    std::string path;
    size_t start = 0;
    size_t length = 0;
};

bool doc_path_token(const std::string& token) {
    if (token.empty()) return false;
    if (token.find_first_of(" \t") != std::string::npos) return false;
    static const std::vector<std::string> prefixes = {"src/", "docs/", "scripts/",
                                                      "tests/", ".github/", "portable/"};
    bool prefix_ok = false;
    for (const std::string& prefix : prefixes) {
        if (starts_with(token, prefix)) {
            prefix_ok = true;
            break;
        }
    }
    if (!prefix_ok) return false;
    static const std::vector<std::string> extensions = {
        ".cpp", ".hpp", ".h", ".md", ".lua", ".py", ".ps1", ".cmd", ".vbs",
        ".yml", ".yaml", ".json", ".txt", ".bat", ".ico", ".rc", ".manifest"};
    const std::string lower = lower_ascii(token);
    bool ext_ok = false;
    for (const std::string& ext : extensions) {
        if (ends_with(lower, ext)) {
            ext_ok = true;
            break;
        }
    }
    if (!ext_ok) return false;
    for (const char c : token) {
        if (c == '*' || c == '\\' || c == ':' || c == '(' || c == ')') return false;
    }
    return token.find("/.") == std::string::npos;
}

std::vector<DocPath> scan_doc_path_tokens(const std::string& text) {
    std::vector<DocPath> out;
    bool in_fence = false;
    size_t line_start = 0;
    while (line_start <= text.size()) {
        size_t line_end = text.find('\n', line_start);
        if (line_end == std::string::npos) line_end = text.size();
        std::string line = text.substr(line_start, line_end - line_start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string stripped = trim(line);
        if (starts_with(stripped, "```") || starts_with(stripped, "~~~")) {
            in_fence = !in_fence;
            line_start = line_end + 1;
            continue;
        }
        if (in_fence) {
            line_start = line_end + 1;
            continue;
        }
        size_t pos = 0;
        while (pos < line.size() && (pos = line.find('`', pos)) != std::string::npos) {
            const size_t close = line.find('`', pos + 1);
            if (close == std::string::npos) break;
            const std::string raw = line.substr(pos + 1, close - pos - 1);
            if (raw.empty() || raw.find_first_of(" \t") != std::string::npos) {
                ++pos;
                continue;
            }
            size_t length = raw.size();
            while (length > 0 && (raw[length - 1] == '.' || raw[length - 1] == ',' ||
                                  raw[length - 1] == ';' || raw[length - 1] == ':')) {
                --length;
            }
            const std::string token = raw.substr(0, length);
            if (doc_path_token(token)) {
                DocPath item;
                item.path = token;
                item.start = line_start + pos + 1;
                item.length = length;
                out.push_back(std::move(item));
            }
            pos = close + 1;
        }
        if (line_end >= text.size()) break;
        line_start = line_end + 1;
    }
    return out;
}

struct DocPathIssue {
    fs::path file;
    std::string label;
    std::string path;
    size_t start = 0;
    size_t length = 0;
};

struct DocPathScan {
    int paths = 0;
    std::vector<DocPathIssue> broken;
};

DocPathScan scan_doc_paths(const fs::path& root, const std::vector<fs::path>& files,
                           FileCache& cache) {
    DocPathScan scan;
    for (const fs::path& file : files) {
        const auto& text = cache.read(file);
        if (!text) continue;
        std::error_code rel_ec;
        const std::string label = path_text(fs::relative(file, root, rel_ec));
        for (const DocPath& item : scan_doc_path_tokens(*text)) {
            ++scan.paths;
            std::error_code exists_ec;
            if (fs::exists(root / to_path(item.path), exists_ec)) continue;
            DocPathIssue issue;
            issue.file = file;
            issue.label = label;
            issue.path = item.path;
            issue.start = item.start;
            issue.length = item.length;
            scan.broken.push_back(std::move(issue));
        }
    }
    return scan;
}

std::string doc_path_issue_text(const DocPathIssue& issue) {
    return issue.label + " -> " + issue.path;
}

Check check_doc_paths(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "doc_paths";
    const DocPathScan scan = scan_doc_paths(root, doc_path_files(root), cache);
    if (scan.broken.empty()) {
        check.ok = true;
        check.detail = std::to_string(scan.paths) + " doc paths exist";
    } else {
        check.ok = false;
        std::vector<std::string> broken;
        for (const DocPathIssue& issue : scan.broken) broken.push_back(doc_path_issue_text(issue));
        check.detail = "broken: " + join_list(broken, "; ");
    }
    return check;
}

Check check_release_inputs(const fs::path& root) {
    Check check;
    check.name = "release_inputs";
    static const std::vector<std::string> required = {
        "scripts/make-installer.ps1",      "scripts/verify-update.py",
        "scripts/installer/install.cmd",   "scripts/installer/run.vbs",
        "scripts/installer/uninstall.cmd", "caesium-signatures.json",
        "LICENSE",                         "README.md",
        "docs/limitations.md",
    };
    int present = 0;
    std::vector<std::string> missing;
    for (const std::string& rel : required) {
        std::error_code ec;
        const fs::path path = root / to_path(rel);
        if (!fs::is_regular_file(path, ec) || fs::file_size(path, ec) == 0) {
            missing.push_back(rel);
            continue;
        }
        ++present;
    }
    int scripts = 0;
    std::error_code ec;
    const fs::path scripts_dir = root / "scripts";
    if (fs::is_directory(scripts_dir, ec)) {
        for (fs::directory_iterator it(scripts_dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code item_ec;
            if (!it->is_regular_file(item_ec)) continue;
            if (lower_ascii(path_text(it->path().extension())) != ".lua") continue;
            if (it->file_size(item_ec) == 0) continue;
            ++scripts;
        }
    }
    if (scripts == 0) {
        missing.push_back("scripts/*.lua");
    } else {
        present += scripts;
    }
    if (missing.empty()) {
        check.ok = true;
        check.detail = std::to_string(present) + " release inputs present";
    } else {
        check.ok = false;
        check.detail = "missing: " + join_list(missing, ", ");
    }
    return check;
}

Check check_render_refs(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "render_refs";
    const auto& build = cache.read(root / "docs" / "BUILD.md");
    if (!build) {
        check.ok = false;
        check.detail = "docs/BUILD.md missing";
        return check;
    }
    std::vector<std::string> names;
    for (const std::string& raw_line : split_lines(*build)) {
        if (raw_line.find("frames across") == std::string::npos) continue;
        size_t pos = 0;
        while ((pos = raw_line.find('`', pos)) != std::string::npos) {
            const size_t end = raw_line.find('`', pos + 1);
            if (end == std::string::npos) break;
            const std::string token = raw_line.substr(pos + 1, end - pos - 1);
            pos = end + 1;
            if (token.size() < 2 || token.front() != '-') continue;
            const bool valid = std::all_of(token.begin() + 1, token.end(), [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            });
            if (!valid) continue;
            if (std::find(names.begin(), names.end(), token) == names.end()) {
                names.push_back(token);
            }
        }
    }
    if (names.empty()) {
        check.ok = false;
        check.detail = "no render names found in the docs/BUILD.md render paragraph";
        return check;
    }
    std::vector<std::string> renders;
    std::error_code ec;
    const fs::path dir = root / "docs" / "renders";
    if (fs::is_directory(dir, ec)) {
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code item_ec;
            if (!it->is_regular_file(item_ec)) continue;
            if (lower_ascii(path_text(it->path().extension())) != ".png") continue;
            renders.push_back(path_text(it->path().filename()));
        }
    }
    std::vector<std::string> missing;
    for (const std::string& token : names) {
        const std::string suffix = token + ".png";
        bool found = false;
        for (const std::string& file : renders) {
            if (starts_with(file, "caesium-") && ends_with(file, suffix)) {
                found = true;
                break;
            }
        }
        if (!found) missing.push_back(token);
    }
    if (missing.empty()) {
        check.ok = true;
        check.detail = std::to_string(names.size()) + " named renders exist in docs/renders";
    } else {
        check.ok = false;
        check.detail = "missing from docs/renders: " + join_list(missing, ", ");
    }
    return check;
}

std::vector<std::string> agent_cli_flags_in_source(const std::string& source) {
    std::vector<std::string> flags;
    const std::string marker = "--agent-";
    size_t pos = 0;
    while ((pos = source.find(marker, pos)) != std::string::npos) {
        size_t end = pos + marker.size();
        while (end < source.size() &&
               (std::isalnum(static_cast<unsigned char>(source[end])) || source[end] == '-')) {
            ++end;
        }
        const std::string flag = source.substr(pos, end - pos);
        if (flag.size() > marker.size() &&
            std::find(flags.begin(), flags.end(), flag) == flags.end()) {
            flags.push_back(flag);
        }
        pos = end;
    }
    std::sort(flags.begin(), flags.end());
    return flags;
}

std::vector<std::string> readme_command_flags(const std::string& readme) {
    std::vector<std::string> flags;
    for (const std::string& raw : split_lines(readme)) {
        const std::string line = trim(raw);
        if (!starts_with(line, "caesium.exe --agent-")) continue;
        for (const std::string& flag : agent_cli_flags_in_source(line)) {
            if (std::find(flags.begin(), flags.end(), flag) == flags.end()) flags.push_back(flag);
        }
    }
    return flags;
}

Check check_readme_flags(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "readme_flags";
    const auto& main_cpp = cache.read(root / "src" / "ui" / "main.cpp");
    if (!main_cpp) {
        check.ok = false;
        check.detail = "src/ui/main.cpp missing";
        return check;
    }
    const std::vector<std::string> flags = agent_cli_flags_in_source(*main_cpp);
    if (flags.empty()) {
        check.ok = false;
        check.detail = "no --agent-* flags found in src/ui/main.cpp";
        return check;
    }
    const auto& readme = cache.read(root / "README.md");
    if (!readme) {
        check.ok = false;
        check.detail = "README.md missing";
        return check;
    }
    const std::vector<std::string> listed = readme_command_flags(*readme);
    std::vector<std::string> missing;
    for (const std::string& flag : flags) {
        if (std::find(listed.begin(), listed.end(), flag) == listed.end()) missing.push_back(flag);
    }
    if (missing.empty()) {
        check.ok = true;
        check.detail = std::to_string(flags.size()) + " CLI flags in the README command block";
    } else {
        check.ok = false;
        check.detail = "missing from README command block: " + join_list(missing, ", ");
    }
    return check;
}

const std::vector<std::string>& spanish_words() {
    static const std::vector<std::string> words = {
        "que",      "para",    "con",     "por",      "una",     "los",      "las",
        "está",     "están",   "también", "pero",     "como",    "más",      "cuando",
        "donde",    "hola",    "gracias", "español",  "sobre",   "entre",    "nada",
        "ahora",    "siempre", "nunca",   "aquí",     "así",     "muy",      "solo",
        "sólo",     "cada",    "otro",    "otra",     "puede",   "hacer",    "tiene",
        "desde",    "hasta",   "porque",  "qué",      "cómo",    "dónde",    "cuándo",
        "cuánto",   "bueno",   "buena",   "nuevo",    "nueva",   "archivo",  "carpeta",
        "prueba",   "pruebas",
    };
    return words;
}

std::string lower_ascii(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
}

bool word_boundary_before(const std::string& text, size_t pos) {
    if (pos == 0) return true;
    const unsigned char c = static_cast<unsigned char>(text[pos - 1]);
    return !(std::isalnum(c) || c == '_' || c >= 0x80);
}

bool word_boundary_after(const std::string& text, size_t end) {
    if (end >= text.size()) return true;
    const unsigned char c = static_cast<unsigned char>(text[end]);
    return !(std::isalnum(c) || c == '_' || c >= 0x80);
}

std::string find_spanish(const std::string& text) {
    // Spanish-only letters and punctuation are always a hit.
    for (const std::string& marker : {std::string("\xC3\xB1"), std::string("\xC3\x91"),
                                      std::string("\xC2\xBF"), std::string("\xC2\xA1")}) {
        if (text.find(marker) != std::string::npos) return "spanish punctuation";
    }
    const std::string lower = lower_ascii(text);
    for (const std::string& word : spanish_words()) {
        size_t pos = 0;
        while ((pos = lower.find(word, pos)) != std::string::npos) {
            if (word_boundary_before(lower, pos) && word_boundary_after(lower, pos + word.size())) {
                return word;
            }
            pos += 1;
        }
    }
    return {};
}

bool english_scan_extension(const std::string& ext) {
    static const std::vector<std::string> allowed = {
        ".md", ".txt", ".py", ".lua", ".hpp", ".cpp", ".json",
        ".yml", ".yaml", ".bat", ".cmd", ".ps1", ".vbs",
    };
    return std::find(allowed.begin(), allowed.end(), ext) != allowed.end();
}

bool skip_english_dir(const std::string& name) {
    return name == ".git" || name == "build" || name == "dist" || name == "out" ||
           name == "node_modules" || name == "renders" || name == "tests" || name == ".vs" ||
           name == "update_staging" || name == "__pycache__";
}

Check check_english(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "english";
    int files = 0;
    std::vector<std::string> hits;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        const fs::path path = it->path();
        const std::string name = path_text(path.filename());
        std::error_code item_ec;
        if (it->is_directory(item_ec)) {
            if (skip_english_dir(name)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(item_ec)) continue;
        if (starts_with(name, "agent-memory.archive-")) continue;
        const std::string ext = lower_ascii(path_text(path.extension()));
        if (!english_scan_extension(ext)) continue;
        std::error_code rel_ec;
        const std::string rel = path_text(fs::relative(path, root, rel_ec));
        if (rel_ec || rel.empty()) continue;
        if (rel == "src/agent.cpp") continue;  // holds the detector word list
        const auto& text = cache.read(path);
        if (!text) continue;
        ++files;
        const std::vector<std::string> lines = split_lines(*text);
        for (size_t i = 0; i < lines.size() && hits.size() < 3; ++i) {
            const std::string hit = find_spanish(lines[i]);
            if (!hit.empty()) {
                hits.push_back(rel + ":" + std::to_string(i + 1) + " '" + hit + "'");
            }
        }
        if (hits.size() >= 3) break;
    }
    if (hits.empty()) {
        check.ok = true;
        check.detail = std::to_string(files) + " files scanned, no Spanish leftovers";
    } else {
        check.ok = false;
        check.detail = "Spanish text in " + join_list(hits, ", ");
    }
    return check;
}

Check check_signatures(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "signatures";
    const auto& text = cache.read(root / "caesium-signatures.json");
    if (!text) {
        check.ok = false;
        check.detail = "caesium-signatures.json missing";
        return check;
    }
    std::string error;
    const auto root_value = json::parse(*text, error);
    if (!root_value || !root_value->is_object()) {
        check.ok = false;
        check.detail = "caesium-signatures.json is not valid json";
        return check;
    }
    const auto* schema = root_value->find("schema");
    if (!schema || !schema->is_number() || static_cast<int>(schema->as_number()) != 1) {
        check.ok = false;
        check.detail = "schema is not 1";
        return check;
    }
    const auto* module = root_value->find("module");
    if (!module || !module->is_string() || module->as_string().empty()) {
        check.ok = false;
        check.detail = "module is missing";
        return check;
    }
    const auto* symbols = root_value->find("symbols");
    if (!symbols || !symbols->is_array()) {
        check.ok = false;
        check.detail = "symbols is not a list";
        return check;
    }
    int symbol_count = 0;
    for (const auto& entry : symbols->items()) {
        if (!entry.is_object()) {
            check.ok = false;
            check.detail = "symbol entry is not an object";
            return check;
        }
        const auto* name = entry.find("name");
        if (!name || !name->is_string() || name->as_string().empty()) {
            check.ok = false;
            check.detail = "symbol entry has no name";
            return check;
        }
        const auto* pattern = entry.find("pattern");
        if (!pattern || !pattern->is_string()) {
            check.ok = false;
            check.detail = "symbol '" + name->as_string() + "' has no pattern";
            return check;
        }
        std::string compile_error;
        if (!signature::compile(pattern->as_string(), compile_error)) {
            check.ok = false;
            check.detail = "symbol '" + name->as_string() + "': " + compile_error;
            return check;
        }
        ++symbol_count;
    }
    int hook_count = 0;
    if (const auto* hooks = root_value->find("vm_hooks"); hooks && hooks->is_array()) {
        for (const auto& entry : hooks->items()) {
            if (!entry.is_object()) continue;
            const auto* name = entry.find("name");
            const auto* pattern = entry.find("pattern");
            if (!name || !name->is_string() || !pattern || !pattern->is_string()) continue;
            std::string compile_error;
            if (!signature::compile(pattern->as_string(), compile_error)) {
                check.ok = false;
                check.detail = "vm_hooks entry '" + name->as_string() + "': " + compile_error;
                return check;
            }
            ++hook_count;
        }
    }
    check.ok = true;
    check.detail = "schema 1, module " + module->as_string() + ", " + std::to_string(symbol_count) +
                   " symbols, " + std::to_string(hook_count) + " vm hooks";
    return check;
}

Check check_fixtures(const fs::path& root) {
    Check check;
    check.name = "fixtures";
    const fs::path dir = root / "tests" / "fixtures";
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        check.ok = false;
        check.detail = "tests/fixtures is missing";
        return check;
    }
    int count = 0;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        if (lower_ascii(path_text(it->path().extension())) != ".json") continue;
        const auto text = read_file(it->path());
        if (!text) {
            check.ok = false;
            check.detail = "could not read " + path_text(it->path().filename());
            return check;
        }
        std::string error;
        const auto value = json::parse(*text, error);
        if (!value) {
            check.ok = false;
            check.detail = path_text(it->path().filename()) + " is not valid json";
            return check;
        }
        if (path_text(it->path().filename()) == "offsets_version_live.json") {
            if (!value->is_object() || !value->find("platform") || !value->find("version") ||
                !value->find("offsets")) {
                check.ok = false;
                check.detail = "offsets_version_live.json is missing platform, version or offsets";
                return check;
            }
        }
        ++count;
    }
    if (ec) {
        check.ok = false;
        check.detail = "could not list tests/fixtures";
        return check;
    }
    if (count == 0) {
        check.ok = false;
        check.detail = "tests/fixtures has no json files";
        return check;
    }
    check.ok = true;
    check.detail = std::to_string(count) + " fixture files parse";
    return check;
}

Check check_settings() {
    Check check;
    check.name = "settings";
    settings_io::Snapshot snapshot;
    const std::string text = settings_io::to_json(snapshot);
    std::string error;
    settings_io::Snapshot parsed;
    if (!settings_io::from_json(text, parsed, error)) {
        check.ok = false;
        check.detail = "default settings do not round-trip: " + error;
        return check;
    }
    const bool same = parsed.theme == snapshot.theme && parsed.follow == snapshot.follow &&
                      parsed.font_size == snapshot.font_size &&
                      parsed.auto_save == snapshot.auto_save;
    const bool limits = settings_io::valid_theme("carbon") && !settings_io::valid_theme("nope") &&
                        settings_io::clamp_font_size(100) == settings_io::kMaxFontSize &&
                        settings_io::clamp_font_size(1) == settings_io::kMinFontSize &&
                        settings_io::step_font_size(20, 2) == 22 &&
                        settings_io::step_font_size(20, -50) == settings_io::kMinFontSize;
    if (!same || !limits) {
        check.ok = false;
        check.detail = "settings round-trip or limits failed";
        return check;
    }
    check.ok = true;
    check.detail = "settings round-trip and limits ok";
    return check;
}

bool stat_valid(const Stat& stat) {
    return stat.tries == stat.wins + stat.losses && stat.streak >= 0 && stat.streak <= stat.losses;
}

Check check_memory(const MemoryFileState& state) {
    Check check;
    check.name = "memory";
    if (!state.valid) {
        check.ok = false;
        check.detail = state.error.empty() ? "agent-memory.json is not valid" : state.error;
        return check;
    }
    const Memory& memory = state.memory;
    if (memory.history.size() > kMaxHistory) {
        check.ok = false;
        check.detail = "history has " + std::to_string(memory.history.size()) + " entries (max " +
                       std::to_string(kMaxHistory) + ")";
        return check;
    }
    for (const auto& [kind, stat] : memory.stats) {
        if (!stat_valid(stat)) {
            check.ok = false;
            check.detail = "stats for " + kind + " do not add up";
            return check;
        }
    }
    size_t context_count = 0;
    for (const auto& [kind, by_context] : memory.contexts) {
        const auto kind_it = memory.stats.find(kind);
        for (const auto& [context, stat] : by_context) {
            ++context_count;
            if (!stat_valid(stat)) {
                check.ok = false;
                check.detail = "context stats for " + kind + " / " + context + " do not add up";
                return check;
            }
            if (kind_it == memory.stats.end()) {
                check.ok = false;
                check.detail = "context stats for " + kind + " have no kind stats";
                return check;
            }
            if (stat.tries > kind_it->second.tries) {
                check.ok = false;
                check.detail = "context stats for " + kind + " / " + context + " exceed kind tries";
                return check;
            }
        }
    }
    for (const Blocked& entry : memory.blocked) {
        if (entry.failures < 2) {
            check.ok = false;
            check.detail = "blocked entry " + entry.kind + " has fewer than 2 failures";
            return check;
        }
        if (entry.kind.empty() || entry.context.empty()) {
            check.ok = false;
            check.detail = "blocked entry has no kind or context";
            return check;
        }
        if (!entry.retry_after.empty() && epoch_from_iso(entry.retry_after) <= 0) {
            check.ok = false;
            check.detail = "blocked entry " + entry.kind + " has an invalid retry_after";
            return check;
        }
    }
    for (const HistoryEntry& entry : memory.history) {
        if (entry.kind.empty() || entry.context.empty() || entry.ts.empty()) {
            check.ok = false;
            check.detail = "history entry is missing ts, kind or context";
            return check;
        }
    }
    check.ok = true;
    check.detail = "valid memory, " + std::to_string(memory.history.size()) + " history entries, " +
                   std::to_string(memory.stats.size()) + " kinds, " +
                   std::to_string(context_count) + " contexts, " +
                   std::to_string(memory.cycles) + " cycles";
    return check;
}

Check check_ci_workflows(const fs::path& root) {
    Check check;
    check.name = "ci_workflows";
    const fs::path ci = root / ".github" / "workflows" / "ci.yml";
    const fs::path release = root / ".github" / "workflows" / "release.yml";
    std::error_code ec;
    if (!fs::is_regular_file(ci, ec) || !fs::is_regular_file(release, ec)) {
        check.ok = false;
        check.detail = "ci.yml or release.yml is missing";
        return check;
    }
    check.ok = true;
    check.detail = "ci.yml and release.yml present";
    return check;
}

bool is_hex_sha(const std::string& text) {
    if (text.size() != 40) return false;
    for (const char c : text) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                         (c >= 'A' && c <= 'F');
        if (!hex) return false;
    }
    return true;
}

Check check_workflows_pinned(const fs::path& root, FileCache& cache) {
    Check check;
    check.name = "workflows_pinned";
    const fs::path dir = root / ".github" / "workflows";
    std::vector<fs::path> files;
    std::error_code ec;
    if (fs::is_directory(dir, ec)) {
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string ext = lower_ascii(path_text(it->path().extension()));
            if (ext == ".yml" || ext == ".yaml") files.push_back(it->path());
        }
    }
    if (files.empty()) {
        check.ok = false;
        check.detail = ".github/workflows has no yml files";
        return check;
    }
    std::sort(files.begin(), files.end());
    int pinned = 0;
    std::vector<std::string> problems;
    for (const fs::path& file : files) {
        const auto& text = cache.read(file);
        const std::string label = path_text(file.filename());
        if (!text) {
            problems.push_back(label + " could not be read");
            continue;
        }
        bool has_permissions = false;
        for (const std::string& raw : split_lines(*text)) {
            const std::string line = trim(raw);
            if (starts_with(line, "permissions:")) has_permissions = true;
            if (!starts_with(line, "- uses:") && !starts_with(line, "uses:")) continue;
            const size_t uses_at = line.find("uses:");
            std::string value = line.substr(uses_at + 5);
            const size_t comment = value.find('#');
            if (comment != std::string::npos) value.resize(comment);
            value = trim(value);
            if (value.empty() || starts_with(value, "./")) continue;
            const size_t at = value.rfind('@');
            if (at == std::string::npos || !is_hex_sha(value.substr(at + 1))) {
                problems.push_back(label + " uses " + value);
            } else {
                ++pinned;
            }
        }
        if (!has_permissions) problems.push_back(label + " has no permissions block");
    }
    if (!problems.empty()) {
        check.ok = false;
        check.detail = join_list(problems, "; ");
        return check;
    }
    check.ok = true;
    check.detail = std::to_string(pinned) + " pinned actions in " +
                   std::to_string(files.size()) + " workflows with permissions";
    return check;
}

Check check_deps(const fs::path& root, DepsInfo& deps, FileCache& cache) {
    Check check;
    check.name = "deps_pinned";
    deps = DepsInfo{};
    const auto& cmake = cache.read(root / "CMakeLists.txt");
    if (!cmake) {
        check.ok = false;
        check.detail = "CMakeLists.txt missing";
        deps.missing = 3;
        return check;
    }
    const std::string text = *cmake;
    std::vector<std::string> parts;
    std::vector<std::string> missing;
    auto grab = [&](const std::string& marker, const std::string& label, bool shorten) {
        const size_t pos = text.find(marker);
        if (pos == std::string::npos) {
            missing.push_back(label);
            return;
        }
        size_t i = pos + marker.size();
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
        const size_t start = i;
        while (i < text.size() && text[i] != ')' && text[i] != '\n' && text[i] != '\r' &&
               text[i] != ' ' && text[i] != '\t') {
            ++i;
        }
        const std::string value = text.substr(start, i - start);
        if (value.empty()) {
            missing.push_back(label);
            return;
        }
        deps.pinned += 1;
        parts.push_back(label + " " + (shorten && value.size() > 8 ? value.substr(0, 8) : value));
    };
    grab("GIT_TAG ", "Luau", false);
    grab("set(IMGUI_VERSION ", "ImGui", false);
    grab("set(CAESIUM_EDITOR_REV ", "editor", true);
    deps.missing = static_cast<int>(missing.size());
    deps.outdated = 0;
    deps.detail = deps.missing == 0 ? "3 pinned: " + join_list(parts, ", ")
                                    : "unpinned: " + join_list(missing, ", ");
    check.ok = deps.missing == 0;
    check.detail = deps.detail;
    return check;
}

std::vector<Check> run_checks(const fs::path& root, const MemoryFileState& memory_state,
                              const std::string& built_version, DepsInfo& deps, FileCache& cache,
                              std::string* slowest_name = nullptr,
                              long long* slowest_ms = nullptr,
                              std::vector<std::pair<std::string, long long>>* times = nullptr) {
    std::vector<Check> checks;
    if (slowest_ms) *slowest_ms = -1;
    auto timed = [&](const std::function<Check()>& run) {
        const auto started = std::chrono::steady_clock::now();
        Check check = run();
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - started)
                                 .count();
        if (slowest_name && slowest_ms && ms > *slowest_ms) {
            *slowest_name = check.name;
            *slowest_ms = ms;
        }
        if (times) times->emplace_back(check.name, ms);
        checks.push_back(std::move(check));
    };
    timed([&] { return check_version_consistency(root, built_version, cache); });
    timed([&] { return check_readme_truth(root, cache); });
    timed([&] { return check_render_count(root, cache); });
    timed([&] { return check_docs_index(root, cache); });
    timed([&] { return check_docs_links(root, cache); });
    timed([&] { return check_docs_anchors(root, cache); });
    timed([&] { return check_doc_paths(root, cache); });
    timed([&] { return check_readme_flags(root, cache); });
    timed([&] { return check_english(root, cache); });
    timed([&] { return check_signatures(root, cache); });
    timed([&] { return check_fixtures(root); });
    timed([&] { return check_settings(); });
    timed([&] { return check_memory(memory_state); });
    timed([&] { return check_ci_workflows(root); });
    timed([&] { return check_workflows_pinned(root, cache); });
    timed([&] { return check_deps(root, deps, cache); });
    timed([&] { return check_release_inputs(root); });
    timed([&] { return check_render_refs(root, cache); });
    return checks;
}

ActionOptions resolve_options(ActionOptions options) {
    if (options.repo_root.empty()) {
        options.repo_root = find_repo_root(options.start_dir, options.extra_dir);
    }
    if (options.memory_path.empty() && !options.repo_root.empty()) {
        options.memory_path = default_memory_path(options.repo_root);
    }
    return options;
}

// ---- actions --------------------------------------------------------------

bool sync_version_files(const fs::path& root, const std::string& built_version, bool dry_run,
                        ActionResult& result) {
    const auto cmake = read_file(root / "CMakeLists.txt");
    const std::string version = cmake ? extract_cmake_version(*cmake) : std::string();
    if (version.empty()) {
        result = {false, false, "CMakeLists.txt has no project version"};
        return false;
    }
    struct FileEdit {
        fs::path path;
        std::string label;
        std::function<bool(std::string&)> edit;
    };
    auto edit_readme = [&](std::string& text) {
        bool changed = false;
        size_t pos = 0;
        const std::string marker = "Download Caesium ";
        while ((pos = text.find(marker, pos)) != std::string::npos) {
            const size_t at = pos + marker.size();
            const std::string found = parse_semver_at(text, at);
            if (found.empty()) break;
            if (found != version) {
                text.replace(at, found.size(), version);
                changed = true;
            }
            pos = at + version.size();
        }
        pos = 0;
        const std::string prefix = "caesium-";
        while ((pos = text.find(prefix, pos)) != std::string::npos) {
            const size_t at = pos + prefix.size();
            const std::string found = parse_semver_at(text, at);
            if (found.empty()) {
                pos = at;
                continue;
            }
            const size_t after = at + found.size();
            const bool setup = text.compare(after, 10, "-setup.exe") == 0;
            const bool zip = text.compare(after, 4, ".zip") == 0;
            if ((setup || zip) && found != version) {
                text.replace(at, found.size(), version);
                changed = true;
                pos = at + version.size();
            } else {
                pos = at;
            }
        }
        return changed;
    };
    auto edit_notes = [&](std::string& text) { return rewrite_leading_version(text, version); };
    auto edit_changelog = [&](std::string& text) {
        return rewrite_heading_version(text, "## ", version);
    };
    auto edit_limitations = [&](std::string& text) {
        return rewrite_after_marker(text, "Caesium ", " is a foundation", version);
    };
    auto edit_features = [&](std::string& text) {
        return rewrite_heading_version(text, "## ", version);
    };
    const std::vector<FileEdit> edits = {
        {root / "README.md", "README.md", edit_readme},
        {root / "docs" / "RELEASE_NOTES.md", "docs/RELEASE_NOTES.md", edit_notes},
        {root / "CHANGELOG.md", "CHANGELOG.md", edit_changelog},
        {root / "docs" / "limitations.md", "docs/limitations.md", edit_limitations},
        {root / "docs" / "FEATURES.md", "docs/FEATURES.md", edit_features},
    };
    std::vector<std::pair<fs::path, std::string>> writes;
    std::vector<std::string> changed_names;
    std::vector<std::string> missing;
    for (const FileEdit& item : edits) {
        const auto text = read_file(item.path);
        if (!text) {
            missing.push_back(item.label);
            continue;
        }
        std::string next = *text;
        const bool changed = item.edit(next);
        if (changed && next != *text) {
            changed_names.push_back(item.label);
            writes.emplace_back(item.path, std::move(next));
        }
    }
    if (!missing.empty()) {
        result = {false, false, "missing files: " + join_list(missing, ", ")};
        return false;
    }
    const bool build_mismatch = !built_version.empty() && built_version != version;
    if (writes.empty()) {
        if (build_mismatch) {
            result = {false, false, "version strings already name " + version +
                                        ", but this build reports " + built_version + "; rebuild to match"};
            return false;
        }
        result = {true, false, "version strings already name " + version};
        return true;
    }
    if (dry_run) {
        result = {true, true, "dry run: would update " + join_list(changed_names, ", ") + " to " +
                                  version + (build_mismatch ? " (build still reports " + built_version + ")" : "")};
        return true;
    }
    std::string error;
    for (const auto& [path, text] : writes) {
        if (!write_file_atomic(path, text, error)) {
            result = {false, false, error};
            return false;
        }
    }
    if (build_mismatch) {
        result = {false, true, "updated " + join_list(changed_names, ", ") + " to " + version +
                                   ", but this build reports " + built_version + "; rebuild to match"};
        return false;
    }
    result = {true, true, "updated " + join_list(changed_names, ", ") + " to " + version};
    return true;
}

bool sync_render_count(const fs::path& root, bool dry_run, ActionResult& result) {
    int actual = 0;
    std::string error;
    count_render_pngs(root, actual, error);
    if (!error.empty()) {
        result = {false, false, error};
        return false;
    }
    struct Edit {
        fs::path path;
        std::string label;
        std::vector<std::pair<size_t, size_t>> spans;  // offsets in original text
    };
    std::vector<Edit> edits;
    auto collect = [&](const fs::path& path, const std::string& label, bool readme) {
        const auto text = read_file(path);
        if (!text) return false;
        Edit edit{path, label, {}};
        if (readme) {
            size_t start = 0, length = 0;
            if (const auto claim = find_readme_render_claim(*text, &start, &length)) {
                if (*claim != actual) edit.spans.emplace_back(start, length);
            }
        } else {
            auto add = [&](const std::string& marker, const std::string& suffix) {
                size_t pos = 0;
                while (pos < text->size()) {
                    const std::string rest = text->substr(pos);
                    size_t start = 0, length = 0;
                    const auto claim = find_number_after(rest, marker, suffix, &start, &length);
                    if (!claim) break;
                    if (*claim != actual) edit.spans.emplace_back(pos + start, length);
                    pos += start + length;
                }
            };
            add(": ", " frames across");
            add("draws ", " real workspace frames");
        }
        edits.push_back(std::move(edit));
        return true;
    };
    if (!collect(root / "README.md", "README.md", true)) {
        result = {false, false, "README.md missing"};
        return false;
    }
    if (!collect(root / "docs" / "BUILD.md", "docs/BUILD.md", false)) {
        result = {false, false, "docs/BUILD.md missing"};
        return false;
    }
    bool any_spans = false;
    for (const Edit& edit : edits) any_spans = any_spans || !edit.spans.empty();
    if (!any_spans) {
        const auto readme = read_file(root / "README.md");
        const auto build = read_file(root / "docs" / "BUILD.md");
        const bool has_claim =
            (readme && find_readme_render_claim(*readme).has_value()) ||
            (build && (find_number_after(*build, ": ", " frames across").has_value() ||
                       find_number_after(*build, "draws ", " real workspace frames").has_value()));
        if (!has_claim) {
            result = {false, false, "no render count claim found"};
            return false;
        }
        result = {true, false, "render count already " + std::to_string(actual)};
        return true;
    }
    std::vector<std::string> changed_labels;
    std::vector<std::pair<fs::path, std::string>> writes;
    for (const Edit& edit : edits) {
        if (edit.spans.empty()) continue;
        auto text = read_file(edit.path);
        if (!text) continue;
        // Replace from the back so earlier offsets stay valid.
        for (auto it = edit.spans.rbegin(); it != edit.spans.rend(); ++it) {
            update_number_at(*text, it->first, it->second, actual);
        }
        changed_labels.push_back(edit.label);
        writes.emplace_back(edit.path, std::move(*text));
    }
    if (dry_run) {
        result = {true, true, "dry run: would update the render count to " + std::to_string(actual) +
                                  " in " + join_list(changed_labels, ", ")};
        return true;
    }
    std::string write_error;
    for (const auto& [path, text] : writes) {
        if (!write_file_atomic(path, text, write_error)) {
            result = {false, false, write_error};
            return false;
        }
    }
    result = {true, true, "updated the render count to " + std::to_string(actual) + " in " +
                              join_list(changed_labels, ", ")};
    return true;
}

bool sync_docs_index(const fs::path& root, bool dry_run, ActionResult& result) {
    const std::vector<std::string> docs = round_doc_versions(root);
    if (docs.empty()) {
        result = {false, false, "docs/research has no round notes"};
        return false;
    }
    const auto readme = read_file(root / "README.md");
    if (!readme) {
        result = {false, false, "README.md missing"};
        return false;
    }
    std::vector<std::string> lines = split_lines(*readme);
    const bool trailing = !readme->empty() && readme->back() == '\n';
    const std::string eol = line_ending_of(lines);
    const std::vector<RoundEntry> entries = parse_readme_round_entries(*readme);

    struct Entry {
        std::string version;
        std::vector<std::string> lines;
    };
    std::vector<Entry> kept;
    std::vector<std::string> changed;
    std::vector<std::string> seen;
    for (const RoundEntry& entry : entries) {
        if (std::find(seen.begin(), seen.end(), entry.version) != seen.end()) {
            changed.push_back("removed duplicate " + entry.version);
            continue;
        }
        seen.push_back(entry.version);
        Entry item;
        item.version = entry.version;
        if (entry.description.empty()) {
            item.lines = wrap_round_entry_lines(entry.version, round_doc_description(root, entry.version), eol);
            changed.push_back("filled description for " + entry.version);
        } else {
            for (size_t i = entry.start_line; i <= entry.end_line && i < lines.size(); ++i) {
                item.lines.push_back(lines[i]);
            }
        }
        kept.push_back(std::move(item));
    }
    for (const std::string& version : docs) {
        if (std::find(seen.begin(), seen.end(), version) != seen.end()) continue;
        seen.push_back(version);
        Entry item;
        item.version = version;
        item.lines = wrap_round_entry_lines(version, round_doc_description(root, version), eol);
        kept.push_back(std::move(item));
        changed.push_back("added " + version);
    }
    std::stable_sort(kept.begin(), kept.end(), [](const Entry& a, const Entry& b) {
        const auto va = parse_version(a.version);
        const auto vb = parse_version(b.version);
        if (!va || !vb) return a.version < b.version;
        return compare_versions(*va, *vb) < 0;
    });
    std::vector<std::string> block;
    for (const Entry& entry : kept) {
        block.insert(block.end(), entry.lines.begin(), entry.lines.end());
    }
    if (changed.empty() && !entries.empty()) {
        std::vector<std::string> current;
        const size_t first = entries.front().start_line;
        const size_t last = entries.back().end_line;
        for (size_t i = first; i <= last && i < lines.size(); ++i) current.push_back(lines[i]);
        if (current == block) {
            result = {true, false, "all " + std::to_string(docs.size()) +
                                       " round docs are linked in README in order"};
            return true;
        }
    }
    std::vector<std::string> next_lines;
    if (entries.empty()) {
        size_t insert_at = lines.size();
        for (size_t i = 0; i < lines.size(); ++i) {
            if (trim(lines[i]) == "## License") {
                insert_at = i;
                break;
            }
        }
        next_lines.insert(next_lines.end(), lines.begin(),
                          lines.begin() + static_cast<std::ptrdiff_t>(insert_at));
        next_lines.insert(next_lines.end(), block.begin(), block.end());
        next_lines.insert(next_lines.end(),
                          lines.begin() + static_cast<std::ptrdiff_t>(insert_at), lines.end());
    } else {
        const size_t first = entries.front().start_line;
        const size_t last = entries.back().end_line;
        next_lines.insert(next_lines.end(), lines.begin(),
                          lines.begin() + static_cast<std::ptrdiff_t>(first));
        next_lines.insert(next_lines.end(), block.begin(), block.end());
        if (last + 1 < lines.size()) {
            next_lines.insert(next_lines.end(),
                              lines.begin() + static_cast<std::ptrdiff_t>(last + 1), lines.end());
        }
    }
    const std::string next = join_lines(next_lines, trailing);
    if (next == *readme) {
        result = {true, false, "all " + std::to_string(docs.size()) +
                                   " round docs are linked in README in order"};
        return true;
    }
    if (changed.empty()) changed.push_back("sorted by version");
    if (dry_run) {
        result = {true, true, "dry run: would update the README docs index: " +
                                  join_list(changed, ", ")};
        return true;
    }
    std::string error;
    if (!write_file_atomic(root / "README.md", next, error)) {
        result = {false, false, error};
        return false;
    }
    result = {true, true, "updated the README docs index: " + join_list(changed, ", ")};
    return true;
}

std::string clean_doc_context(const std::string& context) {
    if (context.empty()) return {};
    if (context.find("..") != std::string::npos) return {};
    if (context.size() >= 2 && context[1] == ':') return {};
    if (context.front() == '/' || context.front() == '\\') return {};
    return context;
}

std::optional<std::string> unique_repo_file(const fs::path& root, const std::string& basename) {
    if (basename.empty()) return std::nullopt;
    std::vector<fs::path> matches;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code item_ec;
        if (it->is_directory(item_ec)) {
            const std::string name = path_text(it->path().filename());
            if (name == ".git" || name == "build" || name == "dist" || name == "out" ||
                name == "node_modules" || name == ".vs" || name == "update_staging" ||
                name == "__pycache__") {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!it->is_regular_file(item_ec)) continue;
        if (path_text(it->path().filename()) == basename) {
            matches.push_back(it->path());
            if (matches.size() > 1) return std::nullopt;
        }
    }
    if (matches.size() == 1) return path_text(matches.front());
    return std::nullopt;
}

bool fix_docs_links(const fs::path& root, const std::string& context, bool dry_run,
                    ActionResult& result) {
    std::vector<fs::path> files;
    const std::string ctx = clean_doc_context(context);
    if (!ctx.empty()) {
        const fs::path file = root / to_path(ctx);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            result = {false, false, "docs file not found: " + ctx};
            return false;
        }
        files.push_back(file);
    } else {
        files = doc_link_files(root);
    }
    struct FileEdit {
        fs::path path;
        std::string label;
        std::string text;
    };
    struct Fix {
        size_t start = 0;
        size_t length = 0;
        std::string target;
    };
    std::vector<FileEdit> writes;
    std::vector<std::string> fixed;
    std::vector<std::string> unresolved;
    for (const fs::path& file : files) {
        const auto text = read_file(file);
        std::error_code rel_ec;
        const std::string label = path_text(fs::relative(file, root, rel_ec));
        if (!text) {
            unresolved.push_back(label + " -> could not read");
            continue;
        }
        std::vector<Fix> fixes;
        for (const DocLink& link : scan_doc_links(*text)) {
            if (!doc_link_broken(file, link.target)) continue;
            std::string next_target;
            if (link.target.find('\\') != std::string::npos) {
                const std::string normalized = replace_all(link.target, "\\", "/");
                std::error_code exists_ec;
                if (fs::exists(file.parent_path() / to_path(normalized), exists_ec)) {
                    next_target = normalized;
                }
            }
            if (next_target.empty()) {
                const size_t slash = link.target.find_last_of("/\\");
                const std::string base =
                    slash == std::string::npos ? link.target : link.target.substr(slash + 1);
                if (const auto match = unique_repo_file(root, base)) {
                    std::error_code rel2_ec;
                    const std::string rel =
                        path_text(fs::relative(to_path(*match), file.parent_path(), rel2_ec));
                    std::error_code exists_ec;
                    if (!rel2_ec && !rel.empty() &&
                        fs::exists(file.parent_path() / to_path(rel), exists_ec)) {
                        next_target = rel;
                    }
                }
            }
            if (!next_target.empty() && next_target != link.target) {
                fixes.push_back({link.start, link.length, next_target});
                fixed.push_back(label + " -> " + next_target);
            } else {
                unresolved.push_back(label + " -> " + link.target);
            }
        }
        if (fixes.empty()) continue;
        std::string next = *text;
        std::sort(fixes.begin(), fixes.end(),
                  [](const Fix& a, const Fix& b) { return a.start > b.start; });
        for (const Fix& fix : fixes) {
            if (fix.start + fix.length <= next.size()) {
                next.replace(fix.start, fix.length, fix.target);
            }
        }
        writes.push_back({file, label, std::move(next)});
    }
    if (writes.empty() && unresolved.empty()) {
        result = {true, false,
                  ctx.empty() ? "docs links already resolve" : "links in " + ctx + " already resolve"};
        return true;
    }
    if (dry_run) {
        if (!unresolved.empty()) {
            std::string detail = "dry run: cannot resolve " + join_list(unresolved, ", ");
            if (!fixed.empty()) detail += "; would fix " + join_list(fixed, ", ");
            result = {false, false, detail};
            return false;
        }
        result = {true, true, "dry run: would fix " + join_list(fixed, ", ")};
        return true;
    }
    std::string error;
    for (const FileEdit& edit : writes) {
        if (!write_file_atomic(edit.path, edit.text, error)) {
            result = {false, false, error};
            return false;
        }
    }
    if (!unresolved.empty()) {
        std::string detail = "cannot resolve " + join_list(unresolved, ", ");
        if (!fixed.empty()) detail = "fixed " + join_list(fixed, ", ") + "; " + detail;
        result = {false, !fixed.empty(), detail};
        return false;
    }
    result = {true, true, "fixed " + join_list(fixed, ", ")};
    return true;
}

bool fix_docs_anchors(const fs::path& root, const std::string& context, bool dry_run,
                      ActionResult& result) {
    std::vector<fs::path> files;
    const std::string ctx = clean_doc_context(context);
    if (!ctx.empty()) {
        const fs::path file = root / to_path(ctx);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            result = {false, false, "docs file not found: " + ctx};
            return false;
        }
        files.push_back(file);
    } else {
        files = doc_link_files(root);
    }
    FileCache cache;
    const AnchorScan scan = scan_doc_anchors(root, files, cache);
    if (scan.broken.empty()) {
        result = {true, false,
                  ctx.empty() ? "doc anchors already resolve"
                              : "anchors in " + ctx + " already resolve"};
        return true;
    }
    struct FileEdit {
        fs::path path;
        std::string text;
    };
    std::map<std::string, std::vector<const AnchorIssue*>> by_file;
    std::vector<std::string> fixed;
    std::vector<std::string> unresolved;
    for (const AnchorIssue& issue : scan.broken) {
        if (issue.fixed.empty()) {
            unresolved.push_back(anchor_issue_text(issue));
            continue;
        }
        by_file[path_text(issue.file)].push_back(&issue);
        fixed.push_back(issue.label + " -> #" + issue.fixed);
    }
    std::vector<FileEdit> writes;
    for (const auto& [key, issues] : by_file) {
        (void)key;
        const fs::path& file = issues.front()->file;
        const auto& text = cache.read(file);
        if (!text) continue;
        std::string next = *text;
        std::vector<const AnchorIssue*> ordered = issues;
        std::sort(ordered.begin(), ordered.end(), [](const AnchorIssue* a, const AnchorIssue* b) {
            return a->start > b->start;
        });
        for (const AnchorIssue* issue : ordered) {
            if (issue->start + issue->length <= next.size()) {
                next.replace(issue->start, issue->length, issue->fixed);
            }
        }
        writes.push_back({file, std::move(next)});
    }
    if (dry_run) {
        if (!unresolved.empty()) {
            std::string detail = "dry run: cannot resolve " + join_list(unresolved, ", ");
            if (!fixed.empty()) detail += "; would fix " + join_list(fixed, ", ");
            result = {false, false, detail};
            return false;
        }
        result = {true, true, "dry run: would fix " + join_list(fixed, ", ")};
        return true;
    }
    std::string error;
    for (const FileEdit& edit : writes) {
        if (!write_file_atomic(edit.path, edit.text, error)) {
            result = {false, false, error};
            return false;
        }
    }
    if (!unresolved.empty()) {
        std::string detail = "cannot resolve " + join_list(unresolved, ", ");
        if (!fixed.empty()) detail = "fixed " + join_list(fixed, ", ") + "; " + detail;
        result = {false, !fixed.empty(), detail};
        return false;
    }
    result = {true, true, "fixed " + join_list(fixed, ", ")};
    return true;
}

bool fix_docs_paths(const fs::path& root, const std::string& context, bool dry_run,
                    ActionResult& result) {
    std::vector<fs::path> files;
    const std::string ctx = clean_doc_context(context);
    if (!ctx.empty()) {
        const fs::path file = root / to_path(ctx);
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            result = {false, false, "docs file not found: " + ctx};
            return false;
        }
        files.push_back(file);
    } else {
        files = doc_path_files(root);
    }
    FileCache cache;
    const DocPathScan scan = scan_doc_paths(root, files, cache);
    if (scan.broken.empty()) {
        result = {true, false,
                  ctx.empty() ? "doc paths already exist" : "paths in " + ctx + " already exist"};
        return true;
    }
    struct FileEdit {
        fs::path path;
        std::string text;
    };
    struct Fix {
        size_t start = 0;
        size_t length = 0;
        std::string target;
    };
    std::map<std::string, std::vector<Fix>> fixes_by_file;
    std::vector<std::string> fixed;
    std::vector<std::string> unresolved;
    for (const DocPathIssue& issue : scan.broken) {
        const size_t slash = issue.path.find_last_of('/');
        const std::string base =
            slash == std::string::npos ? issue.path : issue.path.substr(slash + 1);
        std::string next_path;
        if (const auto match = unique_repo_file(root, base)) {
            std::error_code rel_ec;
            const std::string rel = path_text(fs::relative(to_path(*match), root, rel_ec));
            if (!rel_ec && !rel.empty()) next_path = rel;
        }
        if (next_path.empty() || next_path == issue.path) {
            unresolved.push_back(doc_path_issue_text(issue));
            continue;
        }
        fixes_by_file[path_text(issue.file)].push_back({issue.start, issue.length, next_path});
        fixed.push_back(issue.label + " -> " + next_path);
    }
    std::vector<FileEdit> writes;
    for (const auto& [key, fixes] : fixes_by_file) {
        (void)key;
        const fs::path file = to_path(key);
        const auto& text = cache.read(file);
        if (!text) continue;
        std::string next = *text;
        std::vector<Fix> ordered = fixes;
        std::sort(ordered.begin(), ordered.end(),
                  [](const Fix& a, const Fix& b) { return a.start > b.start; });
        for (const Fix& fix : ordered) {
            if (fix.start + fix.length <= next.size()) {
                next.replace(fix.start, fix.length, fix.target);
            }
        }
        writes.push_back({file, std::move(next)});
    }
    if (dry_run) {
        if (!unresolved.empty()) {
            std::string detail = "dry run: cannot resolve " + join_list(unresolved, ", ");
            if (!fixed.empty()) detail += "; would fix " + join_list(fixed, ", ");
            result = {false, false, detail};
            return false;
        }
        result = {true, true, "dry run: would fix " + join_list(fixed, ", ")};
        return true;
    }
    std::string error;
    for (const FileEdit& edit : writes) {
        if (!write_file_atomic(edit.path, edit.text, error)) {
            result = {false, false, error};
            return false;
        }
    }
    if (!unresolved.empty()) {
        std::string detail = "cannot resolve " + join_list(unresolved, ", ");
        if (!fixed.empty()) detail = "fixed " + join_list(fixed, ", ") + "; " + detail;
        result = {false, !fixed.empty(), detail};
        return false;
    }
    result = {true, true, "fixed " + join_list(fixed, ", ")};
    return true;
}

struct FlagDoc {
    const char* flag;
    const char* args;
    const char* note;
};

const std::vector<FlagDoc>& agent_flag_docs() {
    static const std::vector<FlagDoc> docs = {
        {"--agent-run", "", "observe, decide, act the best action, learn"},
        {"--agent-status", "", "hit rate, per-kind stats, blocked list, last outcome"},
        {"--agent-json", "", "print the cycle or status as json"},
        {"--agent-dry-run", "", "report what would change without writing files or memory"},
        {"--agent-reset", "", "archive memory and start fresh"},
        {"--agent-root", " <dir>", "point at another checkout"},
        {"--agent-cooldown", " <sec>", "blocked retry cooldown, default 21600"},
    };
    return docs;
}

std::string readme_flag_line(const std::string& flag) {
    std::string args;
    std::string note = "repo agent flag";
    for (const FlagDoc& doc : agent_flag_docs()) {
        if (flag == doc.flag) {
            args = doc.args;
            note = doc.note;
            break;
        }
    }
    std::string head = "caesium.exe " + flag + args;
    const size_t width = 38;
    if (head.size() < width) head.append(width - head.size(), ' ');
    else head += "  ";
    return head + "rem " + note;
}

bool fix_readme_flags(const fs::path& root, bool dry_run, ActionResult& result) {
    const auto main_cpp = read_file(root / "src" / "ui" / "main.cpp");
    if (!main_cpp) {
        result = {false, false, "src/ui/main.cpp missing"};
        return false;
    }
    const std::vector<std::string> flags = agent_cli_flags_in_source(*main_cpp);
    if (flags.empty()) {
        result = {false, false, "no --agent-* flags found in src/ui/main.cpp"};
        return false;
    }
    const auto readme = read_file(root / "README.md");
    if (!readme) {
        result = {false, false, "README.md missing"};
        return false;
    }
    const std::vector<std::string> listed = readme_command_flags(*readme);
    std::vector<std::string> missing;
    for (const std::string& flag : flags) {
        if (std::find(listed.begin(), listed.end(), flag) == listed.end()) missing.push_back(flag);
    }
    if (missing.empty()) {
        result = {true, false, "all " + std::to_string(flags.size()) +
                                   " agent CLI flags are documented in README"};
        return true;
    }
    std::vector<std::string> lines = split_lines(*readme);
    const bool trailing = !readme->empty() && readme->back() == '\n';
    const std::string eol = line_ending_of(lines);
    for (std::string& line : lines) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
    }
    size_t insert_at = 0;
    bool found_block = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (starts_with(trim(lines[i]), "caesium.exe --agent-")) {
            insert_at = i + 1;
            found_block = true;
        }
    }
    if (!found_block) {
        result = {false, false, "README has no caesium.exe --agent-* command lines"};
        return false;
    }
    for (const std::string& flag : missing) {
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert_at),
                     readme_flag_line(flag) + eol);
        ++insert_at;
    }
    if (dry_run) {
        result = {true, true, "dry run: would add " + join_list(missing, ", ") +
                                  " to the README command list"};
        return true;
    }
    std::string error;
    if (!write_file_atomic(root / "README.md", join_lines(lines, trailing), error)) {
        result = {false, false, error};
        return false;
    }
    result = {true, true, "added " + join_list(missing, ", ") + " to the README command list"};
    return true;
}

std::string check_for_kind(const std::string& kind) {
    if (kind == "bump_version_consistency") return "version_consistency";
    if (kind == "init_memory") return "memory";
    if (kind == "fix_readme_render_count") return "render_count";
    if (kind == "fix_docs_index") return "docs_index";
    if (kind == "fix_docs_links") return "docs_links";
    if (kind == "fix_docs_anchors") return "docs_anchors";
    if (kind == "fix_docs_paths") return "doc_paths";
    if (kind == "fix_readme_flags") return "readme_flags";
    return {};
}

bool check_passes(const std::vector<Check>& checks, const std::string& name) {
    for (const Check& check : checks) {
        if (check.name == name) return check.ok;
    }
    return false;
}

bool clear_stale_blocks(const fs::path& root, const ActionOptions& resolved, bool dry_run,
                        ActionResult& result) {
    const MemoryFileState mem_state = read_memory_file(resolved.memory_path);
    if (!mem_state.valid) {
        result = {false, false,
                  mem_state.error.empty() ? "agent-memory.json is not valid" : mem_state.error};
        return false;
    }
    if (mem_state.memory.blocked.empty()) {
        result = {true, false, "no blocked actions"};
        return true;
    }
    DepsInfo deps;
    FileCache cache;
    const std::vector<Check> checks = run_checks(root, mem_state, cae::version(), deps, cache);
    std::vector<std::string> cleared;
    std::vector<Blocked> kept;
    for (const Blocked& entry : mem_state.memory.blocked) {
        const std::string check_name = check_for_kind(entry.kind);
        if (!check_name.empty() && check_passes(checks, check_name)) {
            cleared.push_back(entry.kind + " (" + entry.context + ")");
        } else {
            kept.push_back(entry);
        }
    }
    if (cleared.empty()) {
        result = {true, false, "no stale blocked actions"};
        return true;
    }
    if (dry_run) {
        result = {true, true, "dry run: would clear " + std::to_string(cleared.size()) +
                                  " stale blocked action(s): " + join_list(cleared, ", ")};
        return true;
    }
    Memory memory = mem_state.memory;
    memory.blocked = kept;
    std::string error;
    if (!save_memory(resolved.memory_path, memory, error)) {
        result = {false, false, error};
        return false;
    }
    result = {true, true, "cleared " + std::to_string(cleared.size()) +
                              " stale blocked action(s): " + join_list(cleared, ", ")};
    return true;
}

bool ensure_memory_file(const ActionOptions& options, bool dry_run, ActionResult& result) {
    if (options.memory_path.empty()) {
        result = {false, false, "no memory path"};
        return false;
    }
    const fs::path memory_path = to_path(options.memory_path);
    const MemoryFileState state = read_memory_file(options.memory_path);
    if (state.valid) {
        result = {true, false, "agent-memory.json is valid"};
        return true;
    }
    const bool corrupt = state.existed;
    std::string archive_name;
    std::string raw;
    if (corrupt) {
        const auto text = read_file(memory_path);
        if (text) raw = *text;
        archive_name = "agent-memory.archive-" + compact_timestamp() + ".json";
    }
    if (dry_run) {
        result = {true, true, corrupt ? "dry run: would archive the corrupt memory to " + archive_name +
                                            " and write fresh agent-memory.json"
                                      : "dry run: would write fresh agent-memory.json"};
        return true;
    }
    std::string error;
    if (corrupt) {
        const fs::path archive_path = memory_path.parent_path() / to_path(archive_name);
        if (!write_file_atomic(archive_path, raw, error)) {
            result = {false, false, error};
            return false;
        }
    }
    Memory fresh;
    if (!save_memory(options.memory_path, fresh, error)) {
        result = {false, false, error};
        return false;
    }
    result = {true, true, corrupt ? "archived corrupt memory to " + archive_name + " and wrote fresh agent-memory.json"
                                  : "created agent-memory.json"};
    return true;
}

} // namespace

// ---- public helpers -------------------------------------------------------

std::string iso_utc_from_epoch(long long epoch) {
    const std::time_t seconds = static_cast<std::time_t>(epoch);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &seconds);
#else
    gmtime_r(&seconds, &tm);
#endif
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string iso_utc_now() {
    return iso_utc_from_epoch(now_epoch_seconds());
}

long long epoch_from_iso(const std::string& ts) {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (std::sscanf(ts.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute,
                    &second) != 6) {
        return 0;
    }
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute < 0 ||
        minute > 59 || second < 0 || second > 60) {
        return 0;
    }
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = month - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = minute;
    tm.tm_sec = second;
#ifdef _WIN32
    const std::time_t value = _mkgmtime(&tm);
#else
    const std::time_t value = timegm(&tm);
#endif
    return value > 0 ? static_cast<long long>(value) : 0;
}

std::string kind_title(const std::string& kind) {
    if (kind == "bump_version_consistency") return "sync version strings";
    if (kind == "init_memory") return "write fresh agent memory";
    if (kind == "fix_readme_render_count") return "update the render count in README and BUILD";
    if (kind == "fix_docs_index") return "update the README round docs index";
    if (kind == "fix_docs_links") return "fix broken docs links";
    if (kind == "fix_docs_anchors") return "fix broken doc anchors";
    if (kind == "fix_docs_paths") return "fix broken doc paths";
    if (kind == "fix_readme_flags") return "document missing agent CLI flags in README";
    if (kind == "clear_stale_blocks") return "clear stale blocked actions";
    if (kind == "verify_repo") return "verify repo checks";
    return kind.empty() ? "nothing to do" : kind;
}

std::string find_repo_root(const std::string& start_dir, const std::string& extra_dir) {
    auto looks_like_repo = [](const fs::path& dir) {
        const auto cmake = read_file(dir / "CMakeLists.txt");
        return cmake && cmake->find("project(caesium") != std::string::npos;
    };
    if (const char* env = std::getenv("CAESIUM_REPO_ROOT"); env && *env) {
        const fs::path candidate = to_path(env);
        if (looks_like_repo(candidate)) return path_text(candidate);
    }
    std::vector<std::string> starts;
    if (!start_dir.empty()) starts.push_back(start_dir);
    if (!extra_dir.empty()) starts.push_back(extra_dir);
    std::error_code ec;
    const fs::path cwd = fs::current_path(ec);
    if (!ec) starts.push_back(path_text(cwd));
    for (const std::string& start : starts) {
        std::error_code local;
        fs::path dir = to_path(start);
        if (dir.is_relative()) dir = cwd / dir;
        if (fs::is_regular_file(dir, local)) dir = dir.parent_path();
        for (int depth = 0; depth < 12; ++depth) {
            if (looks_like_repo(dir)) return path_text(dir);
            const fs::path parent = dir.parent_path();
            if (parent.empty() || parent == dir) break;
            dir = parent;
        }
    }
    return {};
}

std::string default_memory_path(const std::string& repo_root) {
    if (repo_root.empty()) return {};
    return path_text(to_path(repo_root) / "agent-memory.json");
}

double kind_rate(const Memory& memory, const std::string& kind) {
    const auto it = memory.stats.find(kind);
    if (it == memory.stats.end()) return 0.5;
    const Stat& stat = it->second;
    return (static_cast<double>(stat.wins) + 1.0) /
           (static_cast<double>(stat.wins + stat.losses) + 2.0);
}

double context_rate(const Memory& memory, const std::string& kind, const std::string& context) {
    const auto kind_it = memory.contexts.find(kind);
    if (kind_it == memory.contexts.end()) return kind_rate(memory, kind);
    const auto it = kind_it->second.find(context);
    if (it == kind_it->second.end() || it->second.tries <= 0) return kind_rate(memory, kind);
    const Stat& stat = it->second;
    return (static_cast<double>(stat.wins) + 1.0) /
           (static_cast<double>(stat.wins + stat.losses) + 2.0);
}

namespace {

double recency_age_factor(const std::string& ts, long long now_epoch) {
    const long long at = epoch_from_iso(ts);
    if (at <= 0 || now_epoch <= at) return 1.0;
    const double age = static_cast<double>(now_epoch - at);
    return std::pow(0.5, age / static_cast<double>(kRecencyHalfLifeSeconds));
}

} // namespace

double recent_rate(const Memory& memory, const std::string& kind, long long now_epoch) {
    if (now_epoch <= 0) now_epoch = now_epoch_seconds();
    double wins = 0.0;
    double losses = 0.0;
    int seen = 0;
    double weight = 1.0;
    for (auto it = memory.history.rbegin(); it != memory.history.rend() && seen < 12; ++it) {
        if (it->kind != kind) continue;
        const double row_weight = weight * recency_age_factor(it->ts, now_epoch);
        if (it->ok) wins += row_weight;
        else losses += row_weight;
        weight *= 0.75;
        ++seen;
    }
    if (seen == 0) return kind_rate(memory, kind);
    return (wins + 1.0) / (wins + losses + 2.0);
}

double context_recent_rate(const Memory& memory, const std::string& kind,
                           const std::string& context, long long now_epoch) {
    if (now_epoch <= 0) now_epoch = now_epoch_seconds();
    double wins = 0.0;
    double losses = 0.0;
    int seen = 0;
    double weight = 1.0;
    for (auto it = memory.history.rbegin(); it != memory.history.rend() && seen < 12; ++it) {
        if (it->kind != kind || it->context != context) continue;
        const double row_weight = weight * recency_age_factor(it->ts, now_epoch);
        if (it->ok) wins += row_weight;
        else losses += row_weight;
        weight *= 0.75;
        ++seen;
    }
    if (seen == 0) return context_rate(memory, kind, context);
    return (wins + 1.0) / (wins + losses + 2.0);
}

double streak_factor(const Memory& memory, const std::string& kind, const std::string& context) {
    int streak = 0;
    bool found = false;
    const auto kind_it = memory.contexts.find(kind);
    if (kind_it != memory.contexts.end()) {
        const auto it = kind_it->second.find(context);
        if (it != kind_it->second.end()) {
            streak = it->second.streak;
            found = true;
        }
    }
    if (!found) {
        const auto it = memory.stats.find(kind);
        if (it != memory.stats.end()) streak = it->second.streak;
    }
    if (streak <= 0) return 1.0;
    if (streak > 2) streak = 2;
    return 1.0 - kStreakPenalty * static_cast<double>(streak);
}

double learned_rate(const Memory& memory, const std::string& kind, const std::string& context,
                    long long now_epoch) {
    const double blend = 0.35 * kind_rate(memory, kind) +
                         0.20 * recent_rate(memory, kind, now_epoch) +
                         0.30 * context_rate(memory, kind, context) +
                         0.15 * context_recent_rate(memory, kind, context, now_epoch);
    return blend * streak_factor(memory, kind, context);
}

double stat_confidence(const Stat& stat) {
    if (stat.tries <= 0) return 0.0;
    return static_cast<double>(stat.tries) / (static_cast<double>(stat.tries) + 2.0);
}

double explore_factor(int failures) {
    int extra = failures - 2;
    if (extra < 0) extra = 0;
    if (extra > 2) extra = 2;
    double factor = kExploreFactor;
    for (int i = 0; i < extra; ++i) factor *= 0.8;
    return factor;
}

long long cooldown_for_failures(int failures, long long base_cooldown) {
    if (base_cooldown <= 0) base_cooldown = kDefaultCooldownSeconds;
    int extra = failures - 2;
    if (extra < 0) extra = 0;
    if (extra > kMaxBackoffSteps) extra = kMaxBackoffSteps;
    return base_cooldown * (1LL << extra);
}

int blocked_failures(const Memory& memory, const std::string& kind, const std::string& context) {
    for (const Blocked& entry : memory.blocked) {
        if (entry.kind == kind && entry.context == context) return entry.failures;
    }
    return 0;
}

bool is_blocked(const Memory& memory, const std::string& kind, const std::string& context) {
    for (const Blocked& entry : memory.blocked) {
        if (entry.kind == kind && entry.context == context && entry.failures >= 2) return true;
    }
    return false;
}

namespace {

long long block_retry_epoch(const Blocked& entry, long long cooldown_seconds) {
    if (!entry.retry_after.empty()) {
        const long long parsed = epoch_from_iso(entry.retry_after);
        if (parsed > 0) return parsed;
    }
    const long long since = epoch_from_iso(entry.since);
    if (since > 0) return since + cooldown_for_failures(entry.failures, cooldown_seconds);
    return 0;
}

} // namespace

bool block_active(const Memory& memory, const std::string& kind, const std::string& context,
                  long long now_epoch, long long cooldown_seconds) {
    if (now_epoch <= 0) now_epoch = now_epoch_seconds();
    for (const Blocked& entry : memory.blocked) {
        if (entry.kind != kind || entry.context != context || entry.failures < 2) continue;
        const long long retry = block_retry_epoch(entry, cooldown_seconds);
        if (retry <= 0) return true;
        return now_epoch < retry;
    }
    return false;
}

bool block_expired(const Memory& memory, const std::string& kind, const std::string& context,
                   long long now_epoch, long long cooldown_seconds) {
    if (now_epoch <= 0) now_epoch = now_epoch_seconds();
    for (const Blocked& entry : memory.blocked) {
        if (entry.kind != kind || entry.context != context || entry.failures < 2) continue;
        const long long retry = block_retry_epoch(entry, cooldown_seconds);
        return retry > 0 && now_epoch >= retry;
    }
    return false;
}

Memory load_memory(const std::string& path) {
    return read_memory_file(path).memory;
}

bool save_memory(const std::string& path, const Memory& memory, std::string& error) {
    error.clear();
    if (path.empty()) {
        error = "no memory path";
        return false;
    }
    json::Value root = json::Value::object();
    root.set("version", json::Value(1));
    root.set("cycles", json::Value(memory.cycles));
    if (!memory.last_observation.ts.empty()) {
        root.set("last_observation", last_observation_json(memory.last_observation));
    }
    auto stat_value = [](const Stat& stat) {
        json::Value item = json::Value::object();
        item.set("wins", json::Value(stat.wins));
        item.set("losses", json::Value(stat.losses));
        item.set("tries", json::Value(stat.tries));
        item.set("streak", json::Value(stat.streak));
        item.set("last", json::Value(stat.last));
        return item;
    };
    json::Value stats = json::Value::object();
    for (const auto& [kind, stat] : memory.stats) {
        stats.set(kind, stat_value(stat));
    }
    root.set("stats", stats);
    json::Value contexts = json::Value::object();
    for (const auto& [kind, by_context] : memory.contexts) {
        json::Value kind_item = json::Value::object();
        for (const auto& [context, stat] : by_context) {
            kind_item.set(context, stat_value(stat));
        }
        contexts.set(kind, kind_item);
    }
    root.set("contexts", contexts);
    json::Value blocked = json::Value::array();
    for (const Blocked& entry : memory.blocked) {
        json::Value item = json::Value::object();
        item.set("kind", json::Value(entry.kind));
        item.set("context", json::Value(entry.context));
        item.set("failures", json::Value(entry.failures));
        item.set("since", json::Value(entry.since));
        item.set("retry_after", json::Value(entry.retry_after));
        blocked.push_back(item);
    }
    root.set("blocked", blocked);
    json::Value history = json::Value::array();
    for (const HistoryEntry& entry : memory.history) {
        json::Value item = json::Value::object();
        item.set("ts", json::Value(entry.ts));
        item.set("kind", json::Value(entry.kind));
        item.set("context", json::Value(entry.context));
        item.set("score", json::Value(entry.score));
        item.set("ok", json::Value(entry.ok));
        item.set("detail", json::Value(entry.detail));
        history.push_back(item);
    }
    root.set("history", history);
    return write_file_atomic(to_path(path), json::dump(root, true) + "\n", error);
}

MemorySummary summarize_memory(const Memory& memory) {
    MemorySummary summary;
    summary.cycles = memory.cycles;
    summary.last_observation = memory.last_observation;
    summary.per_kind = memory.stats;
    summary.contexts = memory.contexts;
    summary.blocked = memory.blocked;
    for (const auto& [kind, stat] : memory.stats) {
        (void)stat;
        summary.recent[kind] = recent_rate(memory, kind);
        summary.learned[kind] = learned_rate(memory, kind, "");
    }
    for (const auto& [kind, stat] : memory.stats) {
        (void)kind;
        summary.wins += stat.wins;
        summary.tries += stat.tries;
    }
    summary.hit_rate = summary.tries > 0 ? static_cast<double>(summary.wins) / summary.tries : 0.0;
    const std::string decision =
        memory.history.empty() ? "nothing to do" : kind_title(memory.history.back().kind);
    summary.report_line = format_report_line(decision, summary);
    return summary;
}

std::string format_report_line(const std::string& decision, const MemorySummary& memory) {
    const long percent = std::lround(memory.hit_rate * 100.0);
    return "agent: " + (decision.empty() ? std::string("nothing to do") : decision) +
           " \xC2\xB7 hit rate " + std::to_string(percent) + "% (" + std::to_string(memory.wins) +
           "/" + std::to_string(memory.tries) + ") \xC2\xB7 " + std::to_string(memory.blocked.size()) +
           " blocked";
}

// ---- observe / decide / act / learn / run_cycle / status ------------------

Observation observe(const ActionOptions& options) {
    const auto started = std::chrono::steady_clock::now();
    const ActionOptions resolved = resolve_options(options);
    Observation obs;
    obs.timestamp = iso_utc_now();
    obs.version = cae::version();
    obs.ci = "unknown";
    obs.git = "unknown";
    obs.tests.command = "repo checks";
    if (resolved.repo_root.empty()) {
        Check missing;
        missing.name = "repo_checkout";
        missing.ok = false;
        missing.detail = "no caesium checkout found";
        obs.checks.push_back(missing);
        obs.tests.total = 1;
        obs.tests.failed = 1;
        obs.errors.push_back("repo_checkout: no caesium checkout found");
        return obs;
    }
    const fs::path root = to_path(resolved.repo_root);
    obs.git = read_git_head(root);
    FileCache cache;
    const auto& cmake = cache.read(root / "CMakeLists.txt");
    const std::string cmake_version = cmake ? extract_cmake_version(*cmake) : std::string();
    if (!cmake_version.empty()) obs.version = cmake_version;
    const std::string built = cae::version();
    const MemoryFileState mem_state = read_memory_file(resolved.memory_path);
    obs.checks = run_checks(root, mem_state, built, obs.deps, cache, &obs.slowest_check,
                            &obs.slowest_check_ms, &obs.check_times);
    if (obs.slowest_check_ms < 0) obs.slowest_check_ms = 0;
    const bool ci_ok = [&] {
        for (const Check& check : obs.checks) {
            if (check.name == "ci_workflows") return check.ok;
        }
        return false;
    }();
    obs.ci = ci_ok ? "workflows present \xC2\xB7 last run unknown" : "unknown";
    for (const Check& check : obs.checks) {
        if (check.ok) ++obs.tests.passed;
        else ++obs.tests.failed;
        ++obs.tests.total;
        if (!check.ok && obs.errors.size() < 10) {
            obs.errors.push_back(check.name + ": " + check.detail);
        }
    }
    const Memory memory = mem_state.valid ? mem_state.memory : Memory{};
    for (auto it = memory.history.rbegin(); it != memory.history.rend() && obs.errors.size() < 10;
         ++it) {
        if (!it->ok) {
            obs.errors.push_back(it->kind + " (" + it->context + "): " + it->detail);
        }
    }
    obs.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - started)
                          .count();
    return obs;
}

namespace {

std::vector<Candidate> decide_with_memory(const Observation& observation, const Memory& memory,
                                          const ActionOptions& resolved) {
    const long long now = now_epoch_seconds();
    auto failed = [&](const std::string& name) -> const Check* {
        for (const Check& check : observation.checks) {
            if (check.name == name && !check.ok) return &check;
        }
        return nullptr;
    };
    std::vector<Candidate> out;
    auto add = [&](const std::string& kind, const std::string& context, const std::string& title,
                   const std::string& reason, double base, const std::string& expected) {
        if (block_active(memory, kind, context, now, resolved.cooldown_seconds)) return;
        const bool explore = block_expired(memory, kind, context, now, resolved.cooldown_seconds);
        Candidate candidate;
        candidate.id = kind + ":" + context;
        candidate.kind = kind;
        candidate.context = context;
        candidate.title = title;
        candidate.reason = reason;
        candidate.base = base;
        const double rate = learned_rate(memory, kind, context, now);
        const double factor = explore ? explore_factor(blocked_failures(memory, kind, context)) : 1.0;
        candidate.score = base * factor * (0.25 + 0.75 * rate);
        candidate.expected = expected;
        candidate.explore = explore;
        if (explore) candidate.reason += "; cooldown passed, retry once to learn";
        out.push_back(std::move(candidate));
    };
    if (const Check* check = failed("version_consistency")) {
        add("bump_version_consistency", "version",
            "sync version strings to " + observation.version, check->detail, 0.95,
            "README, release notes, changelog, limitations and features name " + observation.version);
    }
    if (const Check* check = failed("memory")) {
        add("init_memory", "agent-memory.json", "write fresh agent memory", check->detail, 0.92,
            "agent-memory.json is valid and ready to learn");
    }
    if (const Check* check = failed("render_count")) {
        add("fix_readme_render_count", "docs/renders",
            "update the render count in README and BUILD", check->detail, 0.85,
            "README and docs/BUILD.md name the real render count");
    }
    if (const Check* check = failed("docs_index")) {
        add("fix_docs_index", "README docs", "update the README round docs index", check->detail,
            0.80, "every docs/research/round-*.md is linked from README in order with a description");
    }
    if (const Check* check = failed("docs_links")) {
        std::map<std::string, std::vector<std::string>> by_file;
        const std::string prefix = "broken: ";
        if (starts_with(check->detail, prefix)) {
            for (const std::string& item : split_by(check->detail.substr(prefix.size()), "; ")) {
                const size_t pos = item.find(" -> ");
                if (pos == std::string::npos) continue;
                by_file[item.substr(0, pos)].push_back(item.substr(pos + 4));
            }
        }
        if (by_file.empty()) {
            add("fix_docs_links", "docs links", "fix broken docs links", check->detail, 0.78,
                "every relative doc link resolves");
        } else {
            for (const auto& [file, targets] : by_file) {
                add("fix_docs_links", file, "fix broken docs links in " + file,
                    "broken link: " + join_list(targets, ", "), 0.78,
                    "every relative link in " + file + " resolves");
            }
        }
    }
    if (const Check* check = failed("readme_flags")) {
        add("fix_readme_flags", "README CLI", "document missing agent CLI flags in README",
            check->detail, 0.72,
            "every --agent-* flag in src/ui/main.cpp is listed in the README command block");
    }
    if (const Check* check = failed("docs_anchors")) {
        std::map<std::string, std::vector<std::string>> by_file;
        const std::string prefix = "broken: ";
        if (starts_with(check->detail, prefix)) {
            for (const std::string& item : split_by(check->detail.substr(prefix.size()), "; ")) {
                const size_t pos = item.find(" -> ");
                if (pos == std::string::npos) continue;
                by_file[item.substr(0, pos)].push_back(item.substr(pos + 4));
            }
        }
        if (by_file.empty()) {
            add("fix_docs_anchors", "docs anchors", "fix broken doc anchors", check->detail, 0.76,
                "every markdown anchor in the docs resolves to a heading");
        } else {
            for (const auto& [file, anchors] : by_file) {
                add("fix_docs_anchors", file, "fix broken doc anchors in " + file,
                    "broken anchor: " + join_list(anchors, ", "), 0.76,
                    "every markdown anchor in " + file + " resolves to a heading");
            }
        }
    }
    if (const Check* check = failed("doc_paths")) {
        std::map<std::string, std::vector<std::string>> by_file;
        const std::string prefix = "broken: ";
        if (starts_with(check->detail, prefix)) {
            for (const std::string& item : split_by(check->detail.substr(prefix.size()), "; ")) {
                const size_t pos = item.find(" -> ");
                if (pos == std::string::npos) continue;
                by_file[item.substr(0, pos)].push_back(item.substr(pos + 4));
            }
        }
        if (by_file.empty()) {
            add("fix_docs_paths", "docs paths", "fix broken doc paths", check->detail, 0.74,
                "every backticked repo path in the docs exists");
        } else {
            for (const auto& [file, paths] : by_file) {
                add("fix_docs_paths", file, "fix broken doc paths in " + file,
                    "broken path: " + join_list(paths, ", "), 0.74,
                    "every backticked repo path in " + file + " exists");
            }
        }
    }
    std::vector<std::string> stale_blocks;
    for (const Blocked& entry : memory.blocked) {
        const std::string check_name = check_for_kind(entry.kind);
        if (check_name.empty()) continue;
        if (check_passes(observation.checks, check_name)) {
            stale_blocks.push_back(entry.kind + " (" + entry.context + ")");
        }
    }
    if (!stale_blocks.empty()) {
        add("clear_stale_blocks", "blocked", "clear stale blocked actions",
            "check passes for " + join_list(stale_blocks, ", "), 0.45,
            "blocked list keeps only actions whose check still fails");
    }
    bool all_ok = !observation.checks.empty();
    for (const Check& check : observation.checks) all_ok = all_ok && check.ok;
    if (all_ok) {
        add("verify_repo", "repo", "verify repo checks",
            "all " + std::to_string(observation.checks.size()) +
                " checks pass; confirm and record the cycle",
            0.25, "all checks still pass and the cycle is saved in agent-memory.json");
    }
    std::stable_sort(out.begin(), out.end(), [](const Candidate& a, const Candidate& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.base != b.base) return a.base > b.base;
        if (a.kind != b.kind) return a.kind < b.kind;
        return a.context < b.context;
    });
    if (out.size() >= 2 && memory.cycles > 0 &&
        memory.cycles % kExploreEveryCycles == kExploreEveryCycles - 1) {
        const Candidate& top = out[0];
        Candidate& second = out[1];
        const Stat* top_stat = nullptr;
        const auto kind_it = memory.contexts.find(top.kind);
        if (kind_it != memory.contexts.end()) {
            const auto it = kind_it->second.find(top.context);
            if (it != kind_it->second.end()) top_stat = &it->second;
        }
        if (!top_stat) {
            const auto it = memory.stats.find(top.kind);
            if (it != memory.stats.end()) top_stat = &it->second;
        }
        const bool confident =
            top_stat && stat_confidence(*top_stat) >= kExploreConfidence;
        if (!top.explore && !second.explore && confident &&
            second.score >= kExploreMargin * top.score) {
            second.explore = true;
            second.reason += "; exploring a close second action to learn";
            std::swap(out[0], out[1]);
        }
    }
    return out;
}

} // namespace

std::vector<Candidate> decide(const Observation& observation, const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    const Memory memory = load_memory(resolved.memory_path);
    return decide_with_memory(observation, memory, resolved);
}

ActionResult act(const Candidate& candidate, const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    if (resolved.repo_root.empty()) {
        return {false, false, "no caesium checkout found"};
    }
    const fs::path root = to_path(resolved.repo_root);
    ActionResult result;
    if (candidate.kind == "bump_version_consistency") {
        sync_version_files(root, cae::version(), resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_readme_render_count") {
        sync_render_count(root, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_docs_index") {
        sync_docs_index(root, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_docs_links") {
        fix_docs_links(root, candidate.context, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_docs_anchors") {
        fix_docs_anchors(root, candidate.context, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_docs_paths") {
        fix_docs_paths(root, candidate.context, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "fix_readme_flags") {
        fix_readme_flags(root, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "clear_stale_blocks") {
        clear_stale_blocks(root, resolved, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "init_memory") {
        ensure_memory_file(resolved, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "verify_repo") {
        DepsInfo deps;
        FileCache cache;
        const MemoryFileState mem_state = read_memory_file(resolved.memory_path);
        const std::vector<Check> checks =
            run_checks(root, mem_state, cae::version(), deps, cache);
        std::vector<std::string> failed_names;
        for (const Check& check : checks) {
            if (!check.ok) failed_names.push_back(check.name);
        }
        if (failed_names.empty()) {
            result = {true, false, std::to_string(checks.size()) + " checks passed"};
        } else {
            result = {false, false, "failed: " + join_list(failed_names, ", ")};
        }
        return result;
    }
    result = {false, false, "unknown action kind: " + candidate.kind};
    return result;
}

MemorySummary learn(const Candidate& candidate, const ActionResult& result,
                    const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    if (resolved.memory_path.empty()) {
        return summarize_memory(Memory{});
    }
    const MemoryFileState state = read_memory_file(resolved.memory_path);
    Memory memory = state.memory;
    if (state.existed && !state.valid) {
        // Keep a corrupt file instead of overwriting it silently.
        const auto raw = read_file(to_path(resolved.memory_path));
        if (raw) {
            std::string error;
            const fs::path archive =
                to_path(resolved.memory_path).parent_path() /
                to_path("agent-memory.archive-" + compact_timestamp() + ".json");
            write_file_atomic(archive, *raw, error);
        }
    }
    const std::string ts = iso_utc_now();
    const bool had_context = memory.contexts.count(candidate.kind) > 0 &&
                             memory.contexts[candidate.kind].count(candidate.context) > 0;
    Stat& context_stat = memory.contexts[candidate.kind][candidate.context];
    if (!had_context) {
        // Older memory files have no context stats: rebuild them from history.
        for (const HistoryEntry& old : memory.history) {
            if (old.kind != candidate.kind || old.context != candidate.context) continue;
            context_stat.tries += 1;
            context_stat.last = old.ts;
            if (old.ok) {
                context_stat.wins += 1;
                context_stat.streak = 0;
            } else {
                context_stat.losses += 1;
                context_stat.streak += 1;
            }
        }
    }
    HistoryEntry entry;
    entry.ts = ts;
    entry.kind = candidate.kind;
    entry.context = candidate.context;
    entry.score = candidate.score;
    entry.ok = result.ok;
    entry.detail = result.detail;
    memory.history.push_back(entry);
    if (memory.history.size() > kMaxHistory) {
        memory.history.erase(memory.history.begin(),
                             memory.history.begin() +
                                 static_cast<std::ptrdiff_t>(memory.history.size() - kMaxHistory));
    }
    Stat& stat = memory.stats[candidate.kind];
    stat.tries += 1;
    stat.last = ts;
    context_stat.tries += 1;
    context_stat.last = ts;
    if (result.ok) {
        stat.wins += 1;
        stat.streak = 0;
        context_stat.wins += 1;
        context_stat.streak = 0;
        memory.blocked.erase(
            std::remove_if(memory.blocked.begin(), memory.blocked.end(),
                           [&](const Blocked& item) {
                               return item.kind == candidate.kind && item.context == candidate.context;
                           }),
            memory.blocked.end());
    } else {
        stat.losses += 1;
        stat.streak += 1;
        context_stat.losses += 1;
        context_stat.streak += 1;
        if (context_stat.streak >= 2) {
            const long long retry_epoch =
                now_epoch_seconds() +
                cooldown_for_failures(context_stat.streak, resolved.cooldown_seconds);
            const std::string retry_after = iso_utc_from_epoch(retry_epoch);
            bool found = false;
            for (Blocked& item : memory.blocked) {
                if (item.kind == candidate.kind && item.context == candidate.context) {
                    item.failures = context_stat.streak;
                    item.since = ts;
                    item.retry_after = retry_after;
                    found = true;
                    break;
                }
            }
            if (!found) {
                Blocked item;
                item.kind = candidate.kind;
                item.context = candidate.context;
                item.failures = context_stat.streak;
                item.since = ts;
                item.retry_after = retry_after;
                memory.blocked.push_back(item);
            }
        }
    }
    std::string error;
    save_memory(resolved.memory_path, memory, error);
    return summarize_memory(memory);
}

namespace {

MemorySummary record_cycle(const Observation& observation, const std::string& top,
                           const ActionOptions& resolved) {
    const MemoryFileState state = read_memory_file(resolved.memory_path);
    if (!state.valid) return summarize_memory(state.memory);
    Memory memory = state.memory;
    memory.cycles += 1;
    LastObservation last;
    last.ts = observation.timestamp;
    last.version = observation.version;
    last.checks = observation.tests.total;
    last.passed = observation.tests.passed;
    last.failed = observation.tests.failed;
    last.duration_ms = observation.duration_ms;
    last.top = top;
    last.slowest_check = observation.slowest_check;
    last.slowest_check_ms = observation.slowest_check_ms;
    memory.last_observation = last;
    std::string error;
    if (!save_memory(resolved.memory_path, memory, error)) return summarize_memory(state.memory);
    return summarize_memory(memory);
}

} // namespace

CycleReport run_cycle(const ActionOptions& options) {
    ActionOptions resolved = resolve_options(options);
    CycleReport report;
    report.dry_run = resolved.dry_run;
    report.observation = observe(resolved);
    const Memory memory = load_memory(resolved.memory_path);
    report.candidates = decide_with_memory(report.observation, memory, resolved);
    const long long now = now_epoch_seconds();
    for (const Candidate& candidate : report.candidates) {
        if (block_active(memory, candidate.kind, candidate.context, now, resolved.cooldown_seconds)) {
            continue;
        }
        report.chosen = candidate;
        break;
    }
    if (report.chosen) {
        report.result = act(*report.chosen, resolved);
        if (resolved.dry_run) {
            report.memory = summarize_memory(memory);
            report.memory.report_line =
                format_report_line(report.chosen->title, report.memory);
        } else {
            learn(*report.chosen, report.result, resolved);
            report.memory = record_cycle(report.observation,
                                         report.chosen->kind + ":" + report.chosen->context,
                                         resolved);
            report.memory.report_line = format_report_line(report.chosen->title, report.memory);
        }
        report.report_line = report.memory.report_line;
    } else {
        report.result = {false, false, "nothing to do"};
        if (resolved.dry_run) {
            report.memory = summarize_memory(memory);
        } else {
            report.memory = record_cycle(report.observation, "nothing to do", resolved);
        }
        report.memory.report_line = format_report_line("nothing to do", report.memory);
        report.report_line = report.memory.report_line;
    }
    return report;
}

StatusSummary status(const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    const Memory memory = load_memory(resolved.memory_path);
    StatusSummary summary;
    summary.cycles = memory.cycles;
    summary.last_observation = memory.last_observation;
    summary.per_kind = memory.stats;
    summary.contexts = memory.contexts;
    summary.blocked = memory.blocked;
    for (const auto& [kind, stat] : memory.stats) {
        (void)stat;
        summary.recent[kind] = recent_rate(memory, kind);
        summary.learned[kind] = learned_rate(memory, kind, "");
    }
    for (const auto& [kind, stat] : memory.stats) {
        (void)kind;
        summary.wins += stat.wins;
        summary.tries += stat.tries;
    }
    summary.hit_rate = summary.tries > 0 ? static_cast<double>(summary.wins) / summary.tries : 0.0;
    if (!memory.history.empty()) summary.last = memory.history.back();
    const std::string decision = summary.last ? kind_title(summary.last->kind) : "nothing to do";
    MemorySummary temp;
    temp.hit_rate = summary.hit_rate;
    temp.wins = summary.wins;
    temp.tries = summary.tries;
    temp.blocked = summary.blocked;
    summary.report_line = format_report_line(decision, temp);
    return summary;
}

bool reset_memory(const ActionOptions& options, std::string& detail) {
    const ActionOptions resolved = resolve_options(options);
    detail.clear();
    if (resolved.memory_path.empty()) {
        detail = "no memory path";
        return false;
    }
    const fs::path memory_path = to_path(resolved.memory_path);
    std::error_code ec;
    std::string archive_name;
    if (fs::exists(memory_path, ec)) {
        archive_name = "agent-memory.archive-" + compact_timestamp() + ".json";
        const fs::path archive_path = memory_path.parent_path() / to_path(archive_name);
        fs::rename(memory_path, archive_path, ec);
        if (ec) {
            detail = "could not archive memory";
            return false;
        }
    }
    Memory fresh;
    std::string error;
    if (!save_memory(resolved.memory_path, fresh, error)) {
        detail = error;
        return false;
    }
    detail = archive_name.empty() ? "wrote fresh agent-memory.json"
                                  : "archived memory to " + archive_name + " and wrote fresh agent-memory.json";
    return true;
}

// ---- JSON output ----------------------------------------------------------

std::string observation_json(const Observation& observation) {
    json::Value root = json::Value::object();
    root.set("version", json::Value(observation.version));
    json::Value tests = json::Value::object();
    tests.set("total", json::Value(observation.tests.total));
    tests.set("passed", json::Value(observation.tests.passed));
    tests.set("failed", json::Value(observation.tests.failed));
    tests.set("skipped", json::Value(observation.tests.skipped));
    tests.set("command", json::Value(observation.tests.command));
    root.set("tests", tests);
    json::Value checks = json::Value::array();
    for (const Check& check : observation.checks) {
        json::Value item = json::Value::object();
        item.set("name", json::Value(check.name));
        item.set("ok", json::Value(check.ok));
        item.set("detail", json::Value(check.detail));
        checks.push_back(item);
    }
    root.set("checks", checks);
    root.set("ci", json::Value(observation.ci));
    json::Value errors = json::Value::array();
    for (const std::string& error : observation.errors) errors.push_back(json::Value(error));
    root.set("errors", errors);
    json::Value deps = json::Value::object();
    deps.set("missing", json::Value(observation.deps.missing));
    deps.set("outdated", json::Value(observation.deps.outdated));
    deps.set("pinned", json::Value(observation.deps.pinned));
    deps.set("detail", json::Value(observation.deps.detail));
    root.set("deps", deps);
    root.set("timestamp", json::Value(observation.timestamp));
    root.set("duration_ms", json::Value(static_cast<double>(observation.duration_ms)));
    root.set("git", json::Value(observation.git));
    root.set("slowest_check", json::Value(observation.slowest_check));
    root.set("slowest_check_ms", json::Value(static_cast<double>(observation.slowest_check_ms)));
    json::Value check_times = json::Value::object();
    for (const auto& [name, ms] : observation.check_times) {
        check_times.set(name, json::Value(static_cast<double>(ms)));
    }
    root.set("check_times", check_times);
    return json::dump(root, true);
}

namespace {

json::Value candidate_json(const Candidate& candidate) {
    json::Value item = json::Value::object();
    item.set("id", json::Value(candidate.id));
    item.set("kind", json::Value(candidate.kind));
    item.set("context", json::Value(candidate.context));
    item.set("title", json::Value(candidate.title));
    item.set("reason", json::Value(candidate.reason));
    item.set("base", json::Value(candidate.base));
    item.set("score", json::Value(candidate.score));
    item.set("expected", json::Value(candidate.expected));
    item.set("explore", json::Value(candidate.explore));
    return item;
}

json::Value observation_value(const Observation& observation) {
    std::string error;
    const auto parsed = json::parse(observation_json(observation), error);
    return parsed ? *parsed : json::Value::object();
}

} // namespace

std::string cycle_json(const CycleReport& report) {
    json::Value root = json::Value::object();
    root.set("observation", observation_value(report.observation));
    json::Value candidates = json::Value::array();
    for (const Candidate& candidate : report.candidates) candidates.push_back(candidate_json(candidate));
    root.set("candidates", candidates);
    if (report.chosen) root.set("chosen", candidate_json(*report.chosen));
    else root.set("chosen", json::Value(nullptr));
    if (report.chosen) {
        json::Value result = json::Value::object();
        result.set("ok", json::Value(report.result.ok));
        result.set("changed", json::Value(report.result.changed));
        result.set("detail", json::Value(report.result.detail));
        root.set("result", result);
    } else {
        root.set("result", json::Value(nullptr));
    }
    root.set("memory", memory_summary_json(report.memory));
    root.set("report_line", json::Value(report.report_line));
    root.set("dry_run", json::Value(report.dry_run));
    return json::dump(root, true);
}

std::string status_json(const StatusSummary& summary) {
    json::Value root = json::Value::object();
    root.set("hit_rate", json::Value(summary.hit_rate));
    root.set("wins", json::Value(summary.wins));
    root.set("tries", json::Value(summary.tries));
    root.set("cycles", json::Value(summary.cycles));
    if (!summary.last_observation.ts.empty()) {
        root.set("last_observation", last_observation_json(summary.last_observation));
    } else {
        root.set("last_observation", json::Value(nullptr));
    }
    MemorySummary temp;
    temp.hit_rate = summary.hit_rate;
    temp.wins = summary.wins;
    temp.tries = summary.tries;
    temp.cycles = summary.cycles;
    temp.last_observation = summary.last_observation;
    temp.per_kind = summary.per_kind;
    temp.contexts = summary.contexts;
    temp.recent = summary.recent;
    temp.learned = summary.learned;
    temp.blocked = summary.blocked;
    temp.report_line = summary.report_line;
    const json::Value memory = memory_summary_json(temp);
    root.set("per_kind", *memory.find("per_kind"));
    root.set("contexts", *memory.find("contexts"));
    root.set("blocked", *memory.find("blocked"));
    if (summary.last) {
        json::Value last = json::Value::object();
        last.set("ts", json::Value(summary.last->ts));
        last.set("kind", json::Value(summary.last->kind));
        last.set("context", json::Value(summary.last->context));
        last.set("score", json::Value(summary.last->score));
        last.set("ok", json::Value(summary.last->ok));
        last.set("detail", json::Value(summary.last->detail));
        root.set("last", last);
    } else {
        root.set("last", json::Value(nullptr));
    }
    root.set("report_line", json::Value(summary.report_line));
    return json::dump(root, true);
}

} // namespace cae::agent
