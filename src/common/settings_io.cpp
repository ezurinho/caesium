#include "common/settings_io.hpp"

#include "common/json.hpp"

#include <algorithm>

namespace cae::settings_io {

bool valid_theme(const std::string& id) {
    return id == "caesium" || id == "carbon" || id == "midnight" || id == "rgb" || id == "light";
}

int clamp_font_size(int value) { return std::clamp(value, kMinFontSize, kMaxFontSize); }

int step_font_size(int current, int delta) { return clamp_font_size(clamp_font_size(current) + delta); }

std::string to_json(const Snapshot& snapshot) {
    json::Value root = json::Value::object();
    root.set("theme", json::Value(snapshot.theme));
    root.set("follow", json::Value(snapshot.follow));
    root.set("console_height", json::Value(snapshot.console_height));
    root.set("font_size", json::Value(static_cast<double>(clamp_font_size(snapshot.font_size))));
    root.set("autoexec", json::Value(snapshot.autoexec));
    root.set("reduce_motion", json::Value(snapshot.reduce_motion));
    root.set("auto_save", json::Value(snapshot.auto_save));
    return json::dump(root);
}

bool from_json(const std::string& text, Snapshot& out, std::string& error) {
    error.clear();
    std::string parse_error;
    const auto parsed = json::parse(text, parse_error);
    if (!parsed) {
        error = "not valid json";
        return false;
    }
    if (!parsed->is_object()) {
        error = "settings must be a json object";
        return false;
    }
    Snapshot result;
    const auto* theme = parsed->find("theme");
    if (!theme || !theme->is_string()) {
        error = "theme is missing";
        return false;
    }
    if (!valid_theme(theme->as_string())) {
        error = "unknown theme: " + theme->as_string();
        return false;
    }
    result.theme = theme->as_string();

    const auto* follow = parsed->find("follow");
    if (!follow || !follow->is_bool()) {
        error = "follow is missing";
        return false;
    }
    result.follow = follow->as_bool();

    const auto* height = parsed->find("console_height");
    if (!height || !height->is_number()) {
        error = "console_height is missing";
        return false;
    }
    if (height->as_number() < kMinConsoleHeight || height->as_number() > kMaxConsoleHeight) {
        error = "console_height is out of range";
        return false;
    }
    result.console_height = height->as_number();

    const auto* font = parsed->find("font_size");
    if (!font || !font->is_number()) {
        error = "font_size is missing";
        return false;
    }
    const double font_value = font->as_number();
    if (font_value != static_cast<double>(static_cast<int>(font_value)) || font_value < kMinFontSize ||
        font_value > kMaxFontSize) {
        error = "font_size must be an integer from 12 to 28";
        return false;
    }
    result.font_size = static_cast<int>(font_value);

    const auto* autoexec = parsed->find("autoexec");
    if (!autoexec || !autoexec->is_bool()) {
        error = "autoexec is missing";
        return false;
    }
    result.autoexec = autoexec->as_bool();

    // Optional so older exports still import; a wrongly typed value is refused.
    if (const auto* motion = parsed->find("reduce_motion")) {
        if (!motion->is_bool()) {
            error = "reduce_motion must be true or false";
            return false;
        }
        result.reduce_motion = motion->as_bool();
    }

    // Optional so older exports still import; a wrongly typed value is refused.
    if (const auto* auto_save = parsed->find("auto_save")) {
        if (!auto_save->is_bool()) {
            error = "auto_save must be true or false";
            return false;
        }
        result.auto_save = auto_save->as_bool();
    }

    out = result;
    return true;
}

} // namespace cae::settings_io
