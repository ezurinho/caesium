#include "ui/theme.hpp"

#include "common/color.hpp"

#include <dwmapi.h>

#include <cstdint>

namespace cae::ui {

namespace {

constexpr ImU32 rgb(uint32_t value, uint32_t alpha = 255) {
    return IM_COL32((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF, alpha);
}

Theme make_theme(std::string id, std::string name, bool dark, uint32_t background,
                 uint32_t surface, uint32_t raised, uint32_t hover, uint32_t border,
                 uint32_t border_strong, uint32_t text, uint32_t text_dim, uint32_t text_faint,
                 uint32_t accent, uint32_t accent_hover, uint32_t accent_text, uint32_t button,
                 uint32_t button_hover, uint32_t button_active, uint32_t selection,
                 uint32_t success, uint32_t warning, uint32_t danger, const TextEditor::Palette& syntax) {
    Theme theme;
    theme.id = std::move(id);
    theme.name = std::move(name);
    theme.dark = dark;
    theme.colors = {rgb(background), rgb(surface),    rgb(raised),        rgb(hover),
                    rgb(border),     rgb(border_strong), rgb(text),      rgb(text_dim),
                    rgb(text_faint), rgb(accent),     rgb(accent_hover),  rgb(accent_text),
                    rgb(button),     rgb(button_hover), rgb(button_active), rgb(selection),
                    rgb(success),    rgb(warning),    rgb(danger)};
    theme.syntax = syntax;
    return theme;
}

TextEditor::Palette base_palette(ImU32 keyword, ImU32 number,
                                 ImU32 string, ImU32 punct,
                                 ImU32 comment, ImU32 cursor,
                                 ImU32 selection, ImU32 line,
                                 ImU32 edge) {
    auto palette = TextEditor::GetDarkPalette();
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Keyword)] = keyword;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Number)] = number;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::String)] = string;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::CharLiteral)] = string;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Punctuation)] = punct;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Comment)] = comment;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::MultiLineComment)] = comment;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Cursor)] = cursor;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::Selection)] = selection;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::LineNumber)] = line;
    palette[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineEdge)] = edge;
    return palette;
}

