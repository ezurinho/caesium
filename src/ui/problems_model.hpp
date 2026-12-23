#pragma once

// Problems view model (0.112.0): merges the live lint findings of every open
// tab with the warnings and errors of the output log, then filters, sorts,
// counts and copies them. Pure logic, no ImGui or windows.h, so the unit tests
// drive every rule without a window.

#include "common/lint.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cae::ui::fx {

enum class ProblemSource { Editor, Output };
enum class ProblemSeverity { Error, Warn };

struct ProblemRow {
    ProblemSource source = ProblemSource::Editor;
    ProblemSeverity severity = ProblemSeverity::Warn;
    std::string file;  // tab name for editor rows, parsed file for output rows
    int line = 0;      // 1-based; 0 when the message names no line
    std::string text;  // message, without the "line N: " prefix
    std::string time;  // output rows only
    bool fixable = false;
};

struct ProblemTab {
    std::string title;
    std::string text;
};

struct ProblemLogLine {
    std::string level;
    std::string text;
    std::string time;
};

struct ProblemRef {
    std::string file;
    int line = 0;
};

inline std::string problem_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline std::string problem_trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    return s;
}

// Reads the digits at `at`. False when there is none or the value is absurd.
inline bool problem_digits_at(const std::string& text, size_t at, int& value, size_t& end) {
    size_t i = at;
    int n = 0;
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])) && n < 100000) {
        n = n * 10 + (text[i] - '0');
        ++i;
    }
    if (i == at) return false;
    value = n;
    end = i;
    return true;
}

// "script.lua:9: attempt..." -> {script.lua, 9}; "lint: line 3: wait()..." ->
// {"", 3}; "script:7: bad" -> {"", 7}; a message with no line -> {0}.
inline ProblemRef parse_problem_ref(const std::string& text) {
    const std::string lower = problem_lower(text);
    size_t at = 0;
    while ((at = lower.find("line ", at)) != std::string::npos) {
        const bool start_ok = at == 0 || !(std::isalnum(static_cast<unsigned char>(lower[at - 1])) ||
                                            lower[at - 1] == '_');
        int n = 0;
        size_t end = 0;
        if (start_ok && problem_digits_at(text, at + 5, n, end) && end < text.size() && text[end] == ':') {
            return {"", n};
        }
        at += 5;
    }
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != ':' || i + 1 >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i + 1]))) continue;
        size_t b = i;
        while (b > 0) {
            const unsigned char c = static_cast<unsigned char>(text[b - 1]);
            if (std::isalnum(c) || c == '_' || c == '.' || c == '-' || c == '/' || c == '\\') {
                --b;
            } else {
                break;
            }
        }
        if (b == 2 && std::isalpha(static_cast<unsigned char>(text[0])) && text[1] == ':') b = 0;
        const std::string word = text.substr(b, i - b);
        int n = 0;
        size_t end = 0;
        if (!problem_digits_at(text, i + 1, n, end)) continue;
        if (word.find('.') != std::string::npos && !word.empty() && word.front() != '.') return {word, n};
    }
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != ':' || i + 1 >= text.size() || !std::isdigit(static_cast<unsigned char>(text[i + 1]))) continue;
        int n = 0;
        size_t end = 0;
        if (problem_digits_at(text, i + 1, n, end)) return {"", n};
    }
    return {};
}

