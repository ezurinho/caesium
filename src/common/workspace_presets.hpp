#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::presets {

constexpr size_t kMaxPresets = 16;
constexpr size_t kMaxTabs = 24;
constexpr size_t kMaxNameLength = 32;

// A named workspace snapshot: theme, zoom, console height, autoexec flag and
// the saved tab paths with the active one. Scratch tabs have no path and are
// not part of a preset.
struct Preset {
    std::string name;
    std::string theme = "carbon";
    bool follow = true;
    double console_height = 210.0;
    int font_size = 16;
    bool autoexec = false;
    std::vector<std::string> tabs;
    int active = 0;
};

// Lowercase, trims and collapses spaces; keeps letters, digits, space, - and _.
std::string sanitize_name(const std::string& input);
bool valid_name(const std::string& name);

const Preset* find(const std::vector<Preset>& list, const std::string& name);

// Replaces a preset with the same name (case-insensitive) or appends one.
// Fails when the name is empty, the fields are out of range or the list is full.
bool upsert(std::vector<Preset>& list, Preset preset, std::string& error);
bool remove(std::vector<Preset>& list, const std::string& name);

std::string to_json(const std::vector<Preset>& list);
bool from_json(const std::string& text, std::vector<Preset>& out, std::string& error);

} // namespace cae::presets
