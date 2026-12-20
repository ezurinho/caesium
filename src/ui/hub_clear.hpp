#pragma once

// Hub "clear recents": the pure half of the small button next to the hub
// search that wipes the recently-run history. The per-listing run counters
// live in their own map and stay untouched — only the history list goes.
// The button reports how many entries were removed so the confirmation
// toast can name the count. Header-only and free of windows.h / ImGui so
// the unit tests can drive it without a window.

#include <string>
#include <vector>

namespace cae::ui::fx {

// Empties the recent-run history and returns how many entries it held.
// An empty history clears as a no-op and reads 0.
inline int hub_clear_recent(std::vector<std::string>& recent) {
    const int removed = static_cast<int>(recent.size());
    recent.clear();
    return removed;
}

} // namespace cae::ui::fx
