#pragma once

// Pure logic behind the word-count popover: clicking the status bar's word
// count segment opens a small popover with the full character/line tally of
// the active buffer — the segment is the summary, the popover the detail.
// Line semantics follow the editor (docstats): a trailing newline ends the
// last line rather than opening an empty one, so "a\nb\n" is two lines.
// Header-only and free of windows.h / ImGui so the unit tests can drive the
// counters without a window or a GPU.

#include "ui/word_count.hpp"

#include <string>
#include <utility>
#include <vector>

namespace cae::ui::fx {

// Lines as the editor draws them: a trailing newline closes the last line
// instead of opening an empty one, and an empty buffer has no lines at all.
inline size_t wc_line_count(const std::string& text) {
    if (text.empty()) return 0;
    size_t lines = 1;
    for (const char c : text) {
        if (c == '\n') ++lines;
    }
    if (text.back() == '\n') --lines;
    return lines;
}

// Code points that are not whitespace, over the same trailing-line-ending-free
// view count_chars uses. Multibyte characters count once (continuation bytes
// are skipped), so "héllo" is five and "a  b" is three.
inline size_t wc_chars_no_spaces(const std::string& text) {
    std::string_view view = text;
    if (!view.empty() && view.back() == '\n') {
        view.remove_suffix(1);
        if (!view.empty() && view.back() == '\r') view.remove_suffix(1);
    }
    size_t chars = 0;
    for (const char raw : view) {
        if (!wc_is_continuation(static_cast<unsigned char>(raw)) &&
            !wc_is_space(static_cast<unsigned char>(raw))) {
            ++chars;
        }
    }
    return chars;
}

// The popover rows for the active buffer, label first, formatted value second,
// in fixed display order: words, characters, characters without spaces,
// lines, bytes. An empty buffer draws no segment in the status bar and gets
// no rows — the caller keeps the popover closed where there is nothing to say.
inline std::vector<std::pair<std::string, std::string>> wc_popover_rows(const std::string& text) {
    if (text.empty()) return {};
    std::vector<std::pair<std::string, std::string>> rows;
    rows.emplace_back("words", std::to_string(count_words(text)));
    rows.emplace_back("characters", std::to_string(count_chars(text)));
    rows.emplace_back("characters (no spaces)", std::to_string(wc_chars_no_spaces(text)));
    rows.emplace_back("lines", std::to_string(wc_line_count(text)));
    rows.emplace_back("bytes", std::to_string(text.size()));
    return rows;
}

} // namespace cae::ui::fx
