#pragma once

// Pure text behind the script rail "copy path" action (0.85.0). Header-only
// and free of windows.h / ImGui so the unit tests drive it without a window.

#include "ui/command_palette.hpp"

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

// Filter behind the workspace rail search box (0.86.0). The query is expected
// lowercased already (look.cpp lowercases script_filter_ once). A script is
// shown when its relative path matches the palette scoring: prefix, word
// start (after a space, slash, dash or colon) or substring anywhere. An empty
// query shows every script. Matching by word start means "farm" finds
// "auto farm.lua" and "esp" finds "hubs/esp.lua" with the same quality order
// the hub filter and the Ctrl+K palette use.
inline bool script_filter_match(std::string_view relative, std::string_view query_lower) {
    if (query_lower.empty()) return true;
    const std::string hay = palette_lower(std::string(relative));
    return palette_score(hay, std::string(query_lower)) >= 0;
}

// Count of workspace scripts that stay visible under the filter.
template <typename Scripts>
inline int script_filter_count(const Scripts& scripts, std::string_view query_lower) {
    int shown = 0;
    for (const auto& script : scripts) {
        if (script_filter_match(script.relative, query_lower)) ++shown;
    }
    return shown;
}

// Index of the first workspace script that stays visible under the filter, or
// -1 when nothing matches. Enter in the rail search box opens that script
// (0.87.0), so the top row is one key away without reaching for the mouse.
template <typename Scripts>
inline int script_first_match(const Scripts& scripts, std::string_view query_lower) {
    for (std::size_t i = 0; i < scripts.size(); ++i) {
        if (script_filter_match(scripts[i].relative, query_lower)) return static_cast<int>(i);
    }
    return -1;
}

// Label shown next to WORKSPACE in the rail header: the plain total when no
// filter is typed, else "shown/total" so a filter that hides half the list
// says so at a glance.
inline std::string script_filter_label(int shown, int total, std::string_view query_lower) {
    if (query_lower.empty()) return std::to_string(total);
    if (shown < 0) shown = 0;
    if (total < shown) total = shown;
    return std::to_string(shown) + "/" + std::to_string(total);
}

// Line drawn under the filter when nothing matches: names the query so the
// user sees why the list is empty, or the plain empty-workspace notice when
// there are no scripts at all. Empty when at least one script is visible.
inline std::string script_filter_empty(int shown, std::string_view query_lower) {
    if (shown > 0) return {};
    if (query_lower.empty()) return "no scripts match";
    return "no scripts match · " + std::string(query_lower);
}

} // namespace cae::ui::fx
