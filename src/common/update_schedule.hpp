#pragma once

#include <cstdint>
#include <string>

namespace cae::update_schedule {

// How often the UI asks GitHub for the latest release while it stays open.
// The update cache in updates.cpp uses the same window so a periodic check is
// never answered from a stale cache entry.
inline constexpr int64_t kAutoCheckSeconds = 10 * 60;
// Coming back to the window (alt-tab, click) asks again, but not more often
// than once a minute so focus flicker does not hammer the API.
inline constexpr int64_t kFocusGapSeconds = 60;

// True when a periodic check is due. A zero `last` means "never checked yet".
// 1.97: apply-time digest check. The staged file was verified at download,
// but the cache can sit for hours; an apply that finds drift re-stages
// instead of installing. Case-insensitive against SHA256SUMS.txt.
inline bool staged_digest_ok(const std::string& recomputed, const std::string& expected) {
    if (recomputed.size() != 64 || expected.size() != 64) return false;
    for (size_t i = 0; i < 64; ++i) {
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(recomputed[i])));
        const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(expected[i])));
        if (a != b) return false;
    }
    return true;
}

inline bool check_due(int64_t now, int64_t last, int64_t interval = kAutoCheckSeconds) {
    if (last <= 0) return true;
    return now - last >= interval;
}

// A later check must not drop verified files that are already staged. Ready
// stays Ready only when the newer release is the same version that was staged.
inline bool keep_staged_ready(bool was_ready, bool had_files, const std::string& previous_latest,
                              const std::string& latest, bool newer) {
    return newer && was_ready && had_files && !previous_latest.empty() &&
           previous_latest == latest;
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

// Seconds until the next periodic check fires. A clock that never ran (a zero
// `last`) and an elapsed window are both due immediately: zero.
inline int64_t next_check_in(int64_t now, int64_t last, int64_t interval = kAutoCheckSeconds) {
    if (last <= 0) return 0;
    const int64_t elapsed = now - last;
    return elapsed >= interval ? 0 : interval - elapsed;
}

// The schedule line for the update pill tooltip and the updates panel:
// "next check: due now" once the window has elapsed, otherwise
// "next check: in 9m 41s" (or "in 42s" inside the last minute).
inline std::string next_check_line(int64_t now, int64_t last,
                                   int64_t interval = kAutoCheckSeconds) {
    const int64_t in = next_check_in(now, last, interval);
    if (in <= 0) return "next check: due now";
    const int64_t minutes = in / 60;
    const int64_t seconds = in % 60;
    if (minutes <= 0) return "next check: in " + std::to_string(seconds) + "s";
    return "next check: in " + std::to_string(minutes) + "m " + std::to_string(seconds) + "s";
}

} // namespace cae::update_schedule
