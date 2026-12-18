#include "common/scripthub.hpp"

#include "common/json.hpp"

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

std::string summary_line(const Entry& entry) {
    std::string line = entry.game.empty() ? std::string("universal") : entry.game;
    line += entry.keyless ? " \xc2\xb7 keyless" : " \xc2\xb7 key";
    line += entry.verified ? " \xc2\xb7 verified" : " \xc2\xb7 unverified";
    if (entry.patched) line += " \xc2\xb7 patched";
    line += " \xc2\xb7 " + std::to_string(entry.views) + " views";
    return line;
}

} // namespace cae::hub
