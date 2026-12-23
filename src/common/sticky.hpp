#pragma once

#include "common/symbols.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cae::sticky {

// One block header line: the trimmed opener line and its 1-based line number.
struct Header {
    std::string text;
    int line = 0;  // 1-based
};

inline bool is_function_open(const std::string& line) {
    // trimmed start
    size_t b = 0;
    while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) ++b;
    const std::string s = line.substr(b);
    auto starts = [&s](const char* kw) { return s.rfind(kw, 0) == 0; };
    auto starts_word = [&s](const char* kw) {
        size_t i = 0;
        while (kw[i] != '\0') {
            if (i >= s.size() || s[i] != kw[i]) return false;
            ++i;
        }
        if (i >= s.size()) return true;
        const char next = s[i];
        const bool ident = (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') ||
                           (next >= '0' && next <= '9') || next == '_';
        return !ident;
    };
    auto has_block_end = [&s](size_t from) {
        const size_t e = s.find(")", from);
        const size_t t = s.find("then", from);
        // any of the two closers present after the name is enough for the
        // heuristic; the scanner never parses full Lua
        return e != std::string::npos || t != std::string::npos;
    };
    if (starts("local function ") && has_block_end(15)) return true;
    if (starts("function ") && has_block_end(9)) return true;
    if (starts("for ") && s.find(" do", 4) != std::string::npos) return true;
    if (starts("while ") && s.find(" do", 6) != std::string::npos) return true;
    if (starts("if ") && s.find(" then", 3) != std::string::npos) return true;
    if (starts_word("repeat")) return true;
    if (starts_word("do")) return true;
    return false;
}

// Every block that holds the cursor, outermost first: functions, if
// statements, for/while loops, standalone do blocks and repeat blocks.
// Closed blocks are popped, so an `if` that ended above the cursor is not
// part of the chain. Capped at max_headers entries.
inline std::vector<Header> headers_above(const std::string& text, size_t cursor_offset,
                                         size_t max_scan_lines = 400, size_t max_headers = 8) {
    std::vector<Header> out;
    if (cursor_offset > text.size()) cursor_offset = text.size();
    std::vector<size_t> starts;
    starts.push_back(0);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n') starts.push_back(i + 1);
    }
    auto line_text = [&](int line) {
        if (line <= 0 || line > static_cast<int>(starts.size())) return std::string();
        const size_t b = starts[static_cast<size_t>(line - 1)];
        const size_t e = text.find('\n', b);
        std::string row = text.substr(b, (e == std::string::npos ? text.size() : e) - b);
        size_t t = 0;
        while (t < row.size() && (row[t] == ' ' || row[t] == '\t')) ++t;
        row = row.substr(t);
        if (row.size() > 80) row = row.substr(0, 80);
        return row;
    };
    int cursor_line = 1;
    for (size_t i = 0; i < cursor_offset && i < text.size(); ++i) {
        if (text[i] == '\n') ++cursor_line;
    }
    const std::vector<symbols::Token> tokens = symbols::tokenize(text);
    std::vector<int> stack;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const symbols::Token& t = tokens[i];
        if (t.start >= cursor_offset) break;
        const int next_depth = i + 1 < tokens.size() ? tokens[i + 1].depth : t.depth;
        if (t.text == "function") {
            stack.push_back(t.line);
        } else if (t.text == "if") {
            if (next_depth > t.depth) stack.push_back(t.line);
        } else if (t.text == "for" || t.text == "while") {
            stack.push_back(t.line);
        } else if (t.text == "do") {
            if (next_depth > t.depth) stack.push_back(t.line);
        } else if (t.text == "repeat") {
            stack.push_back(t.line);
        } else if (t.text == "end" || t.text == "until") {
            if (!stack.empty()) stack.pop_back();
        }
    }
    for (const int line : stack) {
        if (cursor_line - line > static_cast<int>(max_scan_lines)) continue;
        Header h;
        h.line = line;
        h.text = line_text(line);
        if (!h.text.empty()) out.push_back(h);
    }
    if (out.size() > max_headers) {
        out.erase(out.begin() + static_cast<std::ptrdiff_t>(max_headers), out.end());
    }
    return out;
}

inline Header header_above(const std::string& text, size_t cursor_offset,
                           size_t max_scan_lines = 400) {
    const std::vector<Header> chain = headers_above(text, cursor_offset, max_scan_lines, 8);
    return chain.empty() ? Header{} : chain.back();
}

}  // namespace cae::sticky
