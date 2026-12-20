#pragma once

// Pure logic behind the activity log's session stats footer: totals and
// error/warn counts over the ring plus the oldest-to-newest span rendered as
// one compact line ("14 events · 2 errors · 6m span"). Header-only and free
// of windows.h / ImGui so the unit tests can drive the parsing, the span
// formatting and the line assembly without a window or a GPU.

#include "ui/action_log.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Seconds of day parsed from the "HH:MM:SS" stamp the ring keeps; -1 when the
// field is junk (never produced by format_log_clock, but the footer must not
// trust it).
inline int parse_log_time(const std::string& time) {
    if (time.size() != 8 || time[2] != ':' || time[5] != ':') return -1;
    for (size_t i = 0; i < 8; ++i) {
        if (i == 2 || i == 5) continue;
        if (time[i] < '0' || time[i] > '9') return -1;
    }
    const int hour = (time[0] - '0') * 10 + (time[1] - '0');
    const int minute = (time[3] - '0') * 10 + (time[4] - '0');
    const int second = (time[6] - '0') * 10 + (time[7] - '0');
    if (hour > 23 || minute > 59 || second > 59) return -1;
    return hour * 3600 + minute * 60 + second;
}

// Human span: exact seconds under a minute, minutes up to the hour (rounded,
// never "0m"), hours plus zero-padded minutes up to the day, then days.
inline std::string format_log_span(int seconds) {
    if (seconds < 0) seconds = 0;
    char buffer[32];
    if (seconds < 60) {
        std::snprintf(buffer, sizeof(buffer), "%ds", seconds);
    } else if (seconds < 3600) {
        const int minutes = (seconds + 30) / 60;
        std::snprintf(buffer, sizeof(buffer), "%dm", minutes);
    } else if (seconds < 86400) {
        int hours = seconds / 3600;
        int minutes = (seconds % 3600 + 30) / 60;
        if (minutes == 60) { ++hours; minutes = 0; }
        std::snprintf(buffer, sizeof(buffer), "%dh %02dm", hours, minutes);
    } else {
        const int days = seconds / 86400;
        int hours = (seconds % 86400 + 1800) / 3600;
        if (hours == 24) hours = 23;
        std::snprintf(buffer, sizeof(buffer), "%dd %02dh", days, hours);
    }
    return buffer;
}

// Totals computed purely from the ring's snapshot. The span is the walk from
// the first stamped event to the last, summing the gaps between consecutive
// stamps and adding a day wherever the clock steps backwards (midnight
// crossed) — so the line reads the same whichever order the caller keeps.
// Entries with junk stamps are counted but do not move the span.
struct SessionStats {
    size_t events = 0;
    size_t errors = 0;
    size_t warnings = 0;
    int span_seconds = 0;
};

inline SessionStats session_stats(const std::vector<ActionLogEntry>& oldest_first) {
    SessionStats stats;
    stats.events = oldest_first.size();
    int previous = -1;
    for (const ActionLogEntry& entry : oldest_first) {
        if (entry.kind == "error") ++stats.errors;
        if (entry.kind == "warn") ++stats.warnings;
        const int stamp = parse_log_time(entry.time);
        if (stamp < 0) continue;
        if (previous >= 0) {
            // A stamp going backwards means midnight was crossed: the gap
            // owes a day instead of counting negative.
            stats.span_seconds += stamp >= previous ? stamp - previous
                                                    : stamp + 86400 - previous;
        }
        previous = stamp;
    }
    return stats;
}

// The footer line: "14 events · 2 errors · 1 warn · 6m span". Error and warn
// segments appear only when nonzero, the span only when the ring holds two
// stamped events; an empty ring is just "0 events".
inline std::string session_stats_line(const std::vector<ActionLogEntry>& oldest_first) {
    const SessionStats stats = session_stats(oldest_first);
    if (stats.events == 0) return "0 events";
    std::string line = std::to_string(stats.events) + " event" + (stats.events == 1 ? "" : "s");
    if (stats.errors > 0) {
        line += " · " + std::to_string(stats.errors) +
                (stats.errors == 1 ? " error" : " errors");
    }
    if (stats.warnings > 0) {
        line += " · " + std::to_string(stats.warnings) +
                (stats.warnings == 1 ? " warn" : " warns");
    }
    const bool spannable = stats.span_seconds > 0 && stats.events >= 2;
    if (spannable) line += " · " + format_log_span(stats.span_seconds) + " span";
    return line;
}

} // namespace cae::ui::fx
