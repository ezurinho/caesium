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
// What the fix button on a row does. None hides the button.
enum class ProblemFix { None, Deprecated, Underscore, Parens, Chain, DeadAndOr, DropBranch, SameLine, TableOp,
                        ApiName, DotMethod };

struct ProblemRow {
    ProblemSource source = ProblemSource::Editor;
    ProblemSeverity severity = ProblemSeverity::Warn;
    std::string file;  // tab name for editor rows, parsed file for output rows
    int line = 0;      // 1-based; 0 when the message names no line
    std::string text;  // message, without the "line N: " prefix
    std::string time;  // output rows only
    ProblemFix fix = ProblemFix::None;
    // Underline span on the line, for the editor: byte column (0-based) and
    // byte length. Length 0 means the whole trimmed line.
    int column = 0;
    int length = 0;
    // Name the check points at (wait, spare, math); empty when there is none.
    std::string token;
    // Replacement text for an API fix (Anchored, Plastic, "Part"), already
    // quoted when the finding points at a string literal; empty when the row
    // has no suggestion.
    std::string suggestion;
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

inline bool problem_same_letters(const std::string& a, const std::string& b) {
    return problem_lower(a) == problem_lower(b);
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

// Live lint over every open tab. Warnings only; deprecated call rows rewrite
// wait/spawn/delay and unused local rows get the `_` prefix fix.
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
            const bool api_name_fix =
                (finding.kind == LintKind::UnknownMember || finding.kind == LintKind::UnknownEnum ||
                 finding.kind == LintKind::UnknownType) &&
                !finding.suggestion.empty() && problem_same_letters(finding.suggestion, finding.token);
            row.fix = finding.kind == LintKind::Deprecated ? ProblemFix::Deprecated
                      : (finding.kind == LintKind::UnusedLocal || finding.kind == LintKind::ImportUnused)
                          ? ProblemFix::Underscore
                      : (finding.kind == LintKind::ComparisonPrecedence && finding.token == "not")
                          ? ProblemFix::Parens
                      : (finding.kind == LintKind::ComparisonPrecedence &&
                         (finding.token == "==" || finding.token == "~="))
                          ? ProblemFix::Chain
                      : (finding.kind == LintKind::MisleadingAndOr &&
                         misleading_and_or_fixable(tab.text, finding.line, finding.column))
                          ? ProblemFix::DeadAndOr
                      : finding.kind == LintKind::DuplicateCondition ? ProblemFix::DropBranch
                      : finding.kind == LintKind::SameLineStatement ? ProblemFix::SameLine
                      : (finding.kind == LintKind::TableOperations &&
                         (finding.token == "insert-append" || finding.token == "insert-zero" ||
                          finding.token == "remove-zero" || finding.token == "move-zero" ||
                          finding.token == "move-zero-to"))
                          ? ProblemFix::TableOp
                      : finding.kind == LintKind::DotMethodCall ? ProblemFix::DotMethod
                      : api_name_fix ? ProblemFix::ApiName
                                                                     : ProblemFix::None;
            row.column = finding.column;
            row.length = finding.length;
            row.token = finding.token;
            row.suggestion = api_fix_text(tab.text, finding);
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
                                    row.token + " " +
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
        if (row.fix != ProblemFix::None) ++counts.fixable;
    }
    return counts;
}

// Byte span of the trimmed content of one line: the whole-line underline for
// findings without a token span (code after return, unreachable code).
struct TextSpan {
    int start = 0;
    int length = 0;
};

// Visual column of a byte index inside one line: tabs jump to the next tab
// stop and UTF-8 continuation bytes do not count. Matches the editor's own
// column math so underlines land on the right glyphs.
inline int problem_visual_column(const std::string& line, int byte_index, int tab_size) {
    if (tab_size <= 0) tab_size = 4;
    const int limit = std::min<int>(byte_index < 0 ? 0 : byte_index, static_cast<int>(line.size()));
    int col = 0;
    int i = 0;
    while (i < limit) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (c == '\t') {
            col = (col / tab_size) * tab_size + tab_size;
        } else if ((c & 0xC0) != 0x80) {
            ++col;
        }
        ++i;
    }
    return col;
}

// Byte index of a visual column inside one line: the inverse of
// problem_visual_column. A column past the end of the line returns the line
// length; a column inside a tab returns the tab's byte index.
inline int problem_byte_at_column(const std::string& line, int visual_col, int tab_size) {
    if (tab_size <= 0) tab_size = 4;
    if (visual_col <= 0) return 0;
    int col = 0;
    int i = 0;
    const int n = static_cast<int>(line.size());
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        int next = col + 1;
        if (c == '\t') next = (col / tab_size) * tab_size + tab_size;
        if (visual_col < next) return i;
        col = next;
        ++i;
        while (i < n && (static_cast<unsigned char>(line[i]) & 0xC0) == 0x80) ++i;
    }
    return n;
}

inline TextSpan problem_line_span(const std::string& line) {
    size_t a = 0;
    size_t b = line.size();
    while (a < b && (line[a] == ' ' || line[a] == '\t' || line[a] == '\r')) ++a;
    while (b > a && (line[b - 1] == ' ' || line[b - 1] == '\t' || line[b - 1] == '\r')) --b;
    return {static_cast<int>(a), static_cast<int>(b - a)};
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
