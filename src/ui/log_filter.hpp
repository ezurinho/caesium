#pragma once

// Activity log kind filter and copy action: three toggle chips over the event
// rows (info / warn / error; unchecking a kind hides those rows) plus the
// plain-text join the copy button puts on the clipboard. Pure logic here:
// header-only and free of windows.h / ImGui so the unit tests can drive the
// kind mapping, the filtering and the join without a window.

#include "ui/action_log.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Which chip a log kind belongs to. Everything that is not a warning or an
// error (info, success, update, anything a future kind adds) rides the info
// chip, so a new kind shows by default instead of silently vanishing.
enum class LogKindGroup { Info, Warn, Error };

inline LogKindGroup log_kind_group(const std::string& kind) {
    if (kind == "warn") return LogKindGroup::Warn;
    if (kind == "error") return LogKindGroup::Error;
    return LogKindGroup::Info;
}

// The three chips, all on in a fresh viewer: the unfiltered state.
struct LogKindChips {
    bool info = true;
    bool warn = true;
    bool error = true;
};

// Keeps the visible indices whose kind group still has its chip on, in the
// same order — a pure second pass over whatever the palette filter kept.
// Indices pointing outside `newest_first` are dropped, never dereferenced.
// An empty result is the viewer's cue to draw the muted "nothing matches"
// row instead of the rows.
inline std::vector<int> log_kind_filter(const std::vector<ActionLogEntry>& newest_first,
                                        const std::vector<int>& indices,
                                        const LogKindChips& chips) {
    std::vector<int> out;
    out.reserve(indices.size());
    for (int index : indices) {
        if (index < 0 || static_cast<size_t>(index) >= newest_first.size()) continue;
        const ActionLogEntry& row = newest_first[static_cast<size_t>(index)];
        switch (log_kind_group(row.kind)) {
            case LogKindGroup::Warn:
                if (chips.warn) out.push_back(index);
                break;
            case LogKindGroup::Error:
                if (chips.error) out.push_back(index);
                break;
            case LogKindGroup::Info:
                if (chips.info) out.push_back(index);
                break;
        }
    }
    return out;
}

// One clipboard line for one entry: "HH:MM:SS  text", with a "warn: " or
// "error: " prefix on those kinds so the plain text keeps the severity —
// info, success and update lines need no tag.
inline std::string action_log_copy_line(const ActionLogEntry& entry) {
    std::string line = entry.time;
    line += "  ";
    if (entry.kind == "warn" || entry.kind == "error") {
        line += entry.kind;
        line += ": ";
    }
    line += entry.text;
    return line;
}

// The clipboard body for the copy button: one line per visible entry, newest
// first (the order the viewer shows). An empty visible list copies nothing.
inline std::string action_log_copy_text(const std::vector<ActionLogEntry>& newest_first,
                                        const std::vector<int>& visible) {
    std::string text;
    for (int index : visible) {
        if (index < 0 || static_cast<size_t>(index) >= newest_first.size()) continue;
        text += action_log_copy_line(newest_first[static_cast<size_t>(index)]);
        text += '\n';
    }
    return text;
}

} // namespace cae::ui::fx
