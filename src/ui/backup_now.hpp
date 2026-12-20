#pragma once

// Backup now: a status-bar button that fires the same save the backup
// reminder points at (Ctrl+S), on demand, with a toast naming the written
// path. Pure gate here: a backup may run again only after the cooldown (60 s)
// has elapsed since the last one, so button mashing cannot stack a pile of
// Save-As dialogs or rewrite storms. Header-only and free of windows.h /
// ImGui so the unit tests can drive the gate without a window.

#include <cstdint>

namespace cae::ui::fx {

// Cooldown between two "backup now" runs, in ms ticks.
inline constexpr unsigned long long kBackupNowIntervalMs = 60000ull;

// True when the action may run again: never run yet, or the last run is at
// least `min_interval_ms` in the past. A clock that reads behind the last
// stamp (now <= last) is treated as just-ran, never as a free pass.
inline bool backup_can_run_again(unsigned long long last_backup_ms, unsigned long long now_ms,
                                 unsigned long long min_interval_ms = kBackupNowIntervalMs) {
    if (last_backup_ms == 0) return true;
    if (now_ms <= last_backup_ms) return false;
    return now_ms - last_backup_ms >= min_interval_ms;
}

// The button label, pinned here so the test locks the wording.
inline const char* backup_now_button_text() { return "backup now"; }

// The cooldown toast, pinned the same way.
inline const char* backup_now_cooling_text() {
    return "backup just ran \xc2\xb7 wait a minute for the next one";
}

} // namespace cae::ui::fx
