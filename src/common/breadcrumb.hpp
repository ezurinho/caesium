#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::breadcrumb {

// One block opener above the cursor: the line number (1-based) and the
// trimmed line text, capped so a long header cannot fill the bar.
struct Crumb {
    int line = 0;
    std::string text;
};

// The block headers that hold the cursor, outermost first. Blocks are
// function, if, for, while, do and repeat; `end` and `until` close them,
// `else` and `elseif` keep the same block. Strings, comments and long
// brackets are skipped, and a one-line `if a then b else c` expression does
// not open a block. Pure and deterministic.
std::vector<Crumb> path(const std::string& text, size_t cursor_offset, size_t max_crumbs = 8);

// "function farm() > if ready then > for i = 1, 10 do" for one line of text.
// When the full chain is longer than max_chars the outer crumbs drop first
// and the line starts with "... > ".
std::string join(const std::vector<Crumb>& crumbs, size_t max_chars = 120);

namespace detail {

inline bool is_ident_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

inline bool is_ident_char(char c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

// Length of a long-bracket opener at `at` ("[", zero or more "=", "[") or 0.
inline size_t long_open(const std::string& text, size_t at) {
    if (at >= text.size() || text[at] != '[') return 0;
    size_t i = at + 1;
    while (i < text.size() && text[i] == '=') ++i;
    if (i < text.size() && text[i] == '[') return i - at + 1;
    return 0;
}

// Offset just past the closer (`]`, `equals` signs, `]`) at or after `from`,
// or npos when the closer is not in this text.
inline size_t find_long_close(const std::string& text, size_t from, size_t equals) {
    size_t i = from;
    while (i < text.size()) {
        if (text[i] == ']') {
            size_t j = i + 1;
            size_t seen = 0;
            while (j < text.size() && text[j] == '=' && seen < equals) {
                ++j;
                ++seen;
            }
            if (seen == equals && j < text.size() && text[j] == ']') return j + 1;
        }
        ++i;
    }
    return std::string::npos;
}

// Offset just past the closer of the long bracket that starts at `at` with
// `open_len` bytes, or text.size() when it never closes.
inline size_t skip_long(const std::string& text, size_t at, size_t open_len) {
    const size_t close = find_long_close(text, at + open_len, open_len - 2);
    return close == std::string::npos ? text.size() : close;
}

// Offset just past the closing quote of the short string at `at`, or the
// newline (or end) when the string never closes on this line.
inline size_t skip_quoted(const std::string& text, size_t at) {
    const char quote = text[at];
    size_t i = at + 1;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\') {
            i += 2;
            continue;
        }
        if (c == quote) return i + 1;
        if (c == '\n') return i;
        ++i;
    }
    return text.size();
}

inline std::string trim_line(const std::string& line) {
    size_t begin = 0;
    size_t end = line.size();
    while (begin < end && (line[begin] == ' ' || line[begin] == '\t' || line[begin] == '\r')) ++begin;
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r')) --end;
    return line.substr(begin, end - begin);
}

inline std::string cap_text(std::string text, size_t limit) {
    if (text.size() <= limit) return text;
    text.resize(limit);
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
    if (!text.empty() && (static_cast<unsigned char>(text.back()) & 0x80) != 0) text.pop_back();
    text += "...";
    return text;
}

} // namespace detail

