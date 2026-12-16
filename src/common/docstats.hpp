#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace cae::docstats {

// Read-only metrics for the active document. Characters are UTF-8 code points
// (continuation bytes are not counted on their own); `bytes` is the raw size
// the document holds on disk. Lines follow the editor: a trailing newline ends
// the last line rather than opening an empty one, so "a\nb\n" is two lines and
// "a\nb" is two lines too. `longest_line` excludes the CR of a CRLF line and is
// measured in code points; `longest_line_number` is 1-based and 0 when empty.
struct Stats {
    size_t bytes = 0;
    size_t chars = 0;
    size_t chars_no_spaces = 0;
    size_t words = 0;
    size_t lines = 0;
    size_t blank_lines = 0;
    size_t non_ascii = 0;
    size_t longest_line = 0;
    size_t longest_line_number = 0;
    double average_line = 0.0;
};

Stats analyze(const std::string& text);

// "12 lines · 34 words · 210 chars"
std::string summary(const Stats& stats);

// Two-column rows for the statistics modal: label and formatted value.
std::vector<std::pair<std::string, std::string>> rows(const Stats& stats);

} // namespace cae::docstats
