#pragma once

// Pure logic behind the recent-toasts section of the activity log viewer: the
// last faded toasts stay queryable in a small append + cap ring so a toast
// that scrolled off the corner can still be found. Header-only and free of
// windows.h / ImGui so the unit tests can drive the ring without a window, a
// GPU or a settings file. Persistence across restart is deliberately not a
// feature (the activity log owns anything worth keeping).

#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace cae::ui::fx {

// One remembered toast: the "HH:MM:SS" wall clock captured at fire, the tint
// kind the viewer draws with (same strings the activity log uses) and the
// message.
struct ToastHistoryEntry {
    std::string time;
    std::string kind;  // info, success, error
    std::string text;
};

// The ring keeps the last 50 toasts; older ones fall off the front.
inline constexpr size_t kToastHistoryMax = 50;

// Thread-safe append + cap ring: toasts fire from the UI thread while the
// pipe reader queues its own through the same App::toast path.
class ToastHistory {
public:
    void push(std::string time, std::string kind, std::string text) {
        std::lock_guard lock(mutex_);
        entries_.push_back(ToastHistoryEntry{std::move(time), std::move(kind), std::move(text)});
        while (entries_.size() > kToastHistoryMax) entries_.pop_front();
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
    std::vector<ToastHistoryEntry> snapshot() const {
        std::lock_guard lock(mutex_);
        return {entries_.begin(), entries_.end()};
    }

private:
    mutable std::mutex mutex_;
    std::deque<ToastHistoryEntry> entries_;
};

} // namespace cae::ui::fx
