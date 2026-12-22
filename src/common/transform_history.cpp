#include "common/transform_history.hpp"

#include "common/json.hpp"

#include <cmath>
#include <cstdio>

namespace cae::txn {

bool repeatable(const std::string& op) {
    return op == "sort_az" || op == "sort_za" || op == "sort_length" ||
           op == "dedupe" || op == "trim" || op == "line_lf" || op == "line_crlf" ||
           op == "final_newline" || op == "final_no_newline" || op == "comment" ||
           op == "replace_all" || op == "case_upper" || op == "case_lower" ||
           op == "case_title" || op == "case_sentence" || op == "case_invert" ||
           op == "enc_strip_bom" || op == "enc_add_bom" || op == "enc_utf16_utf8" ||
           op == "format" || op == "fix_deprecated";
}

bool add(std::vector<Entry>& list, Entry entry) {
    if (entry.op.empty() || entry.label.empty() || !repeatable(entry.op)) return false;
    if (!std::isfinite(entry.ms) || entry.ms < 0.0) entry.ms = 0.0;
    if (entry.at.size() > 16) entry.at.resize(16);
    list.insert(list.begin(), std::move(entry));
    if (list.size() > kMaxEntries) list.resize(kMaxEntries);
    return true;
}

void clear(std::vector<Entry>& list) {
    list.clear();
}

std::string size_text(size_t bytes) {
    if (bytes < 1024) return std::to_string(bytes) + " B";
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    return buffer;
}

std::string delta_text(const Entry& entry) {
    if (entry.bytes_after == entry.bytes_before) return "same size";
    const bool grew = entry.bytes_after > entry.bytes_before;
    const size_t diff = grew ? entry.bytes_after - entry.bytes_before
                             : entry.bytes_before - entry.bytes_after;
    return std::string(grew ? "+" : "-") + size_text(diff);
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
    std::string out = entry.label + " · " + size_text(entry.bytes_before) + " -> " +
                      size_text(entry.bytes_after) + " (" + delta_text(entry) + ") · " +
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
        item.set("op", json::Value(entry.op));
        item.set("label", json::Value(entry.label));
        item.set("param", json::Value(entry.param));
        item.set("bytes_before", json::Value(static_cast<double>(entry.bytes_before)));
        item.set("bytes_after", json::Value(static_cast<double>(entry.bytes_after)));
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
        error = "history must be a json object";
        return false;
    }
    const auto* items = parsed->find("entries");
    if (!items || !items->is_array()) {
        error = "history list is missing";
        return false;
    }
    if (items->items().size() > kMaxEntries) {
        error = "too many history entries";
        return false;
    }
    std::vector<Entry> loaded;
    for (const auto& item : items->items()) {
        if (!item.is_object()) {
            error = "history entry must be an object";
            return false;
        }
        const auto* op = item.find("op");
        const auto* label = item.find("label");
        const auto* before = item.find("bytes_before");
        const auto* after = item.find("bytes_after");
        const auto* ms = item.find("ms");
        if (!op || !op->is_string() || !label || !label->is_string() || !before ||
            !before->is_number() || !after || !after->is_number() || !ms || !ms->is_number()) {
            error = "history entry is missing fields";
            return false;
        }
        Entry entry;
        entry.op = op->as_string();
        entry.label = label->as_string();
        if (!repeatable(entry.op)) {
            error = "unknown history operation: " + entry.op;
            return false;
        }
        const double b = before->as_number();
        const double a = after->as_number();
        const double d = ms->as_number();
        if (b < 0.0 || a < 0.0 || b > 1e12 || a > 1e12 || !std::isfinite(d) || d < 0.0) {
            error = "history entry has an out-of-range number";
            return false;
        }
        entry.bytes_before = static_cast<size_t>(b);
        entry.bytes_after = static_cast<size_t>(a);
        entry.ms = d;
        if (const auto* param = item.find("param"); param && param->is_string()) {
            entry.param = param->as_string();
        }
        if (const auto* at = item.find("at"); at && at->is_string()) {
            entry.at = at->as_string();
        }
        loaded.push_back(std::move(entry));
    }
    out = std::move(loaded);
    return true;
}

} // namespace cae::txn
