#include "common/docstats.hpp"

#include <cstdio>

namespace cae::docstats {

namespace {

bool is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

bool is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

// Counts code points in one line (no newline inside) and drops a trailing CR
// inherited from CRLF so it does not inflate the column count.
size_t line_columns(const std::string& line) {
    size_t length = line.size();
    if (length > 0 && line[length - 1] == '\r') --length;
    size_t columns = 0;
    for (size_t i = 0; i < length; ++i) {
        if (!is_continuation(static_cast<unsigned char>(line[i]))) ++columns;
    }
    return columns;
}

bool line_is_blank(const std::string& line) {
    for (char ch : line) {
        if (!is_space(static_cast<unsigned char>(ch))) return false;
    }
    return true;
}

std::string number(size_t value) { return std::to_string(value); }

} // namespace

Stats analyze(const std::string& text) {
    Stats stats;
    stats.bytes = text.size();

    bool in_word = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        const bool continuation = is_continuation(c);
        if (!continuation) {
            ++stats.chars;
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\f' && c != '\v') {
                ++stats.chars_no_spaces;
            }
            if (c >= 0x80) ++stats.non_ascii;
        }
        if (is_space(c)) {
            in_word = false;
        } else if (!continuation && !in_word) {
            // A multibyte character counts as one word character: its lead
            // byte is not a continuation, so the word starts on it.
            in_word = true;
            ++stats.words;
        } else if (continuation && !in_word) {
            // Stray continuation byte with no lead: count it as word content
            // so malformed UTF-8 never loses a word.
            in_word = true;
            ++stats.words;
        }
    }

    // Lines split on '\n'; a trailing newline does not open an extra line.
    size_t line_number = 0;
    size_t line_start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        const bool at_end = i == text.size();
        if (!at_end && text[i] != '\n') continue;
        if (at_end && line_start == text.size()) break;
        const std::string line = text.substr(line_start, i - line_start);
        ++line_number;
        if (line_is_blank(line)) ++stats.blank_lines;
        const size_t columns = line_columns(line);
        if (columns > stats.longest_line) {
            stats.longest_line = columns;
            stats.longest_line_number = line_number;
        }
        line_start = i + 1;
    }
    stats.lines = line_number;
    if (stats.lines > 0) {
        stats.average_line = static_cast<double>(stats.chars) / static_cast<double>(stats.lines);
    }
    return stats;
}

std::string summary(const Stats& stats) {
    return std::to_string(stats.lines) + (stats.lines == 1 ? " line · " : " lines · ") +
           std::to_string(stats.words) + (stats.words == 1 ? " word · " : " words · ") +
           std::to_string(stats.chars) + (stats.chars == 1 ? " char" : " chars");
}

std::vector<std::pair<std::string, std::string>> rows(const Stats& stats) {
    std::vector<std::pair<std::string, std::string>> out;
    out.emplace_back("lines", number(stats.lines));
    out.emplace_back("words", number(stats.words));
    out.emplace_back("characters", number(stats.chars));
    out.emplace_back("characters (no spaces)", number(stats.chars_no_spaces));
    out.emplace_back("bytes", number(stats.bytes));
    out.emplace_back("blank lines", number(stats.blank_lines));
    out.emplace_back("longest line",
                     stats.lines == 0 ? std::string("0 chars")
                                      : std::to_string(stats.longest_line) + " chars · line " +
                                            std::to_string(stats.longest_line_number));
    char average[48];
    std::snprintf(average, sizeof(average), "%.1f chars", stats.average_line);
    out.emplace_back("average line", average);
    out.emplace_back("non-ascii chars", number(stats.non_ascii));
    return out;
}

} // namespace cae::docstats
