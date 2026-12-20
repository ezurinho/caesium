#pragma once

// Pure logic behind the settings modal search field. Reuses the command
// palette scoring (prefix > word start > substring) so the modal filters with
// the same quality ranking the Ctrl+K overlay uses. Header-only and free of
// windows.h / ImGui so the unit tests can drive it without a window.

#include "ui/command_palette.hpp"

#include <initializer_list>

namespace cae::ui::fx {

// A modal row (or section heading) stays visible when the query is empty or
// matches any of the row's keywords with a non-negative palette score.
// Keywords are the row label plus the aliases a user would type ("opacity",
// "alpha", "fade" for the two opacity sliders).
inline bool settings_row_visible(const std::string& query_lower,
                                 std::initializer_list<const char*> keywords) {
    if (query_lower.empty()) return true;
    for (const char* key : keywords) {
        if (key && palette_score(palette_lower(key), query_lower) >= 0) return true;
    }
    return false;
}

} // namespace cae::ui::fx
