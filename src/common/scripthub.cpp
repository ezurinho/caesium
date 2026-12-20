#include "common/scripthub.hpp"

#include "common/json.hpp"

#include <algorithm>
#include <cstdio>

namespace cae::hub {

namespace {

std::string text_of(const json::Value* value) {
    return value && value->is_string() ? value->as_string() : std::string();
}

std::string number_text(const json::Value* value) {
    if (!value) return {};
    if (value->is_string()) return value->as_string();
    if (value->is_number()) {
        char buffer[32];
        const double n = value->as_number();
        if (n == static_cast<double>(static_cast<long long>(n))) {
            std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(n));
        } else {
            std::snprintf(buffer, sizeof(buffer), "%.2f", n);
        }
        return buffer;
    }
    return {};
}

// Some APIs send true/false, others 1/0 or "yes". Anything truthy counts.
bool flag_of(const json::Value* value) {
    if (!value) return false;
    if (value->is_bool()) return value->as_bool();
    if (value->is_number()) return value->as_number() != 0.0;
    if (value->is_string()) {
        const std::string text = value->as_string();
        return !text.empty() && text != "0" && text != "false";
    }
    return false;
}

} // namespace

std::string url_encode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() * 2);
    for (const unsigned char ch : text) {
        const bool plain = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' ||
                           ch == '~';
        if (plain) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(hex[ch >> 4]);
            out.push_back(hex[ch & 0x0F]);
        }
    }
    return out;
}

std::string trending_url() { return "https://api.roscripts.io/v1/scripts/trending"; }

std::string roscripts_search_url(const std::string& query) {
    return "https://api.roscripts.io/v1/scripts/search?q=" + url_encode(query);
}

std::string scriptblox_search_url(const std::string& query) {
    return "https://scriptblox.com/api/script/search?page=1&q=" + url_encode(query);
}

std::string roscripts_detail_url(const std::string& id) {
    return "https://api.roscripts.io/v1/scripts/" + url_encode(id);
}

std::string parse_roscripts_loadstring(const std::string& body) {
    std::string error;
    const auto parsed = json::parse(body, error);
    if (!parsed || !parsed->is_object()) return {};
    const auto* result = parsed->find("result");
    if (!result || !result->is_object()) return {};
    const auto* script = result->find("script");
    if (!script || !script->is_object()) return {};
    return text_of(script->find("loadstring"));
}

std::vector<Entry> parse_roscripts(const std::string& body, std::string& error) {
    std::vector<Entry> entries;
    const auto parsed = json::parse(body, error);
    if (!parsed || !parsed->is_object()) {
        if (error.empty()) error = "roscripts: body is not a JSON object";
        return entries;
    }
    const auto* result = parsed->find("result");
    const auto* scripts = result && result->is_object() ? result->find("scripts") : nullptr;
    if (!scripts || !scripts->is_array()) {
        error = "roscripts: result.scripts is missing";
        return entries;
    }
    for (const auto& item : scripts->items()) {
        if (!item.is_object()) continue;
        Entry entry;
        entry.source = "roscripts";
        entry.id = text_of(item.find("id"));
        if (entry.id.empty()) entry.id = text_of(item.find("shortId"));
        entry.title = text_of(item.find("title"));
        if (entry.title.empty()) continue;
        const auto* game = item.find("game");
        entry.game = game && game->is_object() ? text_of(game->find("name")) : text_of(item.find("gameName"));
        entry.code = text_of(item.find("loadstring"));
        const std::string key = number_text(item.find("key"));
        entry.key = key;
        entry.keyless = !flag_of(item.find("key"));
        entry.verified = flag_of(item.find("verified"));
        entry.patched = flag_of(item.find("patched"));
        const std::string views = number_text(item.find("views"));
        try {
            entry.views = views.empty() ? 0 : std::stoi(views);
        } catch (...) {
            entry.views = 0;
        }
        entries.push_back(std::move(entry));
    }
    error.clear();
    return entries;
}

