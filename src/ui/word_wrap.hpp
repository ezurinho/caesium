#pragma once

// Word wrap: the editor's wrap preference behind Ctrl+Alt+W. The flag is a
// profile toggle like focus mode — read from settings.json on load, written
// back on save. Header-only and free of windows.h / ImGui so the unit tests
// can drive the toggle and the settings round trip without a window or a GPU.

#include "common/json.hpp"

namespace cae::ui::wrap {

// The settings.json key the flag persists under.
inline constexpr const char* kSettingsKey = "word_wrap";

inline bool toggled(bool current) {
    return !current;
}

// Reads the persisted flag from a parsed settings object. An absent key keeps
// the default (off); a wrong-typed value is junk and keeps it too, the same
// way the other toggles treat a corrupt settings.json.
inline bool from_settings(const json::Value* value, bool fallback = false) {
    if (!value || !value->is_bool()) return fallback;
    return value->as_bool();
}

inline json::Value to_settings(bool enabled) {
    return json::Value(enabled);
}

} // namespace cae::ui::wrap
