#pragma once

// Session summary export: one JSON line on the clipboard for the "copy
// session summary" action (the Activity log viewer footer and a Ctrl+K
// command). The line carries the app version, the session uptime, the
// activity-log session stats and the faded-toast counts by kind. Header-only
// and free of windows.h / ImGui so the unit tests can drive the builder
// without a window or a GPU.

#include "common/json.hpp"
#include "ui/session_stats.hpp"
#include "ui/toast_history.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Toast counts by kind, the three tints the toast path actually fires (the
// activity log's warn and update kinds never come through the toast ring).
struct SessionToastCounts {
    size_t info = 0;
    size_t success = 0;
    size_t error = 0;
};

// Counts a toast-history snapshot (oldest first, the order the ring keeps)
// into the three kind buckets; unknown kinds are ignored rather than invented.
inline SessionToastCounts toast_counts_by_kind(const std::vector<ToastHistoryEntry>& oldest_first) {
    SessionToastCounts counts;
    for (const ToastHistoryEntry& entry : oldest_first) {
        if (entry.kind == "success") ++counts.success;
        else if (entry.kind == "error") ++counts.error;
        else if (entry.kind == "info") ++counts.info;
    }
    return counts;
}

// The clipboard line, one compact JSON object. Key order is the insertion
// order below (json::dump never reorders): version, uptime_seconds, session,
// toasts. A negative uptime or span reads as zero — the counters are sizes,
// never debts. The strings the ring keeps (kind names) are the only vocabulary.
inline std::string session_export_json(const std::string& version, int uptime_seconds,
                                       const SessionStats& stats,
                                       const SessionToastCounts& toasts) {
    json::Value root = json::Value::object();
    root.set("version", json::Value(version));
    root.set("uptime_seconds", json::Value(uptime_seconds < 0 ? 0 : uptime_seconds));
    json::Value session = json::Value::object();
    session.set("events", json::Value(static_cast<int>(stats.events)));
    session.set("errors", json::Value(static_cast<int>(stats.errors)));
    session.set("warnings", json::Value(static_cast<int>(stats.warnings)));
    session.set("span_seconds", json::Value(stats.span_seconds < 0 ? 0 : stats.span_seconds));
    root.set("session", session);
    json::Value toasts_json = json::Value::object();
    toasts_json.set("info", json::Value(static_cast<int>(toasts.info)));
    toasts_json.set("success", json::Value(static_cast<int>(toasts.success)));
    toasts_json.set("error", json::Value(static_cast<int>(toasts.error)));
    root.set("toasts", toasts_json);
    return json::dump(root);
}

} // namespace cae::ui::fx
