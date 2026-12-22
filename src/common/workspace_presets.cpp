#include "common/workspace_presets.hpp"

#include "common/json.hpp"
#include "common/settings_io.hpp"

#include <algorithm>
#include <cctype>

namespace cae::presets {

namespace {

std::string lower(const std::string& text) {
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

bool valid_preset(const Preset& preset, std::string& error) {
    if (!valid_name(preset.name)) {
        error = "preset name is empty or has unsupported characters";
        return false;
    }
    if (!settings_io::valid_theme(preset.theme)) {
        error = "unknown theme: " + preset.theme;
        return false;
    }
    if (preset.console_height < settings_io::kMinConsoleHeight ||
        preset.console_height > settings_io::kMaxConsoleHeight) {
        error = "console_height is out of range";
        return false;
    }
    if (preset.font_size < settings_io::kMinFontSize || preset.font_size > settings_io::kMaxFontSize) {
        error = "font_size is out of range";
        return false;
    }
    if (preset.tabs.size() > kMaxTabs) {
        error = "too many tabs in preset";
        return false;
    }
    if (preset.tabs.empty()) {
        if (preset.active != 0) {
            error = "active tab is out of range";
            return false;
        }
    } else if (preset.active < 0 || preset.active >= static_cast<int>(preset.tabs.size())) {
        error = "active tab is out of range";
        return false;
    }
    return true;
}

} // namespace

std::string sanitize_name(const std::string& input) {
    std::string out;
    bool pending_space = false;
    for (const unsigned char ch : input) {
        if (std::isspace(ch)) {
            if (!out.empty()) pending_space = true;
            continue;
        }
        const bool allowed = std::isalnum(ch) || ch == '-' || ch == '_';
        if (!allowed) continue;
        if (pending_space && out.size() + 1 < kMaxNameLength) out.push_back(' ');
        pending_space = false;
        if (out.size() >= kMaxNameLength) break;
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

bool valid_name(const std::string& name) {
    if (name.empty() || name.size() > kMaxNameLength) return false;
    for (const unsigned char ch : name) {
        if (!(std::isalnum(ch) || ch == ' ' || ch == '-' || ch == '_')) return false;
    }
    return true;
}

const Preset* find(const std::vector<Preset>& list, const std::string& name) {
    const std::string wanted = lower(sanitize_name(name));
    for (const auto& preset : list) {
        if (lower(preset.name) == wanted) return &preset;
    }
    return nullptr;
}

bool upsert(std::vector<Preset>& list, Preset preset, std::string& error) {
    error.clear();
    preset.name = sanitize_name(preset.name);
    if (preset.tabs.empty()) {
        preset.active = 0;
    } else {
        preset.active = std::clamp(preset.active, 0, static_cast<int>(preset.tabs.size()) - 1);
    }
    if (!valid_preset(preset, error)) return false;
    for (auto& existing : list) {
        if (lower(existing.name) == lower(preset.name)) {
            existing = std::move(preset);
            return true;
        }
    }
    if (list.size() >= kMaxPresets) {
        error = "preset list is full";
        return false;
    }
    list.push_back(std::move(preset));
    return true;
}

bool remove(std::vector<Preset>& list, const std::string& name) {
    const std::string wanted = lower(sanitize_name(name));
    const auto it = std::find_if(list.begin(), list.end(), [&](const Preset& preset) {
        return lower(preset.name) == wanted;
    });
    if (it == list.end()) return false;
    list.erase(it);
    return true;
}

std::string to_json(const std::vector<Preset>& list) {
    json::Value root = json::Value::object();
    root.set("version", json::Value(1));
    json::Value items = json::Value::array();
    for (const auto& preset : list) {
        json::Value item = json::Value::object();
        item.set("name", json::Value(preset.name));
        item.set("theme", json::Value(preset.theme));
        item.set("follow", json::Value(preset.follow));
        item.set("console_height", json::Value(preset.console_height));
        item.set("font_size", json::Value(preset.font_size));
        item.set("autoexec", json::Value(preset.autoexec));
        json::Value tabs = json::Value::array();
        for (const auto& path : preset.tabs) tabs.push_back(json::Value(path));
        item.set("tabs", std::move(tabs));
        item.set("active", json::Value(preset.active));
        items.push_back(std::move(item));
    }
    root.set("presets", std::move(items));
    return json::dump(root, true);
}

bool from_json(const std::string& text, std::vector<Preset>& out, std::string& error) {
    error.clear();
    std::string parse_error;
    const auto parsed = json::parse(text, parse_error);
    if (!parsed) {
        error = "not valid json";
        return false;
    }
    if (!parsed->is_object()) {
        error = "presets must be a json object";
        return false;
    }
    const auto* items = parsed->find("presets");
    if (!items || !items->is_array()) {
        error = "presets list is missing";
        return false;
    }
    std::vector<Preset> loaded;
    for (const auto& item : items->items()) {
        if (!item.is_object()) {
            error = "preset entry must be an object";
            return false;
        }
        Preset preset;
        const auto* name = item.find("name");
        const auto* theme = item.find("theme");
        const auto* follow = item.find("follow");
        const auto* height = item.find("console_height");
        const auto* font = item.find("font_size");
        const auto* autoexec = item.find("autoexec");
        if (!name || !name->is_string() || !theme || !theme->is_string() || !follow ||
            !follow->is_bool() || !height || !height->is_number() || !font || !font->is_number() ||
            !autoexec || !autoexec->is_bool()) {
            error = "preset entry is missing fields";
            return false;
        }
        preset.name = name->as_string();
        preset.theme = theme->as_string();
        preset.follow = follow->as_bool();
        preset.console_height = height->as_number();
        const double font_value = font->as_number();
        if (font_value != static_cast<double>(static_cast<int>(font_value))) {
            error = "font_size must be an integer";
            return false;
        }
        preset.font_size = static_cast<int>(font_value);
        preset.autoexec = autoexec->as_bool();
        if (const auto* tabs = item.find("tabs"); tabs && tabs->is_array()) {
            for (const auto& path : tabs->items()) {
                if (!path.is_string() || path.as_string().empty()) {
                    error = "preset tab path must be a non-empty string";
                    return false;
                }
                preset.tabs.push_back(path.as_string());
            }
        }
        if (const auto* active = item.find("active"); active && active->is_number()) {
            preset.active = static_cast<int>(active->as_number());
        }
        std::string preset_error;
        if (!valid_preset(preset, preset_error)) {
            error = preset_error;
            return false;
        }
        if (loaded.size() >= kMaxPresets) {
            error = "too many presets";
            return false;
        }
        if (find(loaded, preset.name) != nullptr) {
            error = "duplicate preset name: " + preset.name;
            return false;
        }
        loaded.push_back(std::move(preset));
    }
    out = std::move(loaded);
    return true;
}

} // namespace cae::presets
