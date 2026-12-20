#pragma once

// Hub list import/export: the "export lists" / "import lists" buttons next to
// the saved-list exchange. Export writes the persisted favorites, recently-run
// history and per-listing run counters to one JSON file (the hub.json schema
// plus a "schema" mark so a foreign file can be told apart). Import merges a
// file back in: run counters take the max of the two sides, favorites union,
// and every key only one side knows survives untouched. Header-only and free
// of windows.h / ImGui so the unit tests can drive the merge without a
// window.

#include "common/json.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Marks an export so a future schema change can be detected on import.
inline constexpr const char* kHubListsSchema = "caesium-hub-1";

// Same shape as hub.json: favorites and history are "source:id" key arrays,
// runs maps the same keys to integer counters. The recent-history cap (20)
// and the counters-only-when-positive rule match hub::meta_to_json.
using HubRunCounts = std::map<std::string, int>;

struct HubLists {
    std::vector<std::string> favorites;
    std::vector<std::string> recent;
    HubRunCounts runs;
};

// The export body. Key order is fixed (schema, favorites, history, runs) so
// the same lists always render the same bytes; a zero or absent counter is
// skipped, mirroring hub.json.
inline std::string hub_lists_export_json(const HubLists& lists) {
    json::Value root = json::Value::object();
    root.set("schema", json::Value(kHubListsSchema));
    json::Value favs = json::Value::array();
    for (const auto& key : lists.favorites) favs.push_back(json::Value(key));
    root.set("favorites", std::move(favs));
    json::Value hist = json::Value::array();
    for (const auto& key : lists.recent) hist.push_back(json::Value(key));
    root.set("history", std::move(hist));
    json::Value runs = json::Value::object();
    for (const auto& [key, count] : lists.runs) {
        if (count > 0) runs[key] = static_cast<double>(count);
    }
    root.set("runs", std::move(runs));
    return json::dump(root);
}

// Parses an export body into `out`. A missing "schema" key is accepted so a
// plain hub.json body imports too; a present key from another writer is a
// refused order, not a silent merge. Junk keys, oversized strings and
// non-integer or out-of-range counters are skipped like hub.json does.
inline bool hub_lists_import_json(const std::string& text, HubLists& out, std::string& error) {
    error.clear();
    out.favorites.clear();
    out.recent.clear();
    out.runs.clear();
    const auto parsed = json::parse(text, error);
    if (!parsed || !parsed->is_object()) {
        if (error.empty()) error = "not a JSON object";
        return false;
    }
    const auto* schema = parsed->find("schema");
    if (schema && schema->is_string() && schema->as_string() != std::string(kHubListsSchema)) {
        error = "unknown schema: " + schema->as_string();
        return false;
    }
    const auto read_keys = [&](const char* field, std::vector<std::string>& out_list,
                               size_t limit) {
        const auto* list = parsed->find(field);
        if (!list || !list->is_array()) return;
        for (const auto& item : list->items()) {
            if (!item.is_string()) continue;
            const std::string key = item.as_string();
            if (key.empty() || key.size() > 512) continue;
            if (std::find(out_list.begin(), out_list.end(), key) != out_list.end()) continue;
            if (out_list.size() >= limit) break;
            out_list.push_back(key);
        }
    };
    read_keys("favorites", out.favorites, 500);
    read_keys("history", out.recent, 20);
    const auto* runs = parsed->find("runs");
    if (!runs || !runs->is_object()) return true;
    for (const auto& [key, value] : runs->fields()) {
        if (key.empty() || key.size() > 512) continue;
        if (!value.is_number()) continue;
        const double count = value.as_number();
        if (count < 0.0 || count > 1000000.0 ||
            count != static_cast<double>(static_cast<long long>(count)))
            continue;
        out.runs[key] = static_cast<int>(count);
    }
    return true;
}

// Run counters: the max of the two sides per key. A key only one side knows
// keeps that side's value untouched — no zeroing of history, no invented
// counters.
inline void hub_lists_merge_runs(HubRunCounts& local, const HubRunCounts& incoming) {
    for (const auto& [key, count] : incoming) {
        const auto it = local.find(key);
        if (it == local.end()) local[key] = count;
        else if (count > it->second) it->second = count;
    }
}

// Favorites: union with the local order first and the imported extras
// appended, so an existing star never moves down the list.
inline void hub_lists_merge_favorites(std::vector<std::string>& local,
                                      const std::vector<std::string>& incoming) {
    for (const auto& key : incoming) {
        if (key.empty()) continue;
        if (std::find(local.begin(), local.end(), key) == local.end()) local.push_back(key);
    }
}

// Recently-run history: union like the favorites, then capped at `limit`
// (20, the hub.json cap) keeping the local order first.
inline void hub_lists_merge_recent(std::vector<std::string>& local,
                                   const std::vector<std::string>& incoming, size_t limit = 20) {
    hub_lists_merge_favorites(local, incoming);
    if (local.size() > limit) local.resize(limit);
}

} // namespace cae::ui::fx