std::vector<Entry> parse_scriptblox(const std::string& body, std::string& error) {
    std::vector<Entry> entries;
    const auto parsed = json::parse(body, error);
    if (!parsed || !parsed->is_object()) {
        if (error.empty()) error = "scriptblox: body is not a JSON object";
        return entries;
    }
    const auto* result = parsed->find("result");
    const auto* scripts = result && result->is_object() ? result->find("scripts") : nullptr;
    if (!scripts || !scripts->is_array()) {
        error = "scriptblox: result.scripts is missing";
        return entries;
    }
    for (const auto& item : scripts->items()) {
        if (!item.is_object()) continue;
        Entry entry;
        entry.source = "scriptblox";
        entry.id = text_of(item.find("slug"));
        entry.title = text_of(item.find("title"));
        if (entry.title.empty()) continue;
        const auto* game = item.find("game");
        entry.game = game && game->is_object() ? text_of(game->find("name"))
                                               : text_of(item.find("gameName"));
        entry.code = text_of(item.find("script"));
        entry.verified = flag_of(item.find("verified"));
        entry.patched = flag_of(item.find("isPatched"));
        const bool keyless = flag_of(item.find("keyless"));
        const bool key = flag_of(item.find("key"));
        entry.keyless = keyless || !key;
        if (key) entry.key = "yes";
        const std::string views = number_text(item.find("views"));
        try {
            entry.views = views.empty() ? 0 : std::stoi(views);
        } catch (...) {
            entry.views = 0;
        }
        entries.push_back(std::move(entry));
    }
    error.clear();
    return entries;
}

bool is_keyless(const Entry& entry) { return entry.keyless; }

std::vector<Entry> filtered(const std::vector<Entry>& entries, bool only_keyless) {
    if (!only_keyless) return entries;
    std::vector<Entry> out;
    for (const auto& entry : entries) {
        if (entry.keyless) out.push_back(entry);
    }
    return out;
}

namespace {

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

} // namespace

bool matches(const Entry& entry, const std::string& query, const std::string& source,
             bool only_keyless) {
    if (only_keyless && !entry.keyless) return false;
    if (!source.empty() && entry.source != source) return false;
    const std::string needle = lower(query);
    if (needle.empty()) return true;
    const std::string haystack = lower(entry.title + "\n" + entry.game + "\n" + entry.source);
    return haystack.find(needle) != std::string::npos;
}

std::vector<Entry> filter_entries(const std::vector<Entry>& entries, const std::string& query,
                                  const std::string& source, bool only_keyless) {
    std::vector<Entry> out;
    for (const auto& entry : entries) {
        if (matches(entry, query, source, only_keyless)) out.push_back(entry);
    }
    return out;
}

std::string to_json(const std::vector<Entry>& entries) {
    json::Value root = json::Value::array();
    for (const auto& entry : entries) {
        json::Value item = json::Value::object();
        item["source"] = entry.source;
        item["id"] = entry.id;
        item["title"] = entry.title;
        item["game"] = entry.game;
        item["code"] = entry.code;
        item["key"] = entry.key;
        item["keyless"] = entry.keyless;
        item["verified"] = entry.verified;
        item["patched"] = entry.patched;
        item["views"] = static_cast<double>(entry.views);
        root.push_back(std::move(item));
    }
    return json::dump(root, true);
}

