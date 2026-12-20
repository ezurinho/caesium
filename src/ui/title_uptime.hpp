#pragma once

// Title-bar uptime: the compact " · up 1h 02m" suffix the window title gains,
// refreshed every 30 s. The session-stats footer carries no uptime of its own
// (its span is the activity-log one), so this header owns the formatter; it
// mirrors fx::format_uptime (diagnostics) but zero-pads the minor unit so the
// title width stays steady between refreshes. Header-only and free of
// windows.h / ImGui so the unit tests can drive the formatting without a
// window or a GPU.

#include <cstdio>
#include <string>

namespace cae::ui::fx {

// "0m" at and under a minute, "5m" under an hour, "1h 02m" under a day,
// "2d 03h" past it. The minor unit only exists next to a major one, and it
// reads two digits there so the title width does not wobble.
inline std::string format_title_uptime(unsigned long long ms) {
    const unsigned long long total_seconds = ms / 1000;
    const unsigned long long days = total_seconds / 86400;
    const unsigned long long hours = (total_seconds % 86400) / 3600;
    const unsigned long long minutes = (total_seconds % 3600) / 60;
    char buffer[32];
    if (days > 0) {
        std::snprintf(buffer, sizeof(buffer), "%llud %02lluh", days, hours);
    } else if (hours > 0) {
        std::snprintf(buffer, sizeof(buffer), "%lluh %02llum", hours, minutes);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%llum", minutes);
    }
    return buffer;
}

// The full suffix appended to the base title: " · up 1h 02m".
inline std::string title_uptime_suffix(unsigned long long ms) {
    return " \xc2\xb7 up " + format_title_uptime(ms);
}

} // namespace cae::ui::fx