// Live lint over every open tab. Warnings only; the deprecated call rows are
// the ones with a quick fix.
inline std::vector<ProblemRow> editor_problems(const std::vector<ProblemTab>& tabs) {
    std::vector<ProblemRow> rows;
    for (const ProblemTab& tab : tabs) {
        const LintResult result = lint_luau(tab.text);
        for (const LintFinding& finding : result.findings) {
            ProblemRow row;
            row.source = ProblemSource::Editor;
            row.severity = ProblemSeverity::Warn;
            row.file = tab.title;
            row.line = finding.line;
            row.text = finding.text;
            row.fixable = finding.kind == LintKind::Deprecated;
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

// Errors and warnings from the output log. The "lint: " prefix and the
// "file:line:" or "line N:" part move to the row fields so the message stays
// clean in its own column.
inline std::vector<ProblemRow> output_problems(const std::vector<ProblemLogLine>& lines) {
    std::vector<ProblemRow> rows;
    for (const ProblemLogLine& line : lines) {
        if (line.level != "error" && line.level != "warn") continue;
        std::string body = line.text;
        const bool was_lint = body.rfind("lint: ", 0) == 0;
        if (was_lint) body = body.substr(6);
        const ProblemRef ref = parse_problem_ref(body);
        std::string text = body;
        if (!ref.file.empty() && ref.line > 0) {
            const std::string prefix = ref.file + ":" + std::to_string(ref.line);
            if (text.rfind(prefix, 0) == 0) {
                size_t after = prefix.size();
                if (after < text.size() && text[after] == ':') ++after;
                text = problem_trim(text.substr(after));
            }
        } else if (ref.line > 0 && text.rfind("line ", 0) == 0) {
            int n = 0;
            size_t end = 0;
            if (problem_digits_at(text, 5, n, end) && end < text.size() && text[end] == ':') {
                text = problem_trim(text.substr(end + 1));
            }
        }
        ProblemRow row;
        row.source = ProblemSource::Output;
        row.severity = line.level == "error" ? ProblemSeverity::Error : ProblemSeverity::Warn;
        row.file = ref.file;
        row.line = ref.line;
        row.text = text;
        row.time = line.time;
        rows.push_back(std::move(row));
    }
    return rows;
}

// Editor rows first, then the output rows. A lint warning the run printed is
// the same finding the live scan shows for the tab, so it is dropped while a
// live row with the same line and text exists.
inline std::vector<ProblemRow> merge_problems(std::vector<ProblemRow> editor,
                                              const std::vector<ProblemRow>& output) {
    for (const ProblemRow& row : output) {
        bool duplicate = false;
        if (row.file.empty() && row.line > 0) {
            for (const ProblemRow& live : editor) {
                if (live.line == row.line && live.text == row.text) {
                    duplicate = true;
                    break;
                }
            }
        }
        if (!duplicate) editor.push_back(row);
    }
    return editor;
}

// Errors first, then warnings; inside a group by file, line, source and time.
inline void sort_problems(std::vector<ProblemRow>& rows) {
    std::stable_sort(rows.begin(), rows.end(), [](const ProblemRow& a, const ProblemRow& b) {
        if (a.severity != b.severity) return a.severity == ProblemSeverity::Error;
        if (a.file != b.file) {
            if (a.file.empty() != b.file.empty()) return !a.file.empty();
            return a.file < b.file;
        }
        if (a.line != b.line) return a.line < b.line;
        if (a.source != b.source) return a.source == ProblemSource::Editor;
        if (a.time != b.time) return a.time < b.time;
        return a.text < b.text;
    });
}

inline std::string problem_location(const ProblemRow& row) {
    if (!row.file.empty() && row.line > 0) return row.file + ":" + std::to_string(row.line);
    if (row.line > 0) return "line " + std::to_string(row.line);
    if (!row.file.empty()) return row.file;
    return row.source == ProblemSource::Output ? "output" : "";
}

enum class ProblemFilter { All, Errors, Warnings };

inline bool problem_matches(const ProblemRow& row, ProblemFilter filter, const std::string& query) {
    if (filter == ProblemFilter::Errors && row.severity != ProblemSeverity::Error) return false;
    if (filter == ProblemFilter::Warnings && row.severity != ProblemSeverity::Warn) return false;
    const std::string q = problem_lower(problem_trim(query));
    if (q.empty()) return true;
    std::string hay = problem_lower(row.file + " " + problem_location(row) + " " + row.text + " " +
                                    (row.severity == ProblemSeverity::Error ? "error" : "warning"));
    if (row.line > 0) hay += " line " + std::to_string(row.line);
    if (row.source == ProblemSource::Output) hay += " output " + row.time;
    return hay.find(q) != std::string::npos;
}

inline std::vector<ProblemRow> filter_problems(const std::vector<ProblemRow>& rows, ProblemFilter filter,
                                               const std::string& query) {
    std::vector<ProblemRow> out;
    for (const ProblemRow& row : rows) {
        if (problem_matches(row, filter, query)) out.push_back(row);
    }
    return out;
}

struct ProblemCounts {
    int errors = 0;
    int warnings = 0;
    int fixable = 0;
};

inline ProblemCounts count_problems(const std::vector<ProblemRow>& rows) {
    ProblemCounts counts;
    for (const ProblemRow& row : rows) {
        if (row.severity == ProblemSeverity::Error) {
            ++counts.errors;
        } else {
            ++counts.warnings;
        }
        if (row.fixable) ++counts.fixable;
    }
    return counts;
}

// Clipboard body: one line per visible row, location first so it reads well
// pasted into chat or an issue.
inline std::string problem_copy_text(const std::vector<ProblemRow>& rows) {
    std::string out;
    for (const ProblemRow& row : rows) {
        const std::string level = row.severity == ProblemSeverity::Error ? "error" : "warning";
        const std::string where = problem_location(row);
        if (row.source == ProblemSource::Output) {
            out += "[" + row.time + "] " + level + ": ";
            if (!where.empty() && where != "output") out += where + ": ";
            out += row.text + "\n";
        } else {
            out += (where.empty() ? std::string("editor") : where) + ": " + level + ": " + row.text + "\n";
        }
    }
    return out;
}

// F8 step over the list: -1 when there is nothing to visit, otherwise the
// next index with wrap-around.
inline int step_problem_index(int count, int current, bool forward) {
    if (count <= 0) return -1;
    if (current < 0 || current >= count) return forward ? 0 : count - 1;
    return forward ? (current + 1) % count : (current - 1 + count) % count;
}

// Tab that owns a file name from the output log. Both sides lose the folder
// and the .lua / .luau ending, so script.lua and C:\work\script.lua match the
// "script" tab. No match keeps the active tab.
inline std::string problem_base_lower(const std::string& path) {
    std::string name = path;
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string::npos) name = name.substr(slash + 1);
    name = problem_lower(name);
    if (name.size() > 5 && name.compare(name.size() - 5, 5, ".luau") == 0) {
        name.resize(name.size() - 5);
    } else if (name.size() > 4 && name.compare(name.size() - 4, 4, ".lua") == 0) {
        name.resize(name.size() - 4);
    }
    return name;
}

inline int tab_index_for_file(const std::string& file, const std::vector<std::string>& titles, int active) {
    if (file.empty()) return active;
    const std::string want = problem_base_lower(file);
    if (want.empty()) return active;
    for (size_t i = 0; i < titles.size(); ++i) {
        if (problem_base_lower(titles[i]) == want) return static_cast<int>(i);
    }
    return active;
}

} // namespace cae::ui::fx