std::vector<Theme> build_themes() {
    std::vector<Theme> list;

    {
        auto syntax = base_palette(rgb(0xC792EA), rgb(0xF5C06A), rgb(0x9ECE6A), rgb(0x9AA0B5),
                                   rgb(0x5C5C7E), rgb(0x8B7BFF), rgb(0x35306A), rgb(0x454560),
                                   rgb(0x2A2A40));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xE6E6F0);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xE6E6F0);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x82AAFF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x82AAFF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x0B0B12);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x161624, 90);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFF6B7D);
        // Bookmarked lines are tinted with the accent, not an opaque bar.
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x8B7BFF, 46);
        list.push_back(make_theme("caesium", "caesium", true, 0x0B0B12, 0x10101A, 0x161624,
                                  0x1C1C2C, 0x232338, 0x2F2F47, 0xE6E6F0, 0x9A9AB0, 0x5F5F78,
                                  0x8B7BFF, 0xA393FF, 0x0B0B12, 0x7F6DF2, 0x9282FF, 0x6A58D8,
                                  0x3B3670, 0x5DD39E, 0xF0C060, 0xFF6B7D, syntax));
    }
    {
        auto syntax = base_palette(rgb(0xFF8A7E), rgb(0xF2C05C), rgb(0x93E0A6), rgb(0xA7BCC8),
                                   rgb(0x5A7484), rgb(0x3BE8C8), rgb(0x1E4A52), rgb(0x516A7A),
                                   rgb(0x1F2C37));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xE9F2F6);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xE9F2F6);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x7BD9EA);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x7BD9EA);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x070B10);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x0F1A24, 150);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::LineNumber)] = rgb(0x4C6274);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineEdge)] = rgb(0x14212C);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFF6F84);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x3BE8C8, 42);
        // Ink black-blue with an electric mint accent. The house default:
        // three surface steps, one strong hairline, accent only on live things.
        list.push_back(make_theme("carbon", "carbon", true, 0x070B10, 0x0B1118, 0x111A23,
                                  0x17232E, 0x1B2835, 0x2A3D4F, 0xF0F6F8, 0x9DB0BC, 0x5F7687,
                                  0x3BE8C8, 0x6FF5DD, 0x03130F, 0x132029, 0x1B2E39, 0x223A48,
                                  0x1D4E55, 0x56DDA4, 0xF5C25A, 0xFF6F84, syntax));
    }
    {
        auto syntax = base_palette(rgb(0x7CB7FF), rgb(0xFFD479), rgb(0x9ECE6A), rgb(0x7F93B5),
                                   rgb(0x4E6288), rgb(0x4DA3FF), rgb(0x1D3A5C), rgb(0x4D6485),
                                   rgb(0x22344E));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xDBE7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xDBE7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x7CB7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x7CB7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x080C14);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x111A2C, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFF6B7D);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x4DA3FF, 44);
        list.push_back(make_theme("midnight", "midnight", true, 0x080C14, 0x0C1220, 0x111A2C,
                                  0x162238, 0x1B2940, 0x273A58, 0xDBE7FF, 0x8AA0C4, 0x4D6485,
                                  0x4DA3FF, 0x72B7FF, 0x06101C, 0x173A5E, 0x1E4A76, 0x10293F,
                                  0x1D3A5C, 0x5DD39E, 0xFFD479, 0xFF6B7D, syntax));
    }
    {
        // Animated accent theme: hue is applied per frame by theme_with_hue.
        auto syntax = base_palette(rgb(0x7CB7FF), rgb(0xFFD479), rgb(0x9ECE6A), rgb(0x7F93B5),
                                   rgb(0x4E6288), rgb(0x4DA3FF), rgb(0x1D3A5C), rgb(0x4D6485),
                                   rgb(0x22344E));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xDBE7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xDBE7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x7CB7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x7CB7FF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x080C14);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x111A2C, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFF6B7D);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x4DB8FF, 44);
        list.push_back(make_theme("rgb", "rgb", true, 0x0A0C12, 0x0E121B, 0x141926,
                                  0x1A2131, 0x1F2940, 0x2A3752, 0xE4ECFF, 0x8FA0C0, 0x4D5F80,
                                  0x4DB8FF, 0x72C8FF, 0x06101C, 0x16324E, 0x1B3E60, 0x10263C,
                                  0x1D3A5C, 0x5DD39E, 0xFFD479, 0xFF6B7D, syntax));
    }
    {
        auto syntax = base_palette(rgb(0x7A3EC4), rgb(0xA35A00), rgb(0x2E7D32), rgb(0x6E6E80),
                                   rgb(0x8A8A9A), rgb(0x6B57E0), rgb(0xCFC8FF), rgb(0xA0A0B0),
                                   rgb(0xD0D0DC));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0x1C1C26);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0x1C1C26);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x1F6FBF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x1F6FBF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0xFFFFFF);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0xECECF4);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xD64550);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x6B57E0, 40);
        list.push_back(make_theme("light", "daylight", false, 0xF4F4F7, 0xFFFFFF, 0xECECF2,
                                  0xE2E2EA, 0xD8D8E2, 0xC2C2D0, 0x1C1C26, 0x5C5C70, 0x9A9AAC,
                                  0x6B57E0, 0x7D6BF0, 0xFFFFFF, 0xE4E0FF, 0xD8D2FF, 0xCDC5FF,
                                  0xCFC8FF, 0x1F9D63, 0xB07A10, 0xD64550, syntax));
    }

    // Named color themes requested for the workspace: Catppuccin Mocha, Tokyo
    // Night, Gruvbox (dark) and Sakura Drift. Offsets follow the same field order
    // as the built-in skins above.
    {
        auto syntax = base_palette(rgb(0xCBA6F7), rgb(0xF9E2AF), rgb(0xA6E3A1), rgb(0x9399B2),
                                   rgb(0x6C7086), rgb(0x89B4FA), rgb(0x45475A), rgb(0x6C7086),
                                   rgb(0x313244));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xCDD6F4);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xCDD6F4);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x89B4FA);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x89B4FA);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x1E1E2E);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x313244, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xF38BA8);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0xCBA6F7, 40);
        list.push_back(make_theme("catppuccin", "catppuccin mocha", true, 0x1E1E2E, 0x282A3A, 0x313244,
                                  0x45475A, 0x45475A, 0x585B70, 0xCDD6F4, 0xA6ADC8, 0x6C7086,
                                  0xCBA6F7, 0xDAB9FF, 0x1E1E2E, 0x89B4FA, 0xB4BEFE, 0x6C8EE0,
                                  0x45475A, 0xA6E3A1, 0xF9E2AF, 0xF38BA8, syntax));
    }
    {
        auto syntax = base_palette(rgb(0xBB9AF7), rgb(0xE0AF68), rgb(0x9ECE6A), rgb(0x7388B8),
                                   rgb(0x565F89), rgb(0x7AA2F7), rgb(0x283457), rgb(0x565F89),
                                   rgb(0x24283B));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xC0CAF5);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xC0CAF5);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x7AA2F7);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x7AA2F7);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x1A1B26);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x24283B, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xF7768E);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0x7AA2F7, 40);
        list.push_back(make_theme("tokyo", "tokyo night", true, 0x1A1B26, 0x1F2335, 0x24283B,
                                  0x292E42, 0x292E42, 0x3B4261, 0xC0CAF5, 0x9AA5CE, 0x565F89,
                                  0x7AA2F7, 0x89B4FF, 0x1A1B26, 0x2AC3DE, 0x4AD8F0, 0x1A9FB8,
                                  0x283457, 0x9ECE6A, 0xE0AF68, 0xF7768E, syntax));
    }
    {
        auto syntax = base_palette(rgb(0xD3869B), rgb(0xFABD2F), rgb(0xB8BB26), rgb(0xA89984),
                                   rgb(0x928374), rgb(0x83A598), rgb(0x504945), rgb(0x928374),
                                   rgb(0x3C3836));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xEBDBB2);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xEBDBB2);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0x83A598);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0x83A598);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x282828);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x3C3836, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFB4934);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0xFABD2F, 40);
        list.push_back(make_theme("gruvbox", "gruvbox", true, 0x282828, 0x32302F, 0x3C3836,
                                  0x504945, 0x504945, 0x665C54, 0xEBDBB2, 0xA89984, 0x928374,
                                  0xFABD2F, 0xFFD866, 0x282828, 0xFE8019, 0xFF9B3D, 0xD86A10,
                                  0x504945, 0xB8BB26, 0xFABD2F, 0xFB4934, syntax));
    }
    {
        auto syntax = base_palette(rgb(0xF472B6), rgb(0xFCD34D), rgb(0x86EFAC), rgb(0xB9A3B2),
                                   rgb(0x8A7684), rgb(0xF9A8D4), rgb(0x4A2F43), rgb(0x8A7684),
                                   rgb(0x2E242D));
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Default)] = rgb(0xF2E6EE);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Identifier)] = rgb(0xF2E6EE);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = rgb(0xF9A8D4);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = rgb(0xF9A8D4);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Background)] = rgb(0x1A1419);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::CurrentLineFill)] = rgb(0x2E242D, 110);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::ErrorMarker)] = rgb(0xFB7185);
        syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = rgb(0xF472B6, 40);
        list.push_back(make_theme("sakura", "sakura drift", true, 0x1A1419, 0x241C23, 0x2E242D,
                                  0x3A2E39, 0x3A2E39, 0x4E3F4C, 0xF2E6EE, 0xB9A3B2, 0x8A7684,
                                  0xF472B6, 0xFF8FC8, 0x1A1419, 0xF9A8D4, 0xFBCFE8, 0xDB5F9B,
                                  0x4A2F43, 0x86EFAC, 0xFCD34D, 0xFB7185, syntax));
    }

    return list;
}

} // namespace

