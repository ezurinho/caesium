#pragma once

// Pure logic behind the in-app activity log: a capped ring buffer of the
// user-relevant events the app already reports through toasts and the console
// (toasts fired, settings saved, theme changes, update checks, attach and
// detach, errors) plus the palette-scored filter the viewer draws with.
// Header-only and free of windows.h / ImGui so the unit tests can drive the
// ring, the clock formatting and the filtering without a window, a GPU or a
// settings file. Persistence across restart is deliberately not a feature.

#include "ui/command_palette.hpp"

#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace cae::ui::fx {

// One logged event. `time` is the "HH:MM:SS" wall clock captured at push; the
// kind doubles as the viewer's tint (see action_log_kind_field below).
struct ActionLogEntry {
    std::string time;
    std::string kind;  // info, success, warn, error, update
    std::string text;
};

// The ring keeps roughly the last session of user-relevant activity.
inline constexpr size_t kActionLogMax = 200;

// Thread-safe ring buffer: warn/error lines are logged straight from the pipe
// reader thread while toasts and update checks log from the UI thread.
class ActionLog {
public:
    void push(std::string time, std::string kind, std::string text) {
        std::lock_guard lock(mutex_);
        entries_.push_back(ActionLogEntry{std::move(time), std::move(kind), std::move(text)});
        while (entries_.size() > kActionLogMax) entries_.pop_front();
    }

    void clear() {
        std::lock_guard lock(mutex_);
        entries_.clear();
    }

    size_t size() const {
        std::lock_guard lock(mutex_);
        return entries_.size();
    }

    // Oldest first, the order the ring keeps. The viewer reverses it.
    std::vector<ActionLogEntry> snapshot() const {
        std::lock_guard lock(mutex_);
        return {entries_.begin(), entries_.end()};
    }

private:
    mutable std::mutex mutex_;
    std::deque<ActionLogEntry> entries_;
};

// Timestamp for a log row, from the local-time fields the caller reads with
// GetLocalTime (the same source the console lines use). Zero-padded.
inline std::string format_log_clock(int hour, int minute, int second) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d", hour, minute, second);
    return buffer;
}

// Viewer rows filtered by the same palette scoring the Ctrl+K overlay uses
// (prefix > word start > substring over kind + text, time as the detail
// column). Returns indices into `newest_first`, best match first; an empty
// query keeps the newest-first order. A non-positive cap returns nothing.
inline std::vector<int> action_log_visible(const std::vector<ActionLogEntry>& newest_first,
                                           const std::string& query, int max_rows) {
    std::vector<CommandEntry> rows;
    rows.reserve(newest_first.size());
    for (const ActionLogEntry& entry : newest_first) {
        rows.push_back({entry.kind + " " + entry.text, entry.time, ""});
    }
    return command_palette_matches(rows, query, max_rows);
}

} // namespace cae::ui::fx
