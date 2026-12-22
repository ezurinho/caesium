#pragma once

// Line-length ruler at column 80: the pure maths behind the status-bar
// "col 80" chip. A line "crosses" the ruler when its display width — tabs
// counting as 4 columns — runs past column 80 and it carries content after
// the leading whitespace (a 100-space indent is not a long line). Header-only
// and free of windows.h / ImGui so the unit tests can drive the counting
// without a window or a GPU.

#include <cstddef>
#include <string>

namespace cae::ui::ruler {

// The column the ruler draws at: content must run past this to mark.
inline constexpr size_t kRulerColumn = 80;

// Tab advance in status-bar columns.
inline constexpr size_t kTabColumns = 4;

// Columns past column 80 (tabs count as 4), or 0 when the line stays inside
// the ruler or holds nothing but leading whitespace.
inline size_t ruler_overhang(const std::string& line_text) {
    size_t column = 0;
    bool has_content = false;
    for (const char c : line_text) {
        column += (c == '\t') ? kTabColumns : 1;
        if (c != ' ' && c != '\t') has_content = true;
    }
    if (!has_content) return 0;
    if (column <= kRulerColumn) return 0;
    return column - kRulerColumn;
}

// 1 when the line crosses column 80, else 0. An int so the caller can gate a
// status-bar segment with a bare `if`.
inline int ruler_mark(const std::string& line_text) {
    return ruler_overhang(line_text) > 0 ? 1 : 0;
}

} // namespace cae::ui::ruler
