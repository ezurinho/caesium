#include "common/queue_history.hpp"

#include "common/json.hpp"

#include <cmath>
#include <cstdio>

namespace cae::qh {

bool add(std::vector<Entry>& list, Entry entry) {
    if (entry.name.empty() || entry.path.empty()) return false;
    if (!std::isfinite(entry.ms) || entry.ms < 0.0) entry.ms = 0.0;
    if (entry.at.size() > 16) entry.at.resize(16);
    list.insert(list.begin(), std::move(entry));
    if (list.size() > kMaxEntries) list.resize(kMaxEntries);
    return true;
}

void clear(std::vector<Entry>& list) {
    list.clear();
}

std::string duration_text(double ms) {
    if (!std::isfinite(ms) || ms < 0.0) ms = 0.0;
    char buffer[48];
    if (ms < 1.0) {
        std::snprintf(buffer, sizeof(buffer), "%.1f ms", ms);
    } else if (ms < 1000.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f ms", ms);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f s", ms / 1000.0);
    }
    return buffer;
}

std::string describe(const Entry& entry) {
    std::string out = entry.name + " · " + (entry.ok ? "ok" : "failed") + " · " +
                      duration_text(entry.ms);
    if (!entry.at.empty()) out += " · " + entry.at;
    return out;
}

std::string to_json(const std::vector<Entry>& list) {
    json::Value root = json::Value::object();
    root.set("version", json::Value(1));
    json::Value items = json::Value::array();
    for (const auto& entry : list) {
        json::Value item = json::Value::object();
        item.set("name", json::Value(entry.name));
        item.set("path", json::Value(entry.path));
        item.set("ok", json::Value(entry.ok));
        item.set("ms", json::Value(entry.ms));
        item.set("at", json::Value(entry.at));
        items.push_back(std::move(item));
    }
    root.set("entries", std::move(items));
    return json::dump(root, true);
}

bool from_json(const std::string& text, std::vector<Entry>& out, std::string& error) {
    error.clear();
    std::string parse_error;
    const auto parsed = json::parse(text, parse_error);
    if (!parsed) {
        error = "not valid json";
        return false;
    }
    if (!parsed->is_object()) {
        error = "queue history must be a json object";
        return false;
    }
    const auto* items = parsed->find("entries");
    if (!items || !items->is_array()) {
        error = "queue history list is missing";
        return false;
    }
    if (items->items().size() > kMaxEntries) {
        error = "too many queue history entries";
        return false;
    }
    std::vector<Entry> loaded;
    for (const auto& item : items->items()) {
        if (!item.is_object()) {
            error = "queue history entry must be an object";
            return false;
        }
        const auto* name = item.find("name");
        const auto* path = item.find("path");
        const auto* ok = item.find("ok");
        const auto* ms = item.find("ms");
        if (!name || !name->is_string() || !path || !path->is_string() || !ok ||
            !ok->is_bool() || !ms || !ms->is_number()) {
            error = "queue history entry is missing fields";
            return false;
        }
        Entry entry;
        entry.name = name->as_string();
        entry.path = path->as_string();
        entry.ok = ok->as_bool();
        const double d = ms->as_number();
        if (entry.name.empty() || entry.path.empty() || !std::isfinite(d) || d < 0.0 ||
            d > 1e12) {
            error = "queue history entry has an invalid value";
            return false;
        }
        entry.ms = d;
        if (const auto* at = item.find("at"); at && at->is_string()) entry.at = at->as_string();
        loaded.push_back(std::move(entry));
    }
    out = std::move(loaded);
    return true;
}

} // namespace cae::qh
