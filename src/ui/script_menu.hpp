#pragma once

// Pure text behind the script rail "copy path" action (0.85.0). Header-only
// and free of windows.h / ImGui so the unit tests drive it without a window.

#include <string>
#include <string_view>

namespace cae::ui::fx {

inline std::string trim_copy(std::string_view text) {
    std::size_t first = 0;
    std::size_t last = text.size();
    while (first < last && (text[first] == ' ' || text[first] == '\t' || text[first] == '\r' ||
                            text[first] == '\n')) {
        ++first;
    }
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t' || text[last - 1] == '\r' ||
                            text[last - 1] == '\n')) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

// The string placed on the clipboard for a script: the full path when there is
// one, else the relative name. Surrounding whitespace is dropped so a pasted
// line opens the file without a stray space at the end.
inline std::string script_copy_path(std::string_view relative, std::string_view full_path) {
    const std::string full = trim_copy(full_path);
    if (!full.empty()) return full;
    return trim_copy(relative);
}

// Log line for the "copy path" menu item. Empty when there is nothing to name.
inline std::string script_copy_toast(std::string_view relative, std::string_view full_path) {
    if (script_copy_path(relative, full_path).empty()) return {};
    const std::string rel = trim_copy(relative);
    return rel.empty() ? std::string("path copied") : "path copied \xc2\xb7 " + rel;
}

} // namespace cae::ui::fx
