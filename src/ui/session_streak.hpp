#pragma once

// Pure logic behind the session streak: the "day 3" badge in the title bar
// and on the diagnostics page. The streak counts consecutive UTC days with
// at least one recorded session, kept as a sorted set of epoch day numbers
// in settings.json ("session_days"); the day the app runs joins the set, so
// opening Caesium is the recorded session. Header-only and free of
// windows.h / ImGui so the unit tests can drive the calendar math and the
// streak walk without a window, a GPU or a settings file.

#include "common/json.hpp"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Days since 1970-01-01 for a UTC civil date (Howard Hinnant's
// days_from_civil). Valid for any year in the date range the app can read;
// the arithmetic is pure so the tests can pin known weekdays and leap days.
inline long long epoch_day_from_civil(long long y, unsigned month, unsigned day) {
    // January and February belong to the previous year in the March-anchored
    // era math; the shift is what keeps the leap-day rule exact.
    y -= month <= 2 ? 1 : 0;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);            // [0, 399]
    const unsigned doy = (153u * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;           // [0, 146096]
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

// UTC epoch day for today, from the SYSTEMTIME fields GetSystemTime fills.
inline long long epoch_day_from_systemtime(unsigned short year, unsigned short month,
                                           unsigned short day) {
    return epoch_day_from_civil(static_cast<long long>(year), month, day);
}

// Records today: sorted insert, already-present days stay put. Returns true
// when the day was new (the caller can use it for a first-of-the-day toast;
// the streak itself never needs the flag).
inline bool session_days_record(std::vector<long long>& days, long long day) {
    const auto it = std::lower_bound(days.begin(), days.end(), day);
    if (it != days.end() && *it == day) return false;
    days.insert(it, day);
    return true;
}

// The streak: consecutive days walking backwards from today. Today counts
// only if present in the set — when it is, the run ends at today; when it
// is not (the app has not been opened yet today), the run ends at yesterday
// so a streak is not broken before the day is over. No anchor (empty set,
// last day older than yesterday) is a streak of zero.
inline long long session_streak(const std::vector<long long>& days_sorted, long long today) {
    const long long yesterday = today - 1;
    long long anchor = today;
    const bool has_today = std::binary_search(days_sorted.begin(), days_sorted.end(), today);
    const bool has_yesterday =
        std::binary_search(days_sorted.begin(), days_sorted.end(), yesterday);
    if (!has_today && !has_yesterday) return 0;
    if (!has_today) anchor = yesterday;
    // Walk back from the anchor over the sorted set, one day at a time.
    long long streak = 0;
    for (long long day = anchor;
         std::binary_search(days_sorted.begin(), days_sorted.end(), day); --day) {
        ++streak;
    }
    return streak;
}

// The badge text: "day 3". A zero streak shows nothing (the callers hide the
// badge instead of shipping an empty string into the title).
inline std::string session_streak_label(long long streak) {
    if (streak <= 0) return {};
    return "day " + std::to_string(streak);
}

// The hub header's run counter (0.92.0), riding next to the day badge: "1
// run" singular, "N runs" from two up. A zero total shows nothing — the
// callers hide the label instead of shipping an empty string.
inline std::string hub_runs_label(size_t runs) {
    if (runs == 0) return {};
    if (runs == 1) return "1 run";
    return std::to_string(runs) + " runs";
}

// settings.json "session_days": a plain array of epoch day numbers, kept
// sorted by the recorder so the file reads back in order.
inline constexpr const char* kSessionDaysKey = "session_days";

inline json::Value session_days_to_settings(const std::vector<long long>& days) {
    json::Value rows = json::Value::array();
    for (const long long day : days) rows.push_back(json::Value(static_cast<double>(day)));
    return rows;
}

// Round-trip loader: a missing, wrong-typed or junk array comes back empty;
// non-integer rows are skipped (epoch days never carry a fraction) and the
// result is re-sorted and deduped so a hand-edited settings.json cannot
// break the walk.
inline std::vector<long long> session_days_from_settings(const json::Value* value) {
    std::vector<long long> out;
    if (!value || !value->is_array()) return out;
    for (const auto& item : value->items()) {
        if (!item.is_number()) continue;
        const double raw = item.as_number();
        const double rounded = std::floor(raw);
        if (raw != rounded) continue;
        out.push_back(static_cast<long long>(rounded));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace cae::ui::fx
