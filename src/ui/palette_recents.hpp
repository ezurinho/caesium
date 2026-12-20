#pragma once

// Pure logic behind the "Recent" section of the Ctrl+K command palette: the
// last executed commands come back newest first, deduped by command id and
// capped, persisted in settings.json like the other profile bits. Header-only
// and free of windows.h / ImGui so the unit tests can drive the ring without
// a window, a GPU or a settings file.

#include "common/json.hpp"

#include <string>
#include <vector>

namespace cae::ui::fx {

// One remembered command: the label and detail snapshot taken at execution
// (some labels are dynamic — "toggle word wrap on") plus the command id the
// App dispatches on. The id doubles as the dedupe key.
struct RecentCommand {
    std::string label;
    std::string detail;
    std::string command;
};

// The recents ring keeps the last 5 executed commands; older ones fall off.
inline constexpr size_t kPaletteRecentsMax = 5;

// Pushes `entry` to the front, dropping any earlier copy with the same
// command id and capping the ring. An empty command id never enters —
// everything the palette dispatches on has one.
inline std::vector<RecentCommand> palette_recents_push(std::vector<RecentCommand> recents,
                                                       const RecentCommand& entry) {
    if (entry.command.empty()) return recents;
    std::vector<RecentCommand> out;
    out.reserve(recents.size() + 1);
    out.push_back(entry);
    for (const RecentCommand& row : recents) {
        if (out.size() >= kPaletteRecentsMax) break;
        if (row.command == entry.command) continue;
        out.push_back(row);
    }
    return out;
}

// settings.json "palette_recents": an array of {label, detail, command}
// objects, newest first — the same shape the recent-files key uses, just
// with objects instead of bare strings.
inline constexpr const char* kPaletteRecentsKey = "palette_recents";

inline json::Value palette_recents_to_settings(const std::vector<RecentCommand>& recents) {
    json::Value rows = json::Value::array();
    for (const RecentCommand& row : recents) {
        json::Value item = json::Value::object();
        item.set("label", json::Value(row.label));
        item.set("detail", json::Value(row.detail));
        item.set("command", json::Value(row.command));
        rows.push_back(std::move(item));
    }
    return rows;
}

// Round-trip loader: a missing, wrong-typed or junk array comes back empty;
// rows without a label or command are skipped; the cap is re-applied so a
// hand-edited settings.json cannot smuggle in a bigger ring. The stored order
// is already newest first, so rows are kept in place — deduped on the first
// occurrence — instead of being pushed like live executions.
inline std::vector<RecentCommand> palette_recents_from_settings(const json::Value* value) {
    std::vector<RecentCommand> out;
    if (!value || !value->is_array()) return out;
    for (const auto& item : value->items()) {
        if (!item.is_object()) continue;
        const auto* label = item.find("label");
        const auto* detail = item.find("detail");
        const auto* command = item.find("command");
        if (!label || !label->is_string() || !command || !command->is_string()) continue;
        RecentCommand row;
        row.label = label->as_string();
        if (detail && detail->is_string()) row.detail = detail->as_string();
        row.command = command->as_string();
        if (row.command.empty()) continue;
        bool seen = false;
        for (const RecentCommand& kept : out) {
            if (kept.command == row.command) {
                seen = true;
                break;
            }
        }
        if (seen) continue;
        if (out.size() >= kPaletteRecentsMax) break;
        out.push_back(std::move(row));
    }
    return out;
}

} // namespace cae::ui::fx
