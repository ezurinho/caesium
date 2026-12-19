#pragma once

#include <cstdint>

namespace cae::update_schedule {

// How often the UI asks GitHub for the latest release while it stays open.
// The update cache in updates.cpp uses the same window so a periodic check is
// never answered from a stale cache entry.
inline constexpr int64_t kAutoCheckSeconds = 10 * 60;
// Coming back to the window (alt-tab, click) asks again, but not more often
// than once a minute so focus flicker does not hammer the API.
inline constexpr int64_t kFocusGapSeconds = 60;

// True when a periodic check is due. A zero `last` means "never checked yet".
inline bool check_due(int64_t now, int64_t last, int64_t interval = kAutoCheckSeconds) {
    if (last <= 0) return true;
    return now - last >= interval;
}

// True when regaining focus should trigger a check: the previous sample was
// unfocused, the current one is focused, and the last check is older than the
// focus gap.
inline bool focus_due(bool was_focused, bool is_focused, int64_t now, int64_t last,
                      int64_t gap = kFocusGapSeconds) {
    if (!is_focused || was_focused) return false;
    if (last <= 0) return true;
    return now - last >= gap;
}

} // namespace cae::update_schedule
