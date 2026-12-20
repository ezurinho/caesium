#pragma once

// Pure logic behind the live diagnostics panel: the key-value rows the panel
// draws from the core's diagnostics reply, the uptime clock shared with the
// status bar and the muted "last refresh" line. Header-only and free of
// windows.h / ImGui so the unit tests can drive the formatting and the row
// layout without a window, a GPU or a live core.

#include <string>
#include <utility>
#include <vector>

namespace cae::ui::fx {

// One diagnostics reply from the core (MessageType::Diagnostics), already
// flattened out of the JSON into display-ready strings.
struct DiagSnapshot {
    bool has_data = false;  // false until the first diagnostics reply lands
    std::string pid;
    std::string version;
    std::string mode;
    std::string pipe;
    std::string init_error;  // non-empty = degraded core
    unsigned long long uptime_ms = 0;
};

// Session uptime formatting shared by the status-bar clock and the panel's
// uptime row: "42s", "12m 5s", "1h 23m", "2d 3h". Whole seconds; the smaller
// unit is dropped once it reads zero at the coarser end ("1h 0m" keeps its
// minutes only when they are non-zero, "1h" when the hour is alone).
inline std::string format_uptime(unsigned long long ms) {
    const unsigned long long total_seconds = ms / 1000;
    const unsigned long long days = total_seconds / 86400;
    const unsigned long long hours = (total_seconds % 86400) / 3600;
    const unsigned long long minutes = (total_seconds % 3600) / 60;
    const unsigned long long seconds = total_seconds % 60;

    if (days > 0) {
        std::string text = std::to_string(days) + "d";
        if (hours > 0) text += " " + std::to_string(hours) + "h";
        return text;
    }
    if (hours > 0) {
        std::string text = std::to_string(hours) + "h";
        if (minutes > 0) text += " " + std::to_string(minutes) + "m";
        return text;
    }
    if (minutes > 0) {
        std::string text = std::to_string(minutes) + "m";
        if (seconds > 0) text += " " + std::to_string(seconds) + "s";
        return text;
    }
    return std::to_string(seconds) + "s";
}

// The status-bar clock: toast-free ambient state, "up 1h 23m".
inline std::string uptime_status_line(unsigned long long ms) {
    return "up " + format_uptime(ms);
}

// Init state row value: waiting until the first diagnostics reply lands, ok
// while the core reports no init error, degraded while it does (the same
// non-empty init_error the top warning strip shows).
inline const char* init_state_label(bool has_data, const std::string& init_error) {
    if (!has_data) return "waiting";
    return init_error.empty() ? "ok" : "degraded";
}

// The panel rows, in draw order: identity first (pid, uptime, mode, version),
// then the init state, the init error only when there is one, and the pipe
// name last. Init error is its own row so it can wrap without breaking the
// aligned two-column layout.
inline std::vector<std::pair<std::string, std::string>> diagnostics_rows(
    const DiagSnapshot& snapshot) {
    std::vector<std::pair<std::string, std::string>> rows;
    if (!snapshot.has_data) return rows;
    rows.push_back({"pid", snapshot.pid});
    rows.push_back({"uptime", format_uptime(snapshot.uptime_ms)});
    if (!snapshot.mode.empty()) rows.push_back({"mode", snapshot.mode});
    if (!snapshot.version.empty()) rows.push_back({"version", snapshot.version});
    rows.push_back({"init", init_state_label(snapshot.has_data, snapshot.init_error)});
    if (!snapshot.init_error.empty()) rows.push_back({"init error", snapshot.init_error});
    if (!snapshot.pipe.empty()) rows.push_back({"pipe", snapshot.pipe});
    return rows;
}

// The muted line under the rows. `age_ms` is the time since the last
// diagnostics reply; a never-refreshed panel (age below zero is impossible,
// so the caller passes its own "no data yet" flag through has_data) reads
// "never" instead of a fake age.
inline std::string diagnostics_refresh_line(bool has_data, unsigned long long age_ms) {
    if (!has_data) return "last refresh: never";
    if (age_ms < 1000) return "last refresh: just now";
    return "last refresh: " + std::to_string(age_ms / 1000) + " s ago";
}

} // namespace cae::ui::fx
