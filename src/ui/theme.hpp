#pragma once

#include "ui/fonts.hpp"

#include <windows.h>

#include <array>
#include <string>
#include <vector>

#include <TextEditor.h>
#include <imgui.h>

namespace cae::ui {

enum class ThemeField {
    Background,
    Surface,
    SurfaceRaised,
    SurfaceHover,
    Border,
    BorderStrong,
    Text,
    TextDim,
    TextFaint,
    Accent,
    AccentHover,
    AccentText,
    Button,
    ButtonHover,
    ButtonActive,
    Selection,
    Success,
    Warning,
    Danger,
};

struct Theme {
    std::string id;
    std::string name;
    bool dark = true;
    std::array<ImU32, static_cast<size_t>(ThemeField::Danger) + 1> colors{};
    TextEditor::Palette syntax{};

    ImU32 color(ThemeField field) const { return colors[static_cast<size_t>(field)]; }
};

const std::vector<Theme>& themes();
int theme_index_for(const std::string& id, int fallback);
const Theme& theme_at(int index);

// Accent presets: fixed hues that recolour the active theme's accent fields.
// The panel shows them as swatches; the choice is saved in settings.json.
struct AccentPreset {
    const char* id;
    const char* name;
    float hue;
};
const std::vector<AccentPreset>& accent_presets();
int accent_preset_find(const std::string& id);

// Copies base with accent colours derived from the hue in degrees (0..360).
// The "rgb" theme also tints its surfaces with the hue; other themes keep
// their surfaces and only the accent fields move.
Theme theme_with_hue(const Theme& base, float hue);
int theme_find(const std::string& id);

// Applies the ImGui colours and metrics. The window is only used for the
// DWM title bar hint, which is best effort.
void apply_theme(const Theme& theme, HWND window);

TextEditor::Palette editor_palette(const Theme& theme);
void apply_editor_palette(TextEditor& editor, const Theme& theme);

} // namespace cae::ui
