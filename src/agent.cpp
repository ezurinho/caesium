#include "agent.hpp"

#include "common/json.hpp"
#include "common/settings_io.hpp"
#include "common/signature.hpp"
#include "common/version.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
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
    if (const auto* stats = root->find("stats"); stats && stats->is_object()) {
        for (const auto& [kind, value] : stats->fields()) {
            if (!value.is_object()) continue;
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
            if (const auto* field = value.find("last"); field && field->is_string()) {
                stat.last = field->as_string();
            }
            memory.stats[kind] = stat;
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

json::Value memory_summary_json(const MemorySummary& summary) {
    json::Value root = json::Value::object();
    root.set("hit_rate", json::Value(summary.hit_rate));
    root.set("wins", json::Value(summary.wins));
    root.set("tries", json::Value(summary.tries));
    root.set("report_line", json::Value(summary.report_line));
    json::Value per_kind = json::Value::object();
    for (const auto& [kind, stat] : summary.per_kind) {
        json::Value item = json::Value::object();
        item.set("wins", json::Value(stat.wins));
        item.set("losses", json::Value(stat.losses));
        item.set("tries", json::Value(stat.tries));
        item.set("rate", json::Value((stat.wins + 1.0) / (stat.wins + stat.losses + 2.0)));
        item.set("last", json::Value(stat.last));
        per_kind.set(kind, item);
    }
    root.set("per_kind", per_kind);
    json::Value blocked = json::Value::array();
    for (const Blocked& entry : summary.blocked) {
        json::Value item = json::Value::object();
        item.set("kind", json::Value(entry.kind));
        item.set("context", json::Value(entry.context));
        item.set("failures", json::Value(entry.failures));
        item.set("since", json::Value(entry.since));
        blocked.push_back(item);
    }
    root.set("blocked", blocked);
    return root;
}

// ---- checks ---------------------------------------------------------------

Check check_version_consistency(const fs::path& root, const std::string& built_version) {
    Check check;
    check.name = "version_consistency";
    std::vector<std::string> problems;

    const auto cmake = read_file(root / "CMakeLists.txt");
    const std::string cmake_version = cmake ? extract_cmake_version(*cmake) : std::string();
    if (cmake_version.empty()) {
        check.ok = false;
        check.detail = "CMakeLists.txt has no project version";
        return check;
    }
    if (!built_version.empty() && built_version != cmake_version) {
        problems.push_back("build is " + built_version + ", CMakeLists says " + cmake_version);
    }

    const auto readme = read_file(root / "README.md");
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

    const auto notes = read_file(root / "docs" / "RELEASE_NOTES.md");
    if (!notes) {
        problems.push_back("docs/RELEASE_NOTES.md missing");
    } else {
        const std::vector<std::string> lines = split_lines(*notes);
        const std::string first = lines.empty() ? std::string() : trim(lines.front());
        const std::string version = parse_semver_at(first, 0);
        if (version.empty()) problems.push_back("release notes have no leading version");
        else if (version != cmake_version) problems.push_back("release notes say " + version);
    }

    const auto changelog = read_file(root / "CHANGELOG.md");
    if (!changelog) {
        problems.push_back("CHANGELOG.md missing");
    } else {
        const std::string version = first_heading_version(*changelog, "## ");
        if (version.empty()) problems.push_back("changelog has no version heading");
        else if (version != cmake_version) problems.push_back("changelog says " + version);
    }

    const auto limits = read_file(root / "docs" / "limitations.md");
    if (!limits) {
        problems.push_back("docs/limitations.md missing");
    } else {
        const std::string version = extract_after_marker(*limits, "Caesium ");
        if (version.empty()) problems.push_back("limitations have no version line");
        else if (version != cmake_version) problems.push_back("limitations say " + version);
    }

    const auto features = read_file(root / "docs" / "FEATURES.md");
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

Check check_readme_truth(const fs::path& root) {
    Check check;
    check.name = "readme_truth";
    const auto readme = read_file(root / "README.md");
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

Check check_render_count(const fs::path& root) {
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
    const auto readme = read_file(root / "README.md");
    if (readme) {
        if (const auto claim = find_readme_render_claim(*readme)) {
            ++claims;
            if (*claim != actual) mismatches.push_back("README says " + std::to_string(*claim));
        }
    }
    const auto build = read_file(root / "docs" / "BUILD.md");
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

Check check_docs_index(const fs::path& root) {
    Check check;
    check.name = "docs_index";
    const std::vector<std::string> docs = round_doc_versions(root);
    if (docs.empty()) {
        check.ok = false;
        check.detail = "docs/research has no round notes";
        return check;
    }
    const auto readme = read_file(root / "README.md");
    if (!readme) {
        check.ok = false;
        check.detail = "README.md missing";
        return check;
    }
    const std::vector<std::string> linked = linked_round_versions(*readme);
    std::vector<std::string> missing;
    for (const std::string& version : docs) {
        if (std::find(linked.begin(), linked.end(), version) == linked.end()) {
            missing.push_back(version);
        }
    }
    if (missing.empty()) {
        check.ok = true;
        check.detail = std::to_string(docs.size()) + " round docs linked in README";
    } else {
        check.ok = false;
        check.detail = "missing from README: " + join_list(missing, ", ");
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

Check check_english(const fs::path& root) {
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
        const std::string ext = lower_ascii(path_text(path.extension()));
        if (!english_scan_extension(ext)) continue;
        std::error_code rel_ec;
        const std::string rel = path_text(fs::relative(path, root, rel_ec));
        if (rel_ec || rel.empty()) continue;
        if (rel == "src/agent.cpp") continue;  // holds the detector word list
        const auto text = read_file(path);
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

Check check_signatures(const fs::path& root) {
    Check check;
    check.name = "signatures";
    const auto text = read_file(root / "caesium-signatures.json");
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

Check check_memory(const std::string& memory_path) {
    Check check;
    check.name = "memory";
    const MemoryFileState state = read_memory_file(memory_path);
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
        if (stat.tries != stat.wins + stat.losses) {
            check.ok = false;
            check.detail = "stats for " + kind + " do not add up";
            return check;
        }
    }
    for (const Blocked& entry : memory.blocked) {
        if (entry.failures < 2) {
            check.ok = false;
            check.detail = "blocked entry " + entry.kind + " has fewer than 2 failures";
            return check;
        }
    }
    check.ok = true;
    check.detail = "valid memory, " + std::to_string(memory.history.size()) + " history entries, " +
                   std::to_string(memory.stats.size()) + " kinds";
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

Check check_deps(const fs::path& root, DepsInfo& deps) {
    Check check;
    check.name = "deps_pinned";
    deps = DepsInfo{};
    const auto cmake = read_file(root / "CMakeLists.txt");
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

std::vector<Check> run_checks(const fs::path& root, const std::string& memory_path,
                              const std::string& built_version, DepsInfo& deps) {
    std::vector<Check> checks;
    checks.push_back(check_version_consistency(root, built_version));
    checks.push_back(check_readme_truth(root));
    checks.push_back(check_render_count(root));
    checks.push_back(check_docs_index(root));
    checks.push_back(check_english(root));
    checks.push_back(check_signatures(root));
    checks.push_back(check_fixtures(root));
    checks.push_back(check_settings());
    checks.push_back(check_memory(memory_path));
    checks.push_back(check_ci_workflows(root));
    checks.push_back(check_deps(root, deps));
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

bool add_missing_round_links(const fs::path& root, bool dry_run, ActionResult& result) {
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
    const std::vector<std::string> linked = linked_round_versions(*readme);
    std::vector<std::string> missing;
    for (const std::string& version : docs) {
        if (std::find(linked.begin(), linked.end(), version) == linked.end()) missing.push_back(version);
    }
    if (missing.empty()) {
        result = {true, false, "all " + std::to_string(docs.size()) + " round docs are linked in README"};
        return true;
    }
    std::vector<std::string> lines = split_lines(*readme);
    const bool trailing = !readme->empty() && readme->back() == '\n';
    const std::string eol = line_ending_of(lines);
    auto line_version = [](const std::string& line) -> std::string {
        const std::string marker = "](docs/research/round-";
        const size_t pos = line.find(marker);
        if (pos == std::string::npos) return {};
        return parse_semver_at(line, pos + marker.size());
    };
    for (const std::string& version : missing) {
        const std::string link = "- [docs/research/round-" + version + ".md](docs/research/round-" +
                                 version + ".md) - " + round_doc_description(root, version);
        // Find the first existing round entry with a newer version.
        size_t insert_at = lines.size();
        for (size_t i = 0; i < lines.size(); ++i) {
            const std::string existing = line_version(lines[i]);
            if (existing.empty()) continue;
            const auto a = parse_version(existing);
            const auto b = parse_version(version);
            if (a && b && compare_versions(*a, *b) > 0) {
                insert_at = i;
                break;
            }
        }
        if (insert_at == lines.size()) {
            // Insert after the last round entry and its wrapped continuation lines.
            size_t last = lines.size();
            for (size_t i = 0; i < lines.size(); ++i) {
                if (!line_version(lines[i]).empty()) last = i;
            }
            if (last < lines.size()) {
                size_t after = last + 1;
                while (after < lines.size() && starts_with(lines[after], "  ")) ++after;
                insert_at = after;
            } else {
                // No round links yet: put the entry before the License heading.
                for (size_t i = 0; i < lines.size(); ++i) {
                    if (trim(lines[i]) == "## License") {
                        insert_at = i;
                        break;
                    }
                }
            }
        }
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(insert_at), link + eol);
    }
    const std::string next = join_lines(lines, trailing);
    if (next == *readme) {
        result = {true, false, "all round docs are linked in README"};
        return true;
    }
    if (dry_run) {
        result = {true, true, "dry run: would add " + join_list(missing, ", ") + " to the README docs index"};
        return true;
    }
    std::string error;
    if (!write_file_atomic(root / "README.md", next, error)) {
        result = {false, false, error};
        return false;
    }
    result = {true, true, "added " + join_list(missing, ", ") + " to the README docs index"};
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

std::string iso_utc_now() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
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

std::string kind_title(const std::string& kind) {
    if (kind == "bump_version_consistency") return "sync version strings";
    if (kind == "init_memory") return "write fresh agent memory";
    if (kind == "fix_readme_render_count") return "update the render count in README and BUILD";
    if (kind == "fix_docs_index") return "add missing round docs to the README index";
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

bool is_blocked(const Memory& memory, const std::string& kind, const std::string& context) {
    for (const Blocked& entry : memory.blocked) {
        if (entry.kind == kind && entry.context == context && entry.failures >= 2) return true;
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
    json::Value stats = json::Value::object();
    for (const auto& [kind, stat] : memory.stats) {
        json::Value item = json::Value::object();
        item.set("wins", json::Value(stat.wins));
        item.set("losses", json::Value(stat.losses));
        item.set("tries", json::Value(stat.tries));
        item.set("last", json::Value(stat.last));
        stats.set(kind, item);
    }
    root.set("stats", stats);
    json::Value blocked = json::Value::array();
    for (const Blocked& entry : memory.blocked) {
        json::Value item = json::Value::object();
        item.set("kind", json::Value(entry.kind));
        item.set("context", json::Value(entry.context));
        item.set("failures", json::Value(entry.failures));
        item.set("since", json::Value(entry.since));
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
    summary.per_kind = memory.stats;
    summary.blocked = memory.blocked;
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
    const ActionOptions resolved = resolve_options(options);
    Observation obs;
    obs.timestamp = iso_utc_now();
    obs.version = cae::version();
    obs.ci = "unknown";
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
    const auto cmake = read_file(root / "CMakeLists.txt");
    const std::string cmake_version = cmake ? extract_cmake_version(*cmake) : std::string();
    if (!cmake_version.empty()) obs.version = cmake_version;
    const std::string built = cae::version();
    obs.checks = run_checks(root, resolved.memory_path, built, obs.deps);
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
    const Memory memory = load_memory(resolved.memory_path);
    for (auto it = memory.history.rbegin(); it != memory.history.rend() && obs.errors.size() < 10;
         ++it) {
        if (!it->ok) {
            obs.errors.push_back(it->kind + " (" + it->context + "): " + it->detail);
        }
    }
    return obs;
}

std::vector<Candidate> decide(const Observation& observation, const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    const Memory memory = load_memory(resolved.memory_path);
    auto failed = [&](const std::string& name) -> const Check* {
        for (const Check& check : observation.checks) {
            if (check.name == name && !check.ok) return &check;
        }
        return nullptr;
    };
    std::vector<Candidate> out;
    auto add = [&](const std::string& kind, const std::string& context, const std::string& title,
                   const std::string& reason, double base, const std::string& expected) {
        if (is_blocked(memory, kind, context)) return;
        Candidate candidate;
        candidate.id = kind + ":" + context;
        candidate.kind = kind;
        candidate.context = context;
        candidate.title = title;
        candidate.reason = reason;
        candidate.base = base;
        candidate.score = base * (0.25 + 0.75 * kind_rate(memory, kind));
        candidate.expected = expected;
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
        add("fix_docs_index", "README docs", "add missing round docs to the README index",
            check->detail, 0.80, "every docs/research/round-*.md is linked from README");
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
    return out;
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
        add_missing_round_links(root, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "init_memory") {
        ensure_memory_file(resolved, resolved.dry_run, result);
        return result;
    }
    if (candidate.kind == "verify_repo") {
        DepsInfo deps;
        const std::vector<Check> checks =
            run_checks(root, resolved.memory_path, cae::version(), deps);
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
    if (result.ok) stat.wins += 1;
    else stat.losses += 1;
    stat.last = ts;
    if (result.ok) {
        memory.blocked.erase(
            std::remove_if(memory.blocked.begin(), memory.blocked.end(),
                           [&](const Blocked& item) {
                               return item.kind == candidate.kind && item.context == candidate.context;
                           }),
            memory.blocked.end());
    } else {
        int streak = 0;
        for (auto it = memory.history.rbegin(); it != memory.history.rend(); ++it) {
            if (it->kind == candidate.kind && it->context == candidate.context) {
                if (it->ok) break;
                ++streak;
            }
        }
        if (streak >= 2) {
            bool found = false;
            for (Blocked& item : memory.blocked) {
                if (item.kind == candidate.kind && item.context == candidate.context) {
                    item.failures = streak;
                    found = true;
                    break;
                }
            }
            if (!found) {
                Blocked item;
                item.kind = candidate.kind;
                item.context = candidate.context;
                item.failures = streak;
                item.since = ts;
                memory.blocked.push_back(item);
            }
        }
    }
    std::string error;
    save_memory(resolved.memory_path, memory, error);
    return summarize_memory(memory);
}

CycleReport run_cycle(const ActionOptions& options) {
    ActionOptions resolved = resolve_options(options);
    CycleReport report;
    report.dry_run = resolved.dry_run;
    report.observation = observe(resolved);
    const Memory memory = load_memory(resolved.memory_path);
    report.candidates = decide(report.observation, resolved);
    for (const Candidate& candidate : report.candidates) {
        if (is_blocked(memory, candidate.kind, candidate.context)) continue;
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
            report.memory = learn(*report.chosen, report.result, resolved);
            report.memory.report_line = format_report_line(report.chosen->title, report.memory);
        }
        report.report_line = report.memory.report_line;
    } else {
        report.result = {false, false, "nothing to do"};
        report.memory = summarize_memory(memory);
        report.memory.report_line = format_report_line("nothing to do", report.memory);
        report.report_line = report.memory.report_line;
    }
    return report;
}

StatusSummary status(const ActionOptions& options) {
    const ActionOptions resolved = resolve_options(options);
    const Memory memory = load_memory(resolved.memory_path);
    StatusSummary summary;
    summary.per_kind = memory.stats;
    summary.blocked = memory.blocked;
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
    MemorySummary temp;
    temp.hit_rate = summary.hit_rate;
    temp.wins = summary.wins;
    temp.tries = summary.tries;
    temp.per_kind = summary.per_kind;
    temp.blocked = summary.blocked;
    temp.report_line = summary.report_line;
    const json::Value memory = memory_summary_json(temp);
    root.set("per_kind", *memory.find("per_kind"));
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
