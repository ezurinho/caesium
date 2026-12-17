#include "common/luau_format.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

namespace cae::luau_format {

namespace {

struct Line {
    std::string body;
    std::string ending;
};

struct LongState {
    bool in_long = false;
    bool comment = false;
    int level = 0;
};

struct Scan {
    std::vector<std::string> words;
    std::vector<char> brackets;
    bool started_in_long = false;
    bool finished_in_long = false;
};

std::vector<Line> split_lines(const std::string& text) {
    std::vector<Line> lines;
    size_t i = 0;
    while (i < text.size()) {
        const size_t start = i;
        while (i < text.size() && text[i] != '\r' && text[i] != '\n') ++i;
        Line line;
        line.body = text.substr(start, i - start);
        if (i < text.size()) {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
                line.ending = "\r\n";
                i += 2;
            } else {
                line.ending = std::string(1, text[i]);
                ++i;
            }
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

bool is_ident_start(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return std::isalpha(u) != 0 || c == '_';
}

bool is_ident_char(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

// At text[open] == '[': returns the level when it starts a long bracket
// (`[[` is 0, `[=[` is 1, ...), or -1 for a normal index bracket.
int long_open_level(const std::string& text, size_t open) {
    if (open >= text.size() || text[open] != '[') return -1;
    size_t i = open + 1;
    int level = 0;
    while (i < text.size() && text[i] == '=') {
        ++level;
        ++i;
    }
    if (i < text.size() && text[i] == '[') return level;
    return -1;
}

// Finds the closing `]=]` for a long bracket; returns npos when it is not on
// this line and sets `closed` accordingly.
size_t find_long_close(const std::string& text, size_t from, int level, bool& closed) {
    closed = false;
    if (level < 0) return std::string::npos;
    for (size_t i = from; i < text.size(); ++i) {
        if (text[i] != ']') continue;
        size_t j = i + 1;
        int seen = 0;
        while (j < text.size() && text[j] == '=' && seen < level) {
            ++seen;
            ++j;
        }
        if (seen == level && j < text.size() && text[j] == ']') {
            closed = true;
            return j + 1;
        }
    }
    return std::string::npos;
}

Scan scan_line(const std::string& line, LongState& state) {
    Scan scan;
    scan.started_in_long = state.in_long;
    size_t i = 0;
    if (state.in_long) {
        bool closed = false;
        const size_t after = find_long_close(line, 0, state.level, closed);
        if (!closed) {
            scan.finished_in_long = true;
            return scan;
        }
        state.in_long = false;
        i = after;
    }
    while (i < line.size()) {
        const char c = line[i];
        if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') {
            if (i + 2 < line.size() && line[i + 2] == '[') {
                const int level = long_open_level(line, i + 2);
                if (level >= 0) {
                    bool closed = false;
                    const size_t after = find_long_close(line, i + 3 + static_cast<size_t>(level),
                                                         level, closed);
                    if (closed) {
                        i = after;
                        continue;
                    }
                    state.in_long = true;
                    state.comment = true;
                    state.level = level;
                    scan.finished_in_long = true;
                    return scan;
                }
            }
            break;
        }
        if (c == '\'' || c == '"' || c == '`') {
            const char quote = c;
            ++i;
            while (i < line.size()) {
                if (line[i] == '\\') {
                    i += (i + 1 < line.size()) ? 2 : 1;
                    continue;
                }
                if (line[i] == quote) {
                    ++i;
                    break;
                }
                ++i;
            }
            continue;
        }
        if (c == '[') {
            const int level = long_open_level(line, i);
            if (level >= 0) {
                bool closed = false;
                const size_t after = find_long_close(line, i + 2 + static_cast<size_t>(level),
                                                     level, closed);
                if (closed) {
                    i = after;
                    continue;
                }
                state.in_long = true;
                state.comment = false;
                state.level = level;
                scan.finished_in_long = true;
                return scan;
            }
            scan.brackets.push_back('[');
            ++i;
            continue;
        }
        if (c == '{' || c == '(' || c == '}' || c == ')' || c == ']') {
            scan.brackets.push_back(c);
            ++i;
            continue;
        }
        if (is_ident_start(c)) {
            const size_t start = i;
            ++i;
            while (i < line.size() && is_ident_char(line[i])) ++i;
            scan.words.emplace_back(line.substr(start, i - start));
            continue;
        }
        ++i;
    }
    return scan;
}

std::string trim_left(std::string_view text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    return std::string(text.substr(i));
}

std::string trim_right(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    return text;
}

bool is_closer_word(std::string_view word) {
    return word == "end" || word == "until" || word == "else" || word == "elseif";
}

struct Depth {
    int blocks = 0;
    int brackets = 0;
    LongState long_state;
};

int leading_block_closers(const std::vector<std::string>& words) {
    int count = 0;
    for (const std::string& word : words) {
        if (!is_closer_word(word)) break;
        ++count;
    }
    return count;
}

int leading_bracket_closers(const std::string& body) {
    int count = 0;
    size_t i = 0;
    while (i < body.size() && (body[i] == ' ' || body[i] == '\t')) ++i;
    while (i < body.size() && (body[i] == '}' || body[i] == ')' || body[i] == ']')) {
        ++count;
        ++i;
    }
    return count;
}

void update_depth(Depth& depth, const Scan& scan) {
    bool has_if = false;
    bool has_else = false;
    bool has_end = false;
    bool saw_loop = false;
    for (const std::string& word : scan.words) {
        if (word == "if") has_if = true;
        if (word == "else") has_else = true;
        if (word == "end") has_end = true;
    }
    // Luau `if cond then a else b` is an expression, not an open block.
    const bool if_expression = has_if && has_else && !has_end;
    int opens = 0;
    int closes = 0;
    for (const std::string& word : scan.words) {
        if (word == "function") {
            ++opens;
        } else if (word == "if") {
            if (!if_expression) ++opens;
        } else if (word == "for" || word == "while") {
            ++opens;
            saw_loop = true;
        } else if (word == "repeat") {
            ++opens;
        } else if (word == "do") {
            if (!saw_loop) ++opens;
        } else if (word == "end" || word == "until") {
            ++closes;
        }
    }
    depth.blocks = std::max(0, depth.blocks + opens - closes);
    for (const char bracket : scan.brackets) {
        if (bracket == '{' || bracket == '(' || bracket == '[') {
            ++depth.brackets;
        } else if (bracket == '}' || bracket == ')' || bracket == ']') {
            depth.brackets = std::max(0, depth.brackets - 1);
        }
    }
    depth.long_state.in_long = scan.finished_in_long;
}

std::vector<size_t> line_starts(const std::vector<Line>& lines) {
    std::vector<size_t> starts;
    starts.reserve(lines.size());
    size_t offset = 0;
    for (const Line& line : lines) {
        starts.push_back(offset);
        offset += line.body.size() + line.ending.size();
    }
    return starts;
}

size_t line_index_for(const std::vector<size_t>& starts, size_t offset, size_t text_size) {
    if (starts.empty()) return 0;
    if (offset >= text_size) return starts.size() - 1;
    const auto it = std::upper_bound(starts.begin(), starts.end(), offset);
    if (it == starts.begin()) return 0;
    return static_cast<size_t>(it - starts.begin() - 1);
}

std::string join_lines(const std::vector<Line>& lines) {
    size_t total = 0;
    for (const Line& line : lines) total += line.body.size() + line.ending.size();
    std::string out;
    out.reserve(total);
    for (const Line& line : lines) {
        out += line.body;
        out += line.ending;
    }
    return out;
}

} // namespace

Result format(const std::string& text, size_t sel_start, size_t sel_end, Options options) {
    Result result;
    if (text.size() > 1024u * 1024u) return result;
    const int width = std::clamp(options.indent_width <= 0 ? 4 : options.indent_width, 2, 8);
    const size_t start_clamped = std::min(sel_start, text.size());
    const size_t end_clamped = std::min(std::max(sel_start, sel_end), text.size());
    const bool whole_document = start_clamped == end_clamped;

    std::vector<Line> lines = split_lines(text);
    if (lines.empty()) {
        result.ok = true;
        result.text = text;
        result.sel_start = 0;
        result.sel_end = 0;
        return result;
    }
    const std::vector<size_t> starts = line_starts(lines);
    size_t first_line = 0;
    size_t last_line = lines.size();
    if (!whole_document) {
        first_line = line_index_for(starts, start_clamped, text.size());
        size_t end_index = line_index_for(starts, end_clamped, text.size());
        const bool ends_at_next_start =
            end_clamped < text.size() && end_clamped == starts[end_index] && end_index > first_line;
        last_line = ends_at_next_start ? end_index : end_index + 1;
        if (last_line > lines.size()) last_line = lines.size();
    }

    Depth depth;
    std::vector<Line> output = lines;
    size_t changed_lines = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& body = lines[i].body;
        const Scan scan = scan_line(body, depth.long_state);
        if (i < first_line || i >= last_line) {
            update_depth(depth, scan);
            continue;
        }
        result.formatted_lines++;
        std::string formatted;
        if (scan.started_in_long) {
            formatted = body;
        } else {
            bool blank = true;
            for (const char c : body) {
                if (c != ' ' && c != '\t') {
                    blank = false;
                    break;
                }
            }
            if (blank) {
                formatted.clear();
            } else {
                const int block_dedent = leading_block_closers(scan.words);
                const int bracket_dedent = leading_bracket_closers(body);
                const int blocks = std::max(0, depth.blocks - block_dedent);
                const int brackets = std::max(0, depth.brackets - bracket_dedent);
                const int level = blocks + brackets;
                std::string content = trim_left(body);
                if (options.trim_trailing) content = trim_right(std::move(content));
                formatted.assign(static_cast<size_t>(level * width), ' ');
                formatted += content;
            }
        }
        if (formatted != body) {
            ++changed_lines;
            output[i].body = std::move(formatted);
        }
        update_depth(depth, scan);
    }

    result.ok = true;
    result.changed = changed_lines > 0;
    result.changed_lines = changed_lines;
    result.text = join_lines(output);
    if (whole_document) {
        result.sel_start = 0;
        result.sel_end = 0;
    } else {
        const std::vector<size_t> new_starts = line_starts(output);
        result.sel_start = new_starts[first_line];
        const size_t last = last_line > first_line ? last_line - 1 : first_line;
        result.sel_end = new_starts[last] + output[last].body.size();
        if (result.sel_end > result.text.size()) result.sel_end = result.text.size();
    }
    return result;
}

Preview preview(const std::string& text, size_t sel_start, size_t sel_end, Options options,
                size_t max_rows) {
    Preview out;
    const Result formatted = format(text, sel_start, sel_end, options);
    if (!formatted.ok) return out;
    out.ok = true;
    out.changed = formatted.changed;
    out.formatted_lines = formatted.formatted_lines;
    out.lines_changed = formatted.changed_lines;
    if (!formatted.changed) return out;
    const std::vector<Line> before = split_lines(text);
    const std::vector<Line> after = split_lines(formatted.text);
    const size_t limit = std::min(before.size(), after.size());
    for (size_t i = 0; i < limit && out.rows.size() < max_rows; ++i) {
        if (before[i].body == after[i].body) continue;
        Row row;
        row.line = static_cast<int>(i) + 1;
        row.before = before[i].body;
        row.after = after[i].body;
        out.rows.push_back(std::move(row));
    }
    return out;
}

} // namespace cae::luau_format