inline std::vector<Crumb> path(const std::string& text, size_t cursor_offset, size_t max_crumbs) {
    std::vector<Crumb> stack;
    if (text.empty() || max_crumbs == 0) return stack;
    if (cursor_offset > text.size()) cursor_offset = text.size();

    size_t cursor_line = 0;
    for (size_t i = 0; i < cursor_offset; ++i) {
        if (text[i] == '\n') ++cursor_line;
    }

    bool in_long = false;
    size_t long_len = 0;
    bool loop_needs_do = false;
    int line_number = 0;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        const int this_line = line_number++;
        start = end + 1;
        if (this_line > static_cast<int>(cursor_line)) break;

        // Collect the code words of the line, skipping strings and comments.
        std::vector<std::string> words;
        size_t i = 0;
        if (in_long) {
            const size_t close = detail::find_long_close(line, 0, long_len - 2);
            if (close == std::string::npos) {
                if (this_line == static_cast<int>(cursor_line)) break;
                continue;
            }
            in_long = false;
            i = close;
        }
        while (i < line.size()) {
            const char c = line[i];
            if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') {
                const size_t open = detail::long_open(line, i + 2);
                if (open > 0) {
                    const size_t close = detail::skip_long(line, i + 2, open);
                    if (close >= line.size()) {
                        in_long = true;
                        long_len = open;
                        break;
                    }
                    i = close;
                    continue;
                }
                break;
            }
            if (c == '\'' || c == '"' || c == '`') {
                i = detail::skip_quoted(line, i);
                continue;
            }
            if (c == '[') {
                const size_t open = detail::long_open(line, i);
                if (open > 0) {
                    const size_t close = detail::skip_long(line, i, open);
                    if (close >= line.size()) {
                        in_long = true;
                        long_len = open;
                        break;
                    }
                    i = close;
                    continue;
                }
                ++i;
                continue;
            }
            if (detail::is_ident_start(c)) {
                const size_t word_start = i;
                ++i;
                while (i < line.size() && detail::is_ident_char(line[i])) ++i;
                words.emplace_back(line.substr(word_start, i - word_start));
                continue;
            }
            ++i;
        }

        bool has_if = false;
        bool has_else = false;
        bool has_end = false;
        for (const std::string& word : words) {
            if (word == "if") has_if = true;
            if (word == "else" || word == "elseif") has_else = true;
            if (word == "end") has_end = true;
        }
        // Luau `if cond then a else b` is an expression, not an open block.
        const bool if_expression = has_if && has_else && !has_end;

        const std::string label = detail::cap_text(detail::trim_line(line), 64);
        for (const std::string& word : words) {
            if (word == "function") {
                stack.push_back({this_line + 1, label});
            } else if (word == "if") {
                if (!if_expression) stack.push_back({this_line + 1, label});
            } else if (word == "for" || word == "while") {
                stack.push_back({this_line + 1, label});
                loop_needs_do = true;
            } else if (word == "repeat") {
                stack.push_back({this_line + 1, label});
            } else if (word == "do") {
                if (loop_needs_do) {
                    loop_needs_do = false;
                } else {
                    stack.push_back({this_line + 1, label});
                }
            } else if (word == "end" || word == "until") {
                if (!stack.empty()) stack.pop_back();
            }
        }
    }

    if (stack.size() > max_crumbs) {
        stack.erase(stack.begin(), stack.end() - static_cast<std::ptrdiff_t>(max_crumbs));
    }
    return stack;
}

inline std::string join(const std::vector<Crumb>& crumbs, size_t max_chars) {
    if (crumbs.empty()) return {};
    const std::string sep = " > ";
    std::vector<std::string> parts;
    parts.reserve(crumbs.size());
    for (const Crumb& crumb : crumbs) parts.push_back(crumb.text);
    size_t total = 0;
    for (const std::string& part : parts) total += part.size();
    total += sep.size() * (parts.size() - 1);
    size_t first = 0;
    while (first + 1 < parts.size() && total > max_chars) {
        total -= parts[first].size() + sep.size();
        ++first;
    }
    std::string out = first > 0 ? "..." : "";
    if (first > 0) out += sep;
    for (size_t i = first; i < parts.size(); ++i) {
        if (i > first) out += sep;
        out += parts[i];
    }
    if (out.size() > max_chars && max_chars > 3) {
        out.resize(max_chars - 3);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80) != 0) out.pop_back();
        out += "...";
    }
    return out;
}

} // namespace cae::breadcrumb