std::vector<Entry> import_json(const std::string& text, std::string& error) {
    std::vector<Entry> entries;
    error.clear();
    const auto parsed = json::parse(text, error);
    if (!parsed || !parsed->is_array()) {
        if (error.empty()) error = "saved list is not a JSON array";
        return entries;
    }
    for (const auto& item : parsed->items()) {
        if (!item.is_object()) continue;
        Entry entry;
        entry.source = text_of(item.find("source"));
        if (entry.source.empty()) entry.source = "saved";
        entry.id = text_of(item.find("id"));
        entry.title = text_of(item.find("title"));
        if (entry.title.empty()) continue;
        entry.game = text_of(item.find("game"));
        entry.code = text_of(item.find("code"));
        entry.key = text_of(item.find("key"));
        entry.keyless = flag_of(item.find("keyless"));
        entry.verified = flag_of(item.find("verified"));
        entry.patched = flag_of(item.find("patched"));
        const std::string views = number_text(item.find("views"));
        try {
            entry.views = views.empty() ? 0 : std::stoi(views);
        } catch (...) {
            entry.views = 0;
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::string summary_line(const Entry& entry) {
    std::string line = entry.game.empty() ? std::string("universal") : entry.game;
    line += entry.keyless ? " \xc2\xb7 keyless" : " \xc2\xb7 key";
    line += entry.verified ? " \xc2\xb7 verified" : " \xc2\xb7 unverified";
    if (entry.patched) line += " \xc2\xb7 patched";
    line += " \xc2\xb7 " + std::to_string(entry.views) + " views";
    return line;
}

std::string entry_key(const Entry& entry) {
    if (entry.id.empty()) return entry.source;
    return entry.source + ":" + entry.id;
}

bool is_favorite(const std::vector<std::string>& favorites, const Entry& entry) {
    const std::string key = entry_key(entry);
    for (const auto& item : favorites) {
        if (item == key) return true;
    }
    return false;
}

bool toggle_favorite(std::vector<std::string>& favorites, const Entry& entry) {
    const std::string key = entry_key(entry);
    for (auto it = favorites.begin(); it != favorites.end(); ++it) {
        if (*it == key) {
            favorites.erase(it);
            return false;
        }
    }
    favorites.push_back(key);
    return true;
}

void remember_recent(std::vector<std::string>& recent, const Entry& entry, size_t limit) {
    const std::string key = entry_key(entry);
    recent.erase(std::remove(recent.begin(), recent.end(), key), recent.end());
    recent.insert(recent.begin(), key);
    if (recent.size() > limit) recent.resize(limit);
}

bool matches_list(const Entry& entry, const std::string& query, const std::string& source,
                  bool only_keyless, bool favorites_only, bool recent_only,
                  const std::vector<std::string>& favorites,
                  const std::vector<std::string>& recent) {
    if (!matches(entry, query, source, only_keyless)) return false;
    const std::string key = entry_key(entry);
    if (favorites_only && !is_favorite(favorites, entry)) return false;
    if (recent_only) {
        bool seen = false;
        for (const auto& item : recent) {
            if (item == key) {
                seen = true;
                break;
            }
        }
        if (!seen) return false;
    }
    return true;
}

std::string meta_to_json(const std::vector<std::string>& favorites,
                         const std::vector<std::string>& recent, const RunCounts& runs) {
    json::Value root = json::Value::object();
    json::Value favs = json::Value::array();
    for (const auto& key : favorites) favs.push_back(json::Value(key));
    json::Value hist = json::Value::array();
    for (const auto& key : recent) hist.push_back(json::Value(key));
    root["favorites"] = std::move(favs);
    root["history"] = std::move(hist);
    json::Value run_json = json::Value::object();
    for (const auto& [key, count] : runs) {
        // A zero or absent count carries no information; keep the file lean.
        if (count > 0) run_json[key] = static_cast<double>(count);
    }
    root["runs"] = std::move(run_json);
    return json::dump(root, true);
}

void meta_from_json(const std::string& text, std::vector<std::string>& favorites,
                    std::vector<std::string>& recent, RunCounts& runs) {
    favorites.clear();
    recent.clear();
    runs.clear();
    std::string error;
    const auto parsed = json::parse(text, error);
    if (!parsed || !parsed->is_object()) return;
    const auto read_keys = [&](const char* field, std::vector<std::string>& out, size_t limit) {
        const auto* list = parsed->find(field);
        if (!list || !list->is_array()) return;
        for (const auto& item : list->items()) {
            if (!item.is_string()) continue;
            const std::string key = item.as_string();
            if (key.empty() || key.size() > 512) continue;
            if (std::find(out.begin(), out.end(), key) != out.end()) continue;
            if (out.size() >= limit) break;
            out.push_back(key);
        }
    };
    read_keys("favorites", favorites, 500);
    read_keys("history", recent, 20);
    const auto* run_json = parsed->find("runs");
    if (!run_json || !run_json->is_object()) return;
    for (const auto& [key, value] : run_json->fields()) {
        // Bounded like the rest of the file: junk keys and junk values are
        // skipped, not clamped, so a corrupted entry cannot pin memory.
        if (key.empty() || key.size() > 512) continue;
        if (!value.is_number()) continue;
        const double count = value.as_number();
        if (count < 0.0 || count > 1000000.0 || count != static_cast<double>(static_cast<long long>(count)))
            continue;
        runs[key] = static_cast<int>(count);
    }
}

int run_count(const RunCounts& runs, const Entry& entry) {
    const auto it = runs.find(entry_key(entry));
    return it == runs.end() ? 0 : it->second;
}

int bump_run(RunCounts& runs, const Entry& entry) { return ++runs[entry_key(entry)]; }

} // namespace cae::hub
