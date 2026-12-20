#pragma once

// Backup reminder: an edited buffer whose content exists nowhere but this
// process's memory is one crash away from gone. When the active tab has been
// dirty for a while with no durable snapshot of the current text — no
// autosave copy on disk, nothing in the edit-history store that covers the
// buffer — a muted one-time strip points at Ctrl+S. Dismissing keeps it
// quiet for the rest of the session; it is never persisted, so a fresh run
// may ask again. Header-only and free of windows.h / ImGui so the unit tests
// can drive the decision without a window or a GPU.

namespace cae::ui::fx {

// Idle minutes before the reminder may fire.
inline constexpr double kBackupRemindMinutes = 20.0;

// Dirty duration in minutes from the ms tick the tab went dirty. A zero
// dirty-since tick means "not timed" and reads as zero minutes.
inline double dirty_minutes(unsigned long long now_ms, unsigned long long dirty_since_ms) {
    if (dirty_since_ms == 0 || now_ms <= dirty_since_ms) return 0.0;
    return static_cast<double>(now_ms - dirty_since_ms) / 60000.0;
}

// True only when it can help: the buffer has no snapshot anywhere durable
// and has been dirty for at least the threshold, and the user has not
// dismissed the strip this session.
inline bool should_remind(bool has_snapshot, double dirty_min, bool dismissed_this_session,
                          double threshold_minutes = kBackupRemindMinutes) {
    return !has_snapshot && dirty_min >= threshold_minutes && !dismissed_this_session;
}

// The muted strip text, pinned here so the test locks the wording.
inline const char* backup_remind_text() {
    return "no backup of this edit yet · it only lives in memory · ctrl+s saves";
}

} // namespace cae::ui::fx
