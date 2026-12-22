#pragma once

// Clipboard settings export/import: the effective settings behind the gear as
// one validated JSON payload. "copy settings" serialises the modal's live
// state to the clipboard; "paste settings" parses and validates the clipboard
// text and only then touches a single field — invalid JSON, a wrong format
// marker or an out-of-range value leaves the workspace untouched. Header-only
// and free of windows.h / ImGui so the unit tests can drive the round trip
// and the garbage rejection without a window or a GPU.

#include "common/json.hpp"
#include "common/settings_io.hpp"

#include <string>

namespace cae::ui::fx {

// One payload version bump per layout change; paste refuses anything else so
// an older or newer build's clipboard text never half-applies.
inline constexpr int kSettingsTransferVersion = 1;
inline constexpr const char* kSettingsTransferFormat = "caesium-settings";

// Everything the settings modal shows, in the modal's own terms: the mode as
// the "simple"/"advanced" string, opacities as the 0..1 alphas, the console
// height in pixels and the format indent as the literal 2 or 4.
struct EffectiveSettings {
    std::string theme = "carbon";
    std::string mode = "simple";
    bool reduce_motion = false;
    bool follow = true;
    bool filter_print = true;
    bool filter_warn = true;
    bool filter_error = true;
    bool filter_app = true;
    double console_height = 210.0;
    int font_size = settings_io::kDefaultFontSize;
    double window_opacity = 1.0;
    double overlay_opacity = 1.0;
    bool format_on_save = false;
    int format_indent = 4;
    bool autosave = false;
    bool auto_save = true;
    bool auto_attach = true;
    bool autoexec = false;
};

inline std::string settings_transfer_to_json(const EffectiveSettings& settings) {
    json::Value root = json::Value::object();
    root.set("format", json::Value(kSettingsTransferFormat));
    root.set("version", json::Value(kSettingsTransferVersion));
    root.set("theme", json::Value(settings.theme));
    root.set("mode", json::Value(settings.mode));
    root.set("reduce_motion", json::Value(settings.reduce_motion));
    root.set("follow", json::Value(settings.follow));
    root.set("filter_print", json::Value(settings.filter_print));
    root.set("filter_warn", json::Value(settings.filter_warn));
    root.set("filter_error", json::Value(settings.filter_error));
    root.set("filter_app", json::Value(settings.filter_app));
    root.set("console_height", json::Value(settings.console_height));
    root.set("font_size",
             json::Value(static_cast<double>(settings_io::clamp_font_size(settings.font_size))));
    root.set("window_opacity", json::Value(settings.window_opacity));
    root.set("overlay_opacity", json::Value(settings.overlay_opacity));
    root.set("format_on_save", json::Value(settings.format_on_save));
    root.set("format_indent", json::Value(static_cast<double>(settings.format_indent)));
    root.set("autosave", json::Value(settings.autosave));
    root.set("auto_save", json::Value(settings.auto_save));
    root.set("auto_attach", json::Value(settings.auto_attach));
    root.set("autoexec", json::Value(settings.autoexec));
    return json::dump(root);
}

// Parses clipboard text strictly: the payload marker and version must match,
// every field must be present with the right type and range, the theme must
// be a known skin. Returns false and fills `error` otherwise; `out` is then
// untouched, so the caller can never half-apply a bad paste.
inline bool settings_transfer_from_json(const std::string& text, EffectiveSettings& out,
                                        std::string& error) {
    error.clear();
    std::string parse_error;
    const auto parsed = json::parse(text, parse_error);
    if (!parsed) {
        error = "clipboard text is not valid json";
        return false;
    }
    if (!parsed->is_object()) {
        error = "settings payload must be a json object";
        return false;
    }
    const auto* format = parsed->find("format");
    if (!format || !format->is_string() || format->as_string() != kSettingsTransferFormat) {
        error = "not a caesium settings payload";
        return false;
    }
    const auto* version = parsed->find("version");
    if (!version || !version->is_number() ||
        static_cast<int>(version->as_number()) != kSettingsTransferVersion) {
        error = "settings payload version mismatch";
        return false;
    }

    EffectiveSettings result;

    const auto* theme = parsed->find("theme");
    if (!theme || !theme->is_string()) {
        error = "theme is missing";
        return false;
    }
    if (!settings_io::valid_theme(theme->as_string())) {
        error = "unknown theme: " + theme->as_string();
        return false;
    }
    result.theme = theme->as_string();

    const auto* mode = parsed->find("mode");
    if (!mode || !mode->is_string() ||
        (mode->as_string() != "simple" && mode->as_string() != "advanced")) {
        error = "mode must be simple or advanced";
        return false;
    }
    result.mode = mode->as_string();

    const auto read_bool = [&parsed, &error](const char* key, bool& into) {
        const auto* value = parsed->find(key);
        if (!value || !value->is_bool()) {
            error = std::string(key) + " must be true or false";
            return false;
        }
        into = value->as_bool();
        return true;
    };
    if (!read_bool("reduce_motion", result.reduce_motion) || !read_bool("follow", result.follow) ||
        !read_bool("filter_print", result.filter_print) ||
        !read_bool("filter_warn", result.filter_warn) ||
        !read_bool("filter_error", result.filter_error) ||
        !read_bool("filter_app", result.filter_app) ||
        !read_bool("format_on_save", result.format_on_save) ||
        !read_bool("autosave", result.autosave) || !read_bool("auto_save", result.auto_save) ||
        !read_bool("auto_attach", result.auto_attach) ||
        !read_bool("autoexec", result.autoexec)) {
        return false;
    }

    const auto* height = parsed->find("console_height");
    if (!height || !height->is_number() || height->as_number() < settings_io::kMinConsoleHeight ||
        height->as_number() > settings_io::kMaxConsoleHeight) {
        error = "console_height must be a number from 96 to 520";
        return false;
    }
    result.console_height = height->as_number();

    const auto* font = parsed->find("font_size");
    if (!font || !font->is_number()) {
        error = "font_size is missing";
        return false;
    }
    const double font_value = font->as_number();
    if (font_value != static_cast<double>(static_cast<int>(font_value)) ||
        font_value < settings_io::kMinFontSize || font_value > settings_io::kMaxFontSize) {
        error = "font_size must be an integer from 12 to 28";
        return false;
    }
    result.font_size = static_cast<int>(font_value);

    const auto* window = parsed->find("window_opacity");
    if (!window || !window->is_number() || window->as_number() < 0.55 ||
        window->as_number() > 1.0) {
        error = "window_opacity must be a number from 0.55 to 1";
        return false;
    }
    result.window_opacity = window->as_number();

    const auto* overlay = parsed->find("overlay_opacity");
    if (!overlay || !overlay->is_number() || overlay->as_number() < 0.50 ||
        overlay->as_number() > 1.0) {
        error = "overlay_opacity must be a number from 0.5 to 1";
        return false;
    }
    result.overlay_opacity = overlay->as_number();

    const auto* indent = parsed->find("format_indent");
    if (!indent || !indent->is_number() ||
        (static_cast<int>(indent->as_number()) != 2 &&
         static_cast<int>(indent->as_number()) != 4)) {
        error = "format_indent must be 2 or 4";
        return false;
    }
    result.format_indent = static_cast<int>(indent->as_number());

    out = result;
    return true;
}

} // namespace cae::ui::fx
