#include "ui/theme.hpp"

#include "common/color.hpp"
#include "common/luau_tokens.hpp"
#include "ui/theme_data.hpp"

#include <dwmapi.h>

#include <cstdint>

namespace cae::ui {

namespace {

constexpr ImU32 rgb(uint32_t value, uint32_t alpha = 255) {
    return IM_COL32((value >> 16) & 0xFF, (value >> 8) & 0xFF, value & 0xFF, alpha);
}

Theme make_theme(const ThemeColors& c, const TextEditor::Palette& syntax) {
    Theme theme;
    theme.id = c.id;
    theme.name = c.name;
    theme.dark = c.dark;
    theme.colors = {rgb(c.background), rgb(c.surface),       rgb(c.surface_raised),
                    rgb(c.surface_hover), rgb(c.border),     rgb(c.border_strong),
                    rgb(c.text),       rgb(c.text_dim),      rgb(c.text_faint),
                    rgb(c.accent),     rgb(c.accent_hover),  rgb(c.accent_text),
                    rgb(c.button),     rgb(c.button_hover),  rgb(c.button_active),
                    rgb(c.selection),  rgb(c.success),       rgb(c.warning),
                    rgb(c.danger)};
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
    const auto& colors = theme_colors();
    std::vector<Theme> list;
    list.reserve(colors.size());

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
        list.push_back(make_theme(colors[0], syntax));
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
        list.push_back(make_theme(colors[1], syntax));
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
        list.push_back(make_theme(colors[2], syntax));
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
        list.push_back(make_theme(colors[3], syntax));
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
        list.push_back(make_theme(colors[4], syntax));
    }

    // Named color themes: Catppuccin Mocha, Tokyo Night, Gruvbox (dark) and
    // Sakura Drift. The semantic colours live in ui/theme_data.hpp.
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
        list.push_back(make_theme(colors[5], syntax));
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
        list.push_back(make_theme(colors[6], syntax));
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
        list.push_back(make_theme(colors[7], syntax));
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
        list.push_back(make_theme(colors[8], syntax));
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

namespace {

// Lua tokenizer for the editor: comments, strings, numbers, names and
// brackets. Brackets cycle through four colors by nesting depth so a pair
// and its closer share one color.
bool lua_tokenize(const char* in_begin, const char* in_end, const char*& out_begin,
                  const char*& out_end, TextEditor::PaletteIndex& palette_index) {
    static const char* prev_end = nullptr;
    static int depth = 0;
    if (prev_end == nullptr || in_begin != prev_end) depth = 0;
    const cae::luau_tokens::Token tok = cae::luau_tokens::next(in_begin, in_end, depth);
    prev_end = tok.end;
    out_begin = tok.begin;
    out_end = tok.end;
    switch (tok.kind) {
        case cae::luau_tokens::Kind::Comment:
            palette_index = TextEditor::PaletteIndex::Comment;
            break;
        case cae::luau_tokens::Kind::String:
            palette_index = TextEditor::PaletteIndex::String;
            break;
        case cae::luau_tokens::Kind::Number:
            palette_index = TextEditor::PaletteIndex::Number;
            break;
        case cae::luau_tokens::Kind::Identifier:
            palette_index = TextEditor::PaletteIndex::Identifier;
            break;
        case cae::luau_tokens::Kind::Bracket: {
            static const TextEditor::PaletteIndex colors[] = {
                TextEditor::PaletteIndex::Punctuation, TextEditor::PaletteIndex::Keyword,
                TextEditor::PaletteIndex::String, TextEditor::PaletteIndex::Number};
            palette_index = colors[static_cast<size_t>(tok.depth) % 4];
            break;
        }
        case cae::luau_tokens::Kind::Punctuation:
            palette_index = TextEditor::PaletteIndex::Punctuation;
            break;
        default:
            palette_index = TextEditor::PaletteIndex::Default;
            break;
    }
    return true;
}

} // namespace

void apply_editor_palette(TextEditor& editor, const Theme& theme) {
    editor.SetPalette(editor_palette(theme));
    TextEditor::LanguageDefinition lang = TextEditor::LanguageDefinition::Lua();
    lang.mTokenize = lua_tokenize;
    editor.SetLanguageDefinition(lang);
}

void apply_theme(const Theme& theme, HWND window) {
    const float s = scale > 0.0f ? scale : 1.0f;
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.FramePadding = ImVec2(10.0f * s, 6.0f * s);
    style.CellPadding = ImVec2(8.0f * s, 5.0f * s);
    style.ItemSpacing = ImVec2(8.0f * s, 8.0f * s);
    style.ItemInnerSpacing = ImVec2(6.0f * s, 5.0f * s);
    style.WindowRounding = 12.0f * s;
    style.ChildRounding = 10.0f * s;
    style.FrameRounding = 8.0f * s;
    style.PopupRounding = 12.0f * s;
    style.ScrollbarRounding = 8.0f * s;
    style.GrabRounding = 8.0f * s;
    style.TabRounding = 8.0f * s;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 0.0f;
    style.ScrollbarSize = 10.0f * s;
    style.GrabMinSize = 10.0f * s;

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
    colors[ImGuiCol_TitleBg] = color(ThemeField::Surface);
    colors[ImGuiCol_TitleBgActive] = color(ThemeField::SurfaceRaised);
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
    colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.62f);

    if (window) {
        const BOOL dark = theme.dark ? TRUE : FALSE;
        if (FAILED(DwmSetWindowAttribute(window, 20, &dark, sizeof(dark)))) {
            DwmSetWindowAttribute(window, 19, &dark, sizeof(dark));
        }
    }
}

} // namespace cae::ui