const std::vector<Theme>& themes() {
    static const std::vector<Theme> list = build_themes();
    return list;
}

const std::vector<AccentPreset>& accent_presets() {
    static const std::vector<AccentPreset> list = {
        {"mint", "mint", 158.0f},   {"violet", "violet", 255.0f}, {"amber", "amber", 38.0f},
        {"rose", "rose", 338.0f},   {"cyan", "cyan", 190.0f},    {"lime", "lime", 92.0f},
        {"magenta", "magenta", 300.0f}, {"steel", "steel", 215.0f},
    };
    return list;
}

int accent_preset_find(const std::string& id) {
    const auto& list = accent_presets();
    for (size_t i = 0; i < list.size(); ++i) {
        if (id == list[i].id) return static_cast<int>(i);
    }
    return -1;
}

int theme_find(const std::string& id) {
    const auto& list = themes();
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

int theme_index_for(const std::string& id, int fallback) {
    const int found = theme_find(id);
    if (found >= 0) return found;
    const int count = static_cast<int>(themes().size());
    if (fallback < 0 || fallback >= count) return 0;
    return fallback;
}

const Theme& theme_at(int index) {
    const auto& list = themes();
    if (index < 0 || index >= static_cast<int>(list.size())) return list[0];
    return list[static_cast<size_t>(index)];
}

namespace {
ImU32 packed_hsl(float hue, float saturation, float lightness, uint32_t alpha = 255) {
    const uint32_t value = cae::hsl_to_rgb(hue, saturation, lightness);
    return IM_COL32((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF, alpha);
}
} // namespace

Theme theme_with_hue(const Theme& base, float hue) {
    Theme theme = base;
    // The rgb theme is built around a moving hue, so its surfaces follow too;
    // the other themes keep their surfaces and recolour only the accent set.
    const bool full = base.id == "rgb";
    theme.colors[static_cast<size_t>(ThemeField::Accent)] = packed_hsl(hue, 0.82f, 0.64f);
    theme.colors[static_cast<size_t>(ThemeField::AccentHover)] = packed_hsl(hue + 18.0f, 0.9f, 0.72f);
    theme.colors[static_cast<size_t>(ThemeField::Button)] = packed_hsl(hue, 0.38f, 0.22f);
    theme.colors[static_cast<size_t>(ThemeField::ButtonHover)] = packed_hsl(hue + 10.0f, 0.48f, 0.28f);
    theme.colors[static_cast<size_t>(ThemeField::ButtonActive)] = packed_hsl(hue - 12.0f, 0.42f, 0.18f);
    theme.colors[static_cast<size_t>(ThemeField::Selection)] = packed_hsl(hue, 0.45f, 0.34f);
    theme.colors[static_cast<size_t>(ThemeField::BorderStrong)] = packed_hsl(hue, 0.35f, 0.36f);
    theme.colors[static_cast<size_t>(ThemeField::Border)] = packed_hsl(hue, 0.22f, 0.24f);
    if (full) {
        theme.colors[static_cast<size_t>(ThemeField::SurfaceRaised)] = packed_hsl(hue, 0.20f, 0.14f);
        theme.colors[static_cast<size_t>(ThemeField::SurfaceHover)] = packed_hsl(hue, 0.24f, 0.18f);
    }
    theme.colors[static_cast<size_t>(ThemeField::AccentText)] = packed_hsl(hue, 0.55f, 0.08f);
    // The editor's identifiers and bookmarked lines tint with the accent too.
    theme.syntax[static_cast<size_t>(TextEditor::PaletteIndex::KnownIdentifier)] = packed_hsl(hue, 0.72f, 0.68f);
    theme.syntax[static_cast<size_t>(TextEditor::PaletteIndex::Preprocessor)] = packed_hsl(hue, 0.72f, 0.68f);
    theme.syntax[static_cast<size_t>(TextEditor::PaletteIndex::Breakpoint)] = packed_hsl(hue, 0.82f, 0.64f, 44);
    return theme;
}

TextEditor::Palette editor_palette(const Theme& theme) { return theme.syntax; }

void apply_editor_palette(TextEditor& editor, const Theme& theme) {
    editor.SetPalette(editor_palette(theme));
    editor.SetLanguageDefinition(TextEditor::LanguageDefinition::Lua());
}

void apply_theme(const Theme& theme, HWND window) {
    const float s = scale > 0.0f ? scale : 1.0f;
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.FramePadding = ImVec2(10.0f * s, 6.0f * s);
    style.CellPadding = ImVec2(8.0f * s, 4.0f * s);
    style.ItemSpacing = ImVec2(8.0f * s, 7.0f * s);
    style.ItemInnerSpacing = ImVec2(6.0f * s, 5.0f * s);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 8.0f * s;
    style.FrameRounding = 6.0f * s;
    style.PopupRounding = 8.0f * s;
    style.ScrollbarRounding = 10.0f * s;
    style.GrabRounding = 6.0f * s;
    style.TabRounding = 6.0f * s;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.ScrollbarSize = 11.0f * s;
    style.GrabMinSize = 9.0f * s;

    auto color = [&](ThemeField field, float alpha = 1.0f) {
        const ImU32 value = theme.color(field);
        return ImVec4(((value >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                      ((value >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                      ((value >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f, alpha);
    };

    ImGui::StyleColorsDark();
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = color(ThemeField::Text);
    colors[ImGuiCol_TextDisabled] = color(ThemeField::TextFaint);
    colors[ImGuiCol_WindowBg] = color(ThemeField::Background);
    colors[ImGuiCol_ChildBg] = color(ThemeField::Background);
    colors[ImGuiCol_PopupBg] = color(ThemeField::Surface);
    colors[ImGuiCol_Border] = color(ThemeField::Border);
    colors[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_FrameBg] = color(ThemeField::Surface);
    colors[ImGuiCol_FrameBgHovered] = color(ThemeField::SurfaceRaised);
    colors[ImGuiCol_FrameBgActive] = color(ThemeField::SurfaceHover);
    colors[ImGuiCol_TitleBg] = color(ThemeField::Background);
    colors[ImGuiCol_TitleBgActive] = color(ThemeField::Surface);
    colors[ImGuiCol_MenuBarBg] = color(ThemeField::Surface);
    colors[ImGuiCol_ScrollbarBg] = color(ThemeField::Background);
    colors[ImGuiCol_ScrollbarGrab] = color(ThemeField::BorderStrong);
    colors[ImGuiCol_ScrollbarGrabHovered] = color(ThemeField::TextFaint);
    colors[ImGuiCol_ScrollbarGrabActive] = color(ThemeField::Accent);
    colors[ImGuiCol_CheckMark] = color(ThemeField::Accent);
    colors[ImGuiCol_SliderGrab] = color(ThemeField::Accent);
    colors[ImGuiCol_SliderGrabActive] = color(ThemeField::AccentHover);
    colors[ImGuiCol_Button] = color(ThemeField::Button);
    colors[ImGuiCol_ButtonHovered] = color(ThemeField::ButtonHover);
    colors[ImGuiCol_ButtonActive] = color(ThemeField::ButtonActive);
    colors[ImGuiCol_Header] = color(ThemeField::SurfaceRaised);
    colors[ImGuiCol_HeaderHovered] = color(ThemeField::SurfaceHover);
    colors[ImGuiCol_HeaderActive] = color(ThemeField::SurfaceHover);
    colors[ImGuiCol_Separator] = color(ThemeField::Border);
    colors[ImGuiCol_SeparatorHovered] = color(ThemeField::Accent);
    colors[ImGuiCol_SeparatorActive] = color(ThemeField::Accent);
    colors[ImGuiCol_ResizeGrip] = color(ThemeField::Accent, 0.25f);
    colors[ImGuiCol_ResizeGripHovered] = color(ThemeField::Accent, 0.55f);
    colors[ImGuiCol_ResizeGripActive] = color(ThemeField::Accent, 0.8f);
    colors[ImGuiCol_Tab] = color(ThemeField::Surface);
    colors[ImGuiCol_TabHovered] = color(ThemeField::SurfaceHover);
    colors[ImGuiCol_TabSelected] = color(ThemeField::SurfaceRaised);
    colors[ImGuiCol_TabDimmed] = color(ThemeField::Surface);
    colors[ImGuiCol_TabDimmedSelected] = color(ThemeField::SurfaceRaised);
    colors[ImGuiCol_PlotLines] = color(ThemeField::Accent);
    colors[ImGuiCol_PlotLinesHovered] = color(ThemeField::AccentHover);
    colors[ImGuiCol_PlotHistogram] = color(ThemeField::Accent);
    colors[ImGuiCol_PlotHistogramHovered] = color(ThemeField::AccentHover);
    colors[ImGuiCol_TableHeaderBg] = color(ThemeField::SurfaceRaised);
    colors[ImGuiCol_TableBorderStrong] = color(ThemeField::BorderStrong);
    colors[ImGuiCol_TableBorderLight] = color(ThemeField::Border);
    colors[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_TableRowBgAlt] = color(ThemeField::Surface, 0.35f);
    colors[ImGuiCol_TextSelectedBg] = color(ThemeField::Selection);
    colors[ImGuiCol_DragDropTarget] = color(ThemeField::Accent);
    colors[ImGuiCol_NavCursor] = color(ThemeField::Accent);
    colors[ImGuiCol_NavWindowingHighlight] = color(ThemeField::Accent);
    colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);

    if (window) {
        const BOOL dark = theme.dark ? TRUE : FALSE;
        if (FAILED(DwmSetWindowAttribute(window, 20, &dark, sizeof(dark)))) {
            DwmSetWindowAttribute(window, 19, &dark, sizeof(dark));
        }
    }
}

} // namespace cae::ui
