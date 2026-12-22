#pragma once

// Session word totals (0.90.0): the status bar's muted "123w 4567c" line —
// words and characters summed across every open tab, shown only when more
// than one tab is open (a lone tab's own tally already sits in the
// word-count segment and its popover). Pure assembly here; the caller walks
// the tabs' text each frame. Header-only and free of windows.h / ImGui so
// the unit tests can drive it without a window or a GPU.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace cae::ui::fx {

// One "Nw Mc" line over per-tab (words, chars) tallies. Empty with fewer
// than two tabs: the single-tab case has nothing to add.
inline std::string session_word_line(const std::vector<std::pair<size_t, size_t>>& per_tab) {
    if (per_tab.size() < 2) return {};
    size_t words = 0;
    size_t chars = 0;
    for (const auto& tab : per_tab) {
        words += tab.first;
        chars += tab.second;
    }
    return std::to_string(words) + "w " + std::to_string(chars) + "c";
}

} // namespace cae::ui::fx
