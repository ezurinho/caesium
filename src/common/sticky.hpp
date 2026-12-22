#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::sticky {

// 0.99.0: the block header above the cursor. Scans upward from the cursor
// line for the nearest line that opens a function block — a function
// definition (from the same grammar the outline scanner uses, simplified to
// a prefix match) or a `do`/`repeat` opener — and returns it trimmed, with
// its 1-based line number. 0/empty when there is nothing above.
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

inline Header header_above(const std::string& text, size_t cursor_offset,
                           size_t max_scan_lines = 400) {
    Header h;
    if (cursor_offset > text.size()) cursor_offset = text.size();
    // current line index
    int line = 1;
    size_t pos = 0;
    std::vector<size_t> starts;  // offset of each line start
    starts.push_back(0);
    for (const char c : text) {
        if (c == '\n') {
            starts.push_back(pos + 1);
            ++line;
        }
        ++pos;
    }
    (void)line;
    // find the line containing the cursor
    size_t idx = 0;
    for (size_t i = 0; i < starts.size(); ++i) {
        if (starts[i] <= cursor_offset) idx = i; else break;
    }
    // walk up
    size_t scanned = 0;
    for (size_t i = idx + 1; i-- > 0;) {
        if (scanned >= max_scan_lines) break;
        ++scanned;
        const size_t end = text.find('\n', starts[i]);
        const std::string row = text.substr(starts[i], (end == std::string::npos ? text.size() : end) - starts[i]);
        if (is_function_open(row)) {
            size_t b = 0;
            while (b < row.size() && (row[b] == ' ' || row[b] == '\t')) ++b;
            h.text = row.substr(b, 80);
            h.line = static_cast<int>(i) + 1;
            return h;
        }
    }
    return h;
}

}  // namespace cae::sticky
