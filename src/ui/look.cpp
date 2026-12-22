// Caesium 0.36.0 — the workspace look.
//
// One place for how the window is composed: a thin topbar, a script rail with
// search and sessions, editor tabs, an output console and a status strip.
// Every hover step is eased over 160 ms (skipped when reduce motion is on) and
// every colour comes from the active theme, so the RGB skin recolours the
// whole frame. No bitmap icons: everything is drawn from primitives.
#include "ui/app.hpp"
#include "ui/backup_now.hpp"
#include "ui/line_ruler.hpp"
#include "ui/tab_rename.hpp"
#include "ui/script_menu.hpp"
#include "ui/focus_mode.hpp"
#include "ui/fonts.hpp"
#include "ui/toast_fx.hpp"
#include "ui/toast_copy.hpp"
#include "ui/toast_dismiss.hpp"
#include "ui/tab_dot.hpp"
#include "ui/wc_popover.hpp"
#include "ui/word_count.hpp"
#include "ui/zoom_badge.hpp"

#include "common/color.hpp"
#include "common/encoding.hpp"
#include "common/runqueue.hpp"
#include "common/version.hpp"

#include <TextEditor.h>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace cae::ui {

namespace {

constexpr float kTopbarHeight = 58.0f;
constexpr float kRailWidth = 284.0f;
constexpr float kTabsHeight = 42.0f;
constexpr float kStatusHeight = 30.0f;
constexpr float kHoverMs = 160.0f;

ImVec4 v4(ImU32 value, float alpha = 1.0f) {
    return ImVec4(((value >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f, alpha);
}

ImVec4 color_of(const Theme& theme, ThemeField field, float alpha = 1.0f) {
    return v4(theme.color(field), alpha);
}

float alpha_of(ImU32 value) { return static_cast<float>((value >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f; }

// Linear blend between two theme colours, alpha included.
ImU32 mix(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    int out[4];
    for (int shift = 0; shift <= 24; shift += 8) {
        const int ca = static_cast<int>((a >> shift) & 0xFF);
        const int cb = static_cast<int>((b >> shift) & 0xFF);
        out[shift / 8] = ca + static_cast<int>(std::lround((cb - ca) * t));
    }
    return IM_COL32(out[0], out[1], out[2], out[3]);
}

ImU32 fade(ImU32 color, float alpha) {
    const float base = alpha_of(color);
    return (color & ~IM_COL32_A_MASK) |
           (static_cast<ImU32>(std::clamp(base * alpha, 0.0f, 1.0f) * 255.0f) << IM_COL32_A_SHIFT);
}

// Eased 0..1 hover weight, remembered per widget id. Reduce motion (and the
// off-screen render harness, which draws three frames in a millisecond) snaps
// straight to the target so a capture never lands mid-fade.
float hover_weight(bool hovered, bool reduced) {
    const ImGuiID id = ImGui::GetID("##hover-weight");
    static std::unordered_map<ImGuiID, float> weights;
    float& value = weights[id];
    const float target = hovered ? 1.0f : 0.0f;
    if (reduced) {
        value = target;
        return value;
    }
    const float dt = ImGui::GetIO().DeltaTime;
    const float step = std::clamp(dt * 1000.0f / kHoverMs, 0.0f, 1.0f);
    value += (target - value) * step;
    if (std::fabs(target - value) < 0.004f) value = target;
    return value;
}

ImU32 lerp_color(ImU32 a, ImU32 b, float t) { return mix(a, b, t); }

// Crisp colour for an icon at rest; accents brighten when hovered.
void draw_gear(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    for (int tooth = 0; tooth < 8; ++tooth) {
        const float angle = static_cast<float>(tooth) * 3.14159265f / 4.0f;
        dl->AddLine(ImVec2(c.x + std::cos(angle) * 4.0f, c.y + std::sin(angle) * 4.0f),
                    ImVec2(c.x + std::cos(angle) * 6.4f, c.y + std::sin(angle) * 6.4f), ink, 2.2f);
    }
    dl->AddCircle(c, 3.9f, ink, 20, 1.9f);
    dl->AddCircleFilled(c, 1.4f, ink);
}

void draw_play(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    dl->AddTriangleFilled(ImVec2(c.x - 4.0f, c.y - 5.0f), ImVec2(c.x - 4.0f, c.y + 5.0f),
                          ImVec2(c.x + 5.5f, c.y), ink);
}

void draw_search(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    dl->AddCircle(ImVec2(c.x - 1.0f, c.y - 1.0f), 4.6f, ink, 18, 1.8f);
    dl->AddLine(ImVec2(c.x + 2.4f, c.y + 2.4f), ImVec2(c.x + 5.4f, c.y + 5.4f), ink, 1.9f);
}

void draw_terminal(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    const float w = 6.0f;
    dl->AddRect(ImVec2(c.x - w, c.y - 4.6f), ImVec2(c.x + w, c.y + 4.6f), ink, 2.0f, 0, 1.7f);
    dl->AddLine(ImVec2(c.x - 3.2f, c.y - 1.0f), ImVec2(c.x - 1.0f, c.y + 0.8f), ink, 1.6f);
    dl->AddLine(ImVec2(c.x - 1.0f, c.y + 0.8f), ImVec2(c.x - 3.2f, c.y + 2.6f), ink, 1.6f);
    dl->AddLine(ImVec2(c.x + 0.8f, c.y + 2.8f), ImVec2(c.x + 3.4f, c.y + 2.8f), ink, 1.6f);
}

// Rotating arc for "working on it" states. Reduce motion holds it still.
void draw_spinner(ImDrawList* dl, ImVec2 c, float radius, ImU32 ink, float thickness, bool reduced) {
    const float start = reduced ? 0.0f : static_cast<float>(std::fmod(ImGui::GetTime() * 4.2, 6.2831853));
    for (int part = 0; part < 3; ++part) {
        const float a0 = start + static_cast<float>(part) * 0.52f;
        dl->PathArcTo(c, radius, a0, a0 + 0.98f, 10);
        dl->PathStroke(fade(ink, part == 0 ? 1.0f : part == 1 ? 0.55f : 0.25f), 0, thickness);
    }
}

void draw_help(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    dl->AddCircle(c, 5.8f, ink, 20, 1.7f);
    const float hw = ImGui::CalcTextSize("?").x;
    dl->AddText(ImVec2(c.x - hw * 0.5f, c.y - ImGui::GetFontSize() * 0.5f - 1.0f), ink, "?");
}

void draw_close(ImDrawList* dl, ImVec2 c, ImU32 ink, float r = 3.2f) {
    dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ink, 1.7f);
    dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x - r, c.y + r), ink, 1.7f);
}

void draw_save(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    dl->AddRect(ImVec2(c.x - 5.4f, c.y - 5.4f), ImVec2(c.x + 5.4f, c.y + 5.4f), ink, 1.8f, 0, 1.7f);
    dl->AddRectFilled(ImVec2(c.x - 2.8f, c.y - 3.4f), ImVec2(c.x + 2.8f, c.y - 0.6f), ink, 1.0f);
    dl->AddRect(ImVec2(c.x - 2.8f, c.y + 1.0f), ImVec2(c.x + 2.8f, c.y + 4.2f), ink, 1.0f, 0, 1.4f);
}

void draw_folder(ImDrawList* dl, ImVec2 c, ImU32 ink) {
    dl->AddRect(ImVec2(c.x - 5.6f, c.y - 4.0f), ImVec2(c.x + 5.6f, c.y + 4.4f), ink, 1.8f, 0, 1.7f);
    dl->AddLine(ImVec2(c.x - 5.0f, c.y - 2.2f), ImVec2(c.x + 5.0f, c.y - 2.2f), ink, 1.5f);
}

void draw_caps_label(ImDrawList* dl, ImVec2 pos, ImU32 ink, const char* text, float tracking = 1.3f) {
    float x = pos.x;
    for (const char* p = text; *p; ++p) {
        const char ch[2] = {*p, '\0'};
        dl->AddText(ImVec2(x, pos.y), ink, ch);
        x += ImGui::CalcTextSize(ch).x + tracking;
    }
}

// Small rounded label chip with a fixed palette.
void draw_pill(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 bg, ImU32 ink, float pad_x = 9.0f,
               float height = 22.0f) {
    const float w = ImGui::CalcTextSize(text).x + pad_x * 2.0f;
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + height), bg, height * 0.5f);
    dl->AddText(ImVec2(pos.x + pad_x, pos.y + (height - ImGui::GetFontSize()) * 0.5f + 1.0f), ink, text);
}

// Text button with an icon glyph drawn by the caller. Returns true on click.
bool icon_button(const char* id, ImVec2 size, float& eased, bool reduced, float& out_bg,
                 bool selected = false) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    eased = hover_weight(hovered || held || selected, reduced);
    out_bg = held ? 1.0f : eased;
    return ImGui::IsItemClicked();
}

ImU32 level_color(const Theme& theme, const std::string& level) {
    if (level == "error") return theme.color(ThemeField::Danger);
    if (level == "warn") return theme.color(ThemeField::Warning);
    if (level == "print") return theme.color(ThemeField::Text);
    return theme.color(ThemeField::Accent);
}

const char* phase_label(UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Idle: return "updates";
    case UpdateSnapshot::Phase::Checking: return "checking";
    case UpdateSnapshot::Phase::Current: return "up to date";
    case UpdateSnapshot::Phase::Available: return "update";
    case UpdateSnapshot::Phase::Downloading: return "downloading";
    case UpdateSnapshot::Phase::Ready: return "install";
    case UpdateSnapshot::Phase::Error: return "update error";
    }
    return "updates";
}

ImU32 phase_color(const Theme& theme, UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Current:
    case UpdateSnapshot::Phase::Ready: return theme.color(ThemeField::Success);
    case UpdateSnapshot::Phase::Available: return theme.color(ThemeField::Accent);
    case UpdateSnapshot::Phase::Error: return theme.color(ThemeField::Danger);
    case UpdateSnapshot::Phase::Downloading: return theme.color(ThemeField::Warning);
    default: return theme.color(ThemeField::TextFaint);
    }
}

// Caps section label with a short accent tick on the left.
void rail_label(const Theme& theme, float x, float y, float width, const char* text, const char* meta) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 org = ImGui::GetWindowPos();
    dl->AddRectFilled(ImVec2(org.x + x, org.y + y + 3.0f), ImVec2(org.x + x + 2.0f, org.y + y + 12.0f),
                      theme.color(ThemeField::Accent), 1.0f);
    draw_caps_label(dl, ImVec2(org.x + x + 9.0f, org.y + y), theme.color(ThemeField::TextFaint), text, 1.4f);
    if (meta && *meta) {
        const float mw = ImGui::CalcTextSize(meta).x;
        dl->AddText(ImVec2(org.x + x + width - mw, org.y + y - 1.0f), theme.color(ThemeField::TextFaint),
                    meta);
    }
}

// One glyph per rail tool, drawn from primitives (no bitmaps).
void draw_tool_icon(ImDrawList* dl, ImVec2 c, ImU32 ink, int kind) {
    switch (kind) {
    case 0: // presets: two sliders
        dl->AddLine(ImVec2(c.x - 5, c.y - 2.8f), ImVec2(c.x + 5, c.y - 2.8f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x - 5, c.y + 2.8f), ImVec2(c.x + 5, c.y + 2.8f), ink, 1.6f);
        dl->AddCircleFilled(ImVec2(c.x - 1.6f, c.y - 2.8f), 2.0f, ink, 12);
        dl->AddCircleFilled(ImVec2(c.x + 1.8f, c.y + 2.8f), 2.0f, ink, 12);
        break;
    case 1: // history: clock
        dl->AddCircle(c, 5.2f, ink, 18, 1.6f);
        dl->AddLine(c, ImVec2(c.x, c.y - 3.0f), ink, 1.6f);
        dl->AddLine(c, ImVec2(c.x + 2.4f, c.y + 1.0f), ink, 1.6f);
        break;
    case 2: // runs: list
        for (int i = 0; i < 3; ++i) {
            const float yy = c.y - 3.4f + i * 3.4f;
            dl->AddCircleFilled(ImVec2(c.x - 4.6f, yy), 1.1f, ink, 8);
            dl->AddLine(ImVec2(c.x - 1.6f, yy), ImVec2(c.x + 5.0f, yy), ink, 1.5f);
        }
        break;
    case 3: // hub: grid
        dl->AddRect(ImVec2(c.x - 5, c.y - 5), ImVec2(c.x - 1, c.y - 1), ink, 1.2f, 0, 1.5f);
        dl->AddRect(ImVec2(c.x + 1, c.y - 5), ImVec2(c.x + 5, c.y - 1), ink, 1.2f, 0, 1.5f);
        dl->AddRect(ImVec2(c.x - 5, c.y + 1), ImVec2(c.x - 1, c.y + 5), ink, 1.2f, 0, 1.5f);
        dl->AddRect(ImVec2(c.x + 1, c.y + 1), ImVec2(c.x + 5, c.y + 5), ink, 1.2f, 0, 1.5f);
        break;
    case 4: // environment: nut
        for (int i = 0; i < 6; ++i) {
            const float a0 = static_cast<float>(i) * 1.0471976f + 0.5235988f;
            const float a1 = a0 + 1.0471976f;
            dl->AddLine(ImVec2(c.x + std::cos(a0) * 5.4f, c.y + std::sin(a0) * 5.4f),
                        ImVec2(c.x + std::cos(a1) * 5.4f, c.y + std::sin(a1) * 5.4f), ink, 1.5f);
        }
        dl->AddCircleFilled(c, 1.6f, ink, 10);
        break;
    case 5: // updates: arrow down onto a tray
        dl->AddLine(ImVec2(c.x, c.y - 5.2f), ImVec2(c.x, c.y + 2.2f), ink, 1.7f);
        dl->AddLine(ImVec2(c.x - 3.0f, c.y - 0.2f), ImVec2(c.x, c.y + 3.0f), ink, 1.7f);
        dl->AddLine(ImVec2(c.x + 3.0f, c.y - 0.2f), ImVec2(c.x, c.y + 3.0f), ink, 1.7f);
        dl->AddLine(ImVec2(c.x - 5.0f, c.y + 5.2f), ImVec2(c.x + 5.0f, c.y + 5.2f), ink, 1.5f);
        break;
    case 6: // autoexec: play in a ring
        dl->AddCircle(c, 5.4f, ink, 18, 1.6f);
        dl->AddTriangleFilled(ImVec2(c.x - 1.8f, c.y - 2.8f), ImVec2(c.x - 1.8f, c.y + 2.8f), ImVec2(c.x + 3.0f, c.y), ink);
        break;
    case 7: // autosave: floppy
        draw_save(dl, c, ink);
        break;
    case 9: // explorer: tree
        dl->AddRectFilled(ImVec2(c.x - 5.0f, c.y - 5.6f), ImVec2(c.x - 0.6f, c.y - 1.2f), ink, 1.2f);
        dl->AddLine(ImVec2(c.x - 2.8f, c.y - 1.2f), ImVec2(c.x - 2.8f, c.y + 4.8f), ink, 1.5f);
        dl->AddLine(ImVec2(c.x - 2.8f, c.y + 1.0f), ImVec2(c.x + 1.4f, c.y + 1.0f), ink, 1.5f);
        dl->AddRectFilled(ImVec2(c.x + 1.4f, c.y - 1.0f), ImVec2(c.x + 5.4f, c.y + 2.6f), ink, 1.0f);
        dl->AddRectFilled(ImVec2(c.x + 1.4f, c.y + 3.0f), ImVec2(c.x + 5.4f, c.y + 5.8f), ink, 1.0f);
        break;
    case 10: // problems: alert triangle
        dl->AddLine(ImVec2(c.x, c.y - 5.4f), ImVec2(c.x + 5.6f, c.y + 4.8f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x + 5.6f, c.y + 4.8f), ImVec2(c.x - 5.6f, c.y + 4.8f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x - 5.6f, c.y + 4.8f), ImVec2(c.x, c.y - 5.4f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x, c.y - 1.4f), ImVec2(c.x, c.y + 1.6f), ink, 1.6f);
        dl->AddCircleFilled(ImVec2(c.x, c.y + 3.4f), 0.9f, ink, 8);
        break;
    default: // format: lightning-style spark
        dl->AddLine(ImVec2(c.x + 1.6f, c.y - 5.4f), ImVec2(c.x - 2.6f, c.y + 0.4f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x - 2.6f, c.y + 0.4f), ImVec2(c.x + 1.0f, c.y + 0.4f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x + 1.0f, c.y + 0.4f), ImVec2(c.x - 1.4f, c.y + 5.4f), ink, 1.6f);
        dl->AddLine(ImVec2(c.x + 3.2f, c.y - 2.0f), ImVec2(c.x + 5.2f, c.y - 2.0f), ink, 1.4f);
        break;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Topbar

void App::draw_chrome() {
    const Theme& theme = active_theme_;
    const UpdateSnapshot update = updates_.snapshot();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##chrome", ImVec2(0, kTopbarHeight), false, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 origin = ImGui::GetWindowPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetWindowWidth();
    const bool compact = width < 860.0f;
    const float mid = (kTopbarHeight - 30.0f) * 0.5f;

    // Glass skin: a faint accent wash bleeding in from the left and a 1 px
    // top highlight, so the bar reads as layered glass instead of a strip.
    draw->AddRectFilledMultiColor(origin, ImVec2(origin.x + width, origin.y + kTopbarHeight),
                                  fade(theme.color(ThemeField::Accent), 0.065f),
                                  fade(theme.color(ThemeField::Surface), 0.0f),
                                  fade(theme.color(ThemeField::Surface), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.02f));
    draw->AddRectFilledMultiColor(origin, ImVec2(origin.x + 420.0f, origin.y + kTopbarHeight),
                                  fade(theme.color(ThemeField::Accent), 0.09f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.02f));
    draw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + 1.0f),
                        fade(theme.color(ThemeField::Text), 0.08f));

    // Bottom hairline and a short accent segment under the mark.
    draw->AddRectFilled(ImVec2(origin.x, origin.y + kTopbarHeight - 1.0f),
                        ImVec2(origin.x + width, origin.y + kTopbarHeight), theme.color(ThemeField::Border));
    draw->AddRectFilled(ImVec2(origin.x, origin.y + kTopbarHeight - 2.0f),
                        ImVec2(origin.x + kRailWidth, origin.y + kTopbarHeight),
                        fade(theme.color(ThemeField::Accent), 0.55f), 0.0f);

    // No inner logo or wordmark: the Windows title bar already shows the
    // icon and "Caesium". Just a small version pill at the left edge, with
    // a soft glass sheen so the bar still reads as part of the skin.
    {
        const std::string tag = std::string("v") + version();
        const float tw = ImGui::CalcTextSize(tag.c_str()).x + 18.0f;
        const ImVec2 tp(origin.x + 16.0f, origin.y + (kTopbarHeight - 22.0f) * 0.5f);
        const ImVec2 tq(tp.x + tw, tp.y + 22.0f);
        draw->AddRectFilled(tp, tq, fade(theme.color(ThemeField::Accent), 0.10f), 11.0f);
        draw->AddRectFilledMultiColor(tp, tq, fade(theme.color(ThemeField::Text), 0.05f),
                                      fade(theme.color(ThemeField::Text), 0.0f),
                                      fade(theme.color(ThemeField::Text), 0.0f),
                                      fade(theme.color(ThemeField::Text), 0.05f));
        draw->AddRect(tp, tq, fade(theme.color(ThemeField::Accent), 0.38f), 11.0f, 0, 1.0f);
        draw->AddText(ImVec2(tp.x + 9.0f, tp.y + 3.5f), theme.color(ThemeField::Accent), tag.c_str());
    }

    // Right cluster, laid out from the right edge inward.
    float right = width - 14.0f;

    // Minimise.
    {
        ImGui::SetCursorPos(ImVec2(right - 30.0f, mid));
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##min", ImVec2(30, 30), e, reduce_motion_, bg)) ShowWindow(window_, SW_MINIMIZE);
        draw->AddRectFilled(pos, ImVec2(pos.x + 30, pos.y + 30),
                            mix(0, theme.color(ThemeField::SurfaceRaised), e), 8.0f);
        draw->AddLine(ImVec2(pos.x + 10, pos.y + 15.5f), ImVec2(pos.x + 20, pos.y + 15.5f),
                      mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e), 1.8f);
        right -= 30.0f + 6.0f;
    }

    // Keyboard shortcuts sheet (F1): a small "?" chip next to the gear.
    {
        const float w = 30.0f;
        ImGui::SetCursorPos(ImVec2(right - w, mid));
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##shortcuts-open", ImVec2(w, 30), e, reduce_motion_, bg, shortcuts_open_))
            shortcuts_open_ = true;
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30),
                            mix(0, theme.color(ThemeField::SurfaceRaised), e), 8.0f);
        draw_help(draw, ImVec2(pos.x + 15.0f, pos.y + 15.0f),
                  mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("keyboard shortcuts · F1");
        right -= w + 6.0f;
    }

    // Themes panel: skin list, accent presets, RGB cycling and reduce motion
    // in one sheet anchored under this button.
    {
        const float w = compact ? 34.0f : 100.0f;
        ImGui::SetCursorPos(ImVec2(right - w, mid));
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##themes-open", ImVec2(w, 30), e, reduce_motion_, bg, theme_panel_open_))
            theme_panel_open_ = !theme_panel_open_;
        const ImU32 ink = mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e);
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30),
                            mix(mix(0, theme.color(ThemeField::SurfaceRaised), e),
                                fade(theme.color(ThemeField::Accent), 0.16f), theme_panel_open_ ? 1.0f : 0.0f),
                            8.0f);
        // Two overlapping swatches: the panel's core idea in one glyph.
        ImDrawList* dl = draw;
        dl->AddRect(ImVec2(pos.x + 10.0f, pos.y + 9.0f), ImVec2(pos.x + 20.0f, pos.y + 19.0f), ink, 2.0f, 0, 1.6f);
        dl->AddRectFilled(ImVec2(pos.x + 14.0f, pos.y + 13.0f), ImVec2(pos.x + 23.0f, pos.y + 22.0f),
                          theme.color(ThemeField::Accent), 2.0f);
        if (!compact) dl->AddText(ImVec2(pos.x + 30.0f, pos.y + 6.0f), ink, "themes");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("themes: skins, accent presets, rgb cycle, reduce motion");
        right -= w + 6.0f;
    }

    // Settings gear: one entry point to every setting, in Simple and Advanced.
    {
        const float w = compact ? 34.0f : 100.0f;
        ImGui::SetCursorPos(ImVec2(right - w, mid));
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##settings-open", ImVec2(w, 30), e, reduce_motion_, bg, settings_open_))
            settings_open_ = true;
        const ImU32 ink = mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e);
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30),
                            mix(0, theme.color(ThemeField::SurfaceRaised), e), 8.0f);
        draw_gear(draw, ImVec2(pos.x + 16.0f, pos.y + 15.0f), ink);
        if (!compact) draw->AddText(ImVec2(pos.x + 30.0f, pos.y + 6.0f), ink, "settings");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("settings: theme, RGB, opacity, editor, output, session, tools, shortcuts, updates");
        right -= w + 6.0f;
    }

    // RGB cycle chip: recolours the accent over time on top of any skin.
    if (!compact) {
        const bool rgb_on = rgb_cycle_;
        const float w = 62.0f;
        ImGui::SetCursorPos(ImVec2(right - w, mid));
        ImGui::PushID("##rgb-chip");
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##rgb", ImVec2(w, 30), e, reduce_motion_, bg, rgb_on)) {
            rgb_cycle_ = !rgb_cycle_;
            apply_current_theme();
            touch_state();
            push("app", rgb_on ? "rgb accent cycling on" : "rgb accent cycling off");
        }
        ImGui::PopID();
        const ImU32 fill = mix(theme.color(ThemeField::SurfaceRaised), fade(theme.color(ThemeField::Accent), 0.16f),
                               rgb_on ? 1.0f : e);
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30), fill, 8.0f);
        draw->AddRect(pos, ImVec2(pos.x + w, pos.y + 30),
                      rgb_on ? fade(theme.color(ThemeField::Accent), 0.55f)
                             : fade(theme.color(ThemeField::Border), 0.9f),
                      8.0f, 0, 1.0f);
        // Hue wheel dot: a small ring painted from the current accent.
        const ImVec2 c(pos.x + 17.0f, pos.y + 15.0f);
        draw->AddCircleFilled(c, 5.6f, theme.color(ThemeField::Accent), 18);
        draw->AddCircleFilled(ImVec2(c.x + 2.0f, c.y - 2.0f), 2.4f, theme.color(ThemeField::Warning), 12);
        draw->AddText(ImVec2(pos.x + 28.0f, pos.y + 6.0f),
                      rgb_on ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextDim), "rgb");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("cycle the accent colour through the whole window");
        right -= w + 8.0f;
    }

    // Update pill, always visible: the phase label carries the state (updates /
    // checking / up to date / update 0.54.0 / downloading / install / error).
    // A short changelog rides on the tooltip; the click opens the updates panel.
    {
        const bool attention = update.phase == UpdateSnapshot::Phase::Available ||
                               update.phase == UpdateSnapshot::Phase::Downloading ||
                               update.phase == UpdateSnapshot::Phase::Ready ||
                               update.phase == UpdateSnapshot::Phase::Error;
        std::string label = phase_label(update.phase);
        if (!compact && update.phase == UpdateSnapshot::Phase::Available && !update.latest.empty()) {
            label += " " + update.latest;
        }
        const float w = compact ? 92.0f : ImGui::CalcTextSize(label.c_str()).x + 46.0f;
        ImGui::SetCursorPos(ImVec2(right - w, mid));
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##update-chip", ImVec2(w, 30));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) updates_open_ = true;
        if (attention) {
            draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30),
                                hovered ? theme.color(ThemeField::AccentHover) : theme.color(ThemeField::Accent),
                                8.0f);
            draw->AddText(ImVec2(pos.x + 24.0f, pos.y + 6.0f), theme.color(ThemeField::AccentText),
                          label.c_str());
            // The dot breathes while something is waiting on the user; reduce
            // motion holds it at full strength instead of pulsing.
            const float pulse = reduce_motion_ ? 1.0f : 0.6f + 0.4f * static_cast<float>(
                    0.5 + 0.5 * std::sin(ImGui::GetTime() * 3.1));
            draw->AddCircleFilled(ImVec2(pos.x + 14.0f, pos.y + 15.0f), 3.2f,
                                  fade(phase_color(theme, update.phase), pulse));
        } else {
            draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 30),
                                mix(theme.color(ThemeField::SurfaceRaised),
                                    theme.color(ThemeField::SurfaceHover), hovered ? 1.0f : 0.0f),
                                8.0f);
            draw->AddRect(pos, ImVec2(pos.x + w, pos.y + 30), fade(theme.color(ThemeField::Border), 0.9f),
                          8.0f, 0, 1.0f);
            draw->AddCircleFilled(ImVec2(pos.x + 14.0f, pos.y + 15.0f), 3.2f,
                                  phase_color(theme, update.phase));
            draw->AddText(ImVec2(pos.x + 24.0f, pos.y + 6.0f),
                          hovered ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim),
                          label.c_str());
        }
        if (hovered) {
            if (update.phase == UpdateSnapshot::Phase::Available && !update.notes.empty()) {
                std::string headline = update.notes;
                const size_t newline = headline.find('\n');
                if (newline != std::string::npos) headline.resize(newline);
                ImGui::SetTooltip("caesium %s · %s", update.latest.c_str(), headline.c_str());
            } else if (update.phase == UpdateSnapshot::Phase::Current) {
                ImGui::SetTooltip("caesium %s is the latest release", version());
            } else {
                ImGui::SetTooltip("updates: check the release feed and read the changelog");
            }
        }
        right -= w + 8.0f;
    }

    // Simple / Advanced segmented switch; the choice is saved in settings.json.
    {
        const float mode_width = compact ? 58.0f : 170.0f;
        ImGui::SetCursorPos(ImVec2(right - mode_width, mid));
        if (compact) {
            float e = 0.0f;
            float bg = 0.0f;
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (icon_button("##mode", ImVec2(mode_width, 30), e, reduce_motion_, bg)) {
                simple_mode_ = !simple_mode_;
                touch_state();
            }
            draw->AddRectFilled(pos, ImVec2(pos.x + mode_width, pos.y + 30),
                                mix(theme.color(ThemeField::SurfaceRaised), theme.color(ThemeField::SurfaceHover), e),
                                8.0f);
            const char* label = simple_mode_ ? "simple" : "adv";
            const float lw = ImGui::CalcTextSize(label).x;
            draw->AddText(ImVec2(pos.x + (mode_width - lw) * 0.5f, pos.y + 6.0f),
                          simple_mode_ ? theme.color(ThemeField::Text) : theme.color(ThemeField::Accent), label);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(simple_mode_ ? "simple mode: click for the full workspace"
                                               : "advanced mode: click for the clean view");
        } else {
            const float half = (mode_width - 4.0f) * 0.5f;
            const ImVec2 seg = ImGui::GetCursorScreenPos();
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            draw->AddRectFilled(seg, ImVec2(seg.x + mode_width, seg.y + 30),
                                theme.color(ThemeField::SurfaceRaised), 15.0f);
            // Sliding thumb: snapping when the mouse is outside, eased on hover.
            static float thumb = -1.0f;
            const float target = simple_mode_ ? 0.0f : 1.0f;
            const bool over = mouse.x >= seg.x && mouse.x <= seg.x + mode_width && mouse.y >= seg.y &&
                              mouse.y <= seg.y + 30.0f;
            if (reduce_motion_ || thumb < 0.0f || !over) {
                thumb = target;
            } else {
                const float dt = ImGui::GetIO().DeltaTime;
                thumb += (target - thumb) * std::clamp(dt * 1000.0f / 180.0f, 0.0f, 1.0f);
            }
            const float tx = seg.x + 2.0f + thumb * half;
            draw->AddRectFilled(ImVec2(tx, seg.y + 2.0f), ImVec2(tx + half, seg.y + 28.0f),
                                theme.color(ThemeField::Accent), 13.0f);
            const ImU32 simple_ink =
                simple_mode_ ? theme.color(ThemeField::AccentText) : theme.color(ThemeField::TextDim);
            const ImU32 adv_ink =
                simple_mode_ ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::AccentText);
            const float sw = ImGui::CalcTextSize("simple").x;
            const float aw = ImGui::CalcTextSize("advanced").x;
            draw->AddText(ImVec2(seg.x + (half - sw) * 0.5f + 2, seg.y + 7), simple_ink, "simple");
            draw->AddText(ImVec2(seg.x + mode_width - half + (half - aw) * 0.5f - 2, seg.y + 7), adv_ink,
                          "advanced");
            ImGui::InvisibleButton("##mode", ImVec2(mode_width, 30));
            if (ImGui::IsItemClicked()) {
                const bool want_simple = ImGui::GetIO().MousePos.x < seg.x + mode_width * 0.5f;
                if (want_simple != simple_mode_) {
                    simple_mode_ = want_simple;
                    touch_state();
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("simple: editor, run, console. advanced: every panel and statistic.");
        }
        right -= mode_width + 8.0f;
    }

    Session copy;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
    }

    if (!compact) {
        // Hairline divider between the view controls and the session controls.
        draw->AddRectFilled(ImVec2(origin.x + right - 4.0f, origin.y + 16.0f),
                            ImVec2(origin.x + right - 3.0f, origin.y + kTopbarHeight - 16.0f),
                            theme.color(ThemeField::Border), 0.0f);
        right -= 12.0f;

        if (connected_.load()) {
            char pill[96];
            std::snprintf(pill, sizeof(pill), "pid %u · %s", copy.pid,
                          copy.mode.empty() ? "core" : copy.mode.c_str());
            const float pill_width = ImGui::CalcTextSize(pill).x + 40.0f;
            ImGui::SetCursorPos(ImVec2(right - pill_width, mid));
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::PushID("##conn-pill");
            float e = 0.0f;
            float bg = 0.0f;
            if (icon_button("##pill", ImVec2(pill_width, 30), e, reduce_motion_, bg)) disconnect();
            ImGui::PopID();
            draw->AddRectFilled(pos, ImVec2(pos.x + pill_width, pos.y + 30),
                                mix(fade(theme.color(ThemeField::Success), 0.14f), fade(theme.color(ThemeField::Success), 0.26f), e),
                                15.0f);
            draw->AddRect(pos, ImVec2(pos.x + pill_width, pos.y + 30),
                          fade(theme.color(ThemeField::Success), 0.45f), 15.0f, 0, 1.0f);
            const float pulse = reduce_motion_ ? 0.85f : 0.65f + 0.25f * static_cast<float>(std::sin(ImGui::GetTime() * 3.2));
            draw->AddCircleFilled(ImVec2(pos.x + 15.0f, pos.y + 15.0f), 4.2f,
                                  fade(theme.color(ThemeField::Success), pulse), 16);
            draw->AddText(ImVec2(pos.x + 26.0f, pos.y + 6.0f), theme.color(ThemeField::Text), pill);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("detach from pid %u", copy.pid);
            right -= pill_width + 8.0f;
        }

        const float attach_width = 208.0f + 8.0f + 72.0f + 8.0f + 84.0f;
        float left = std::max(right - attach_width, 250.0f);
        ImGui::SetCursorPos(ImVec2(left, mid));
        ImGui::SetNextItemWidth(208);
        if (targets_.empty() || home_only_targets()) {
            ImGui::BeginDisabled();
            int none = 0;
            const char* placeholder =
                targets_.empty() ? "Roblox Player is not running" : "Roblox is open at the home screen";
            ImGui::Combo("##target", &none, &placeholder, 1);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", targets_.empty() ? inject::kNoRobloxHint : inject::kHomeScreenHint);
        } else {
            std::vector<std::string> labels;
            labels.reserve(targets_.size());
            for (const auto& target : targets_) {
                const bool home = (target.kind == inject::RobloxKind::Store || target.home) &&
                                  !target.game_window;
                std::string title = inject::wide_to_utf8(target.window_title);
                if (title.size() > 22) {
                    size_t cut = 22;
                    while (cut > 0 && (static_cast<unsigned char>(title[cut]) & 0xC0) == 0x80) --cut;
                    title.resize(cut);
                    title += "\u2026";
                }
                labels.push_back("pid " + std::to_string(target.pid) + " · " +
                                 inject::wide_to_utf8(target.name) +
                                 (title.empty() ? "" : " · " + title) +
                                 (home ? " · home screen" : "") +
                                 (target.tray ? " · tray" : "") +
                                 (target.secondary ? " · secondary" : "") +
                                 (target.kind == inject::RobloxKind::Player && !target.has_window && !target.tray
                                      ? " · no window"
                                      : "") +
                                 (target.accessible ? "" : " · access denied"));
            }
            std::vector<const char*> pointers;
            pointers.reserve(labels.size());
            for (const auto& label : labels) pointers.push_back(label.c_str());
            ImGui::Combo("##target", &selected_target_, pointers.data(),
                         static_cast<int>(pointers.size()));
        }
        ImGui::SameLine(0, 8);
        ImGui::BeginDisabled(connected_.load());
        if (ImGui::Button("attach", ImVec2(72, 30))) attach_roblox();
        ImGui::EndDisabled();
        ImGui::SameLine(0, 8);
        ImGui::BeginDisabled(connected_.load());
        if (ImGui::Button("sandbox", ImVec2(84, 30))) attach_sandbox();
        ImGui::EndDisabled();
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Script rail (advanced mode)

void App::draw_sidebar() {
    const Theme& theme = active_theme_;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##sidebar", ImVec2(kRailWidth, 0), false, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 org = ImGui::GetWindowPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetWindowWidth();
    const float height = ImGui::GetWindowHeight();
    const float inner = width - 32.0f;  // 16 px padding on both sides
    draw->AddRectFilled(ImVec2(org.x + width - 1.0f, org.y), ImVec2(org.x + width, org.y + height),
                        theme.color(ThemeField::Border));

    float y = 16.0f;
    const float x = 16.0f;

    // ---- session card -----------------------------------------------------
    rail_label(theme, x, y, inner, "SESSION", nullptr);
    y += 24.0f;

    Session copy;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
    }
    const bool is_connected = connected_.load();
    const bool waiting = wait_started_ != 0 && !is_connected;
    const bool pending_core = pending_core_pid_ != 0 && !is_connected;
    const std::string wait_text =
        waiting ? inject::wait_line(inject::wait_remaining_ms(static_cast<int>(GetTickCount64() - wait_started_)))
                : std::string();
    const std::string core_wait_text =
        pending_core ? "waiting for core · " +
                           std::to_string(std::max<int>(
                               0, 45 - static_cast<int>((GetTickCount64() - pending_core_at_) / 1000))) +
                           "s"
                     : std::string();

    const float card_h = 112.0f;
    const ImVec2 card(org.x + x, org.y + y);
    const ImVec2 card_end(card.x + inner, card.y + card_h);
    draw->AddRectFilled(card, card_end, theme.color(ThemeField::SurfaceRaised), 10.0f);
    // Glass card: accent wash at the foot and a thin highlight along the top edge.
    draw->AddRectFilledMultiColor(ImVec2(card.x + 1.0f, card.y + card_h * 0.42f),
                                  ImVec2(card_end.x - 1.0f, card_end.y - 1.0f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.075f),
                                  fade(theme.color(ThemeField::Accent), 0.075f));
    draw->AddLine(ImVec2(card.x + 12.0f, card.y + 1.0f), ImVec2(card_end.x - 12.0f, card.y + 1.0f),
                  fade(theme.color(ThemeField::Text), 0.09f), 1.0f);
    draw->AddRect(card, card_end, fade(theme.color(ThemeField::Border), 0.85f), 10.0f, 0, 1.0f);
    // State colour: green live, amber while waiting, grey at rest.
    const ImU32 state = is_connected ? theme.color(ThemeField::Success)
                                     : (waiting || pending_core) ? theme.color(ThemeField::Warning)
                                                                 : theme.color(ThemeField::TextFaint);
    {
        const float pulse = reduce_motion_ ? 0.9f : 0.62f + 0.3f * static_cast<float>(std::sin(ImGui::GetTime() * 3.4));
        if (!is_connected && (waiting || pending_core)) {
            draw_spinner(draw, ImVec2(card.x + 19.0f, card.y + 21.0f), 6.2f, state, 2.0f, reduce_motion_);
        } else if (is_connected) {
            draw->AddCircleFilled(ImVec2(card.x + 19.0f, card.y + 21.0f), 7.5f, fade(state, 0.16f * pulse), 18);
            draw->AddCircleFilled(ImVec2(card.x + 19.0f, card.y + 21.0f), 4.0f, fade(state, pulse), 16);
        } else {
            draw->AddCircleFilled(ImVec2(card.x + 19.0f, card.y + 21.0f), 4.0f, state, 16);
        }
        const char* title = is_connected ? "attached" : waiting ? "waiting for game"
                            : pending_core ? "attaching"
                                           : "no target";
        draw->AddText(ImVec2(card.x + 32.0f, card.y + 12.0f), theme.color(ThemeField::Text), title);
        if (is_connected) {
            const std::string pid_text = "pid " + std::to_string(copy.pid) + " · " +
                                         (copy.mode.empty() ? "core" : copy.mode) + " · core " +
                                         (copy.core_version.empty() ? "?" : copy.core_version);
            draw->AddText(ImVec2(card.x + 14.0f, card.y + 35.0f), theme.color(ThemeField::TextDim),
                          pid_text.c_str());
        } else {
            const std::string detail = waiting && !wait_text.empty() ? wait_text
                                       : pending_core ? core_wait_text
                                       : targets_.empty() ? "open RobloxPlayerBeta.exe first"
                                       : home_only_targets() ? "join a game to attach"
                                       : !attach_status_.empty() ? attach_status_
                                                                  : "pick a process above, then attach";
            draw->PushClipRect(ImVec2(card.x + 12.0f, card.y + 32.0f), ImVec2(card_end.x - 10.0f, card.y + 54.0f), true);
            draw->AddText(ImVec2(card.x + 14.0f, card.y + 35.0f), theme.color(ThemeField::TextFaint),
                          detail.c_str());
            draw->PopClipRect();
        }
    }
    // 0.84.0: copy diag — version, preflight, elevation and target counts for
    // a bug report, top right of the card.
    {
        ImGui::SetCursorScreenPos(ImVec2(card_end.x - 78.0f, card.y + 8.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Button));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        if (ImGui::Button("copy diag", ImVec2(68, 22))) copy_diagnostics_clipboard();
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy version, preflight and target counts for a bug report");
    }
    // Card buttons: two halves.
    {
        const float half = (inner - 20.0f) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(card.x + 10.0f, card.y + card_h - 38.0f));
        if (is_connected) {
            ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Button));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::Danger, 0.28f));
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
            if (ImGui::Button("disconnect", ImVec2(inner - 20.0f, 28))) disconnect();
            ImGui::PopStyleColor(3);
        } else {
            if (ImGui::Button("sandbox", ImVec2(half, 28))) attach_sandbox();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Run scripts in the local sandbox, no game needed");
            ImGui::SameLine(0, 6);
            if (waiting) {
                if (ImGui::Button("stop wait", ImVec2(half, 28))) {
                    wait_started_ = 0;
                    push("app", "stopped waiting for the game");
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Cancel the wait for a loaded game");
            } else {
                if (ImGui::Button("wait game", ImVec2(half, 28))) {
                    wait_started_ = GetTickCount64();
                    attach_status_.clear();
                    push("app", "waiting for the game to load (60 s)");
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Attach on its own when a place finishes loading (60 s)");
            }
        }
    }
    y += card_h + 16.0f;

    // ---- scripts ----------------------------------------------------------
    rail_label(theme, x, y, inner, "SCRIPTS", nullptr);
    y += 22.0f;

    // New tab + search share one row: a ghost square and a rounded field.
    // 0.87.0: Enter opens the first match, Esc clears the field, and while a
    // query is typed a small clear button sits inside its right edge so a
    // filter is never a trap on a narrow rail.
    bool filter_enter = false;
    bool filter_active = false;
    bool filter_clear = false;
    {
        ImGui::SetCursorScreenPos(ImVec2(org.x + x, org.y + y));
        if (ImGui::Button("+", ImVec2(30, 30))) new_tab();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("new tab · Ctrl+N");
        ImGui::SameLine(0, 6);
        ImGui::SetNextItemWidth(inner - 36.0f);
        filter_enter = ImGui::InputTextWithHint("##script-filter", "search scripts", script_filter_,
                                                sizeof(script_filter_), ImGuiInputTextFlags_EnterReturnsTrue);
        filter_active = ImGui::IsItemActive();
        if (script_filter_[0] != '\0') {
            const ImVec2 lo = ImGui::GetItemRectMin();
            const ImVec2 hi = ImGui::GetItemRectMax();
            const float side = hi.y - lo.y;
            ImGui::SetCursorScreenPos(ImVec2(hi.x - side, lo.y));
            if (ImGui::InvisibleButton("##script-filter-clear", ImVec2(side, side))) filter_clear = true;
            const bool over = ImGui::IsItemHovered();
            if (over) ImGui::SetTooltip("clear search · Esc");
            const ImU32 tick = over ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim);
            const float cx = hi.x - side * 0.5f;
            const float cy = lo.y + side * 0.5f;
            draw->AddLine(ImVec2(cx - 3.5f, cy - 3.5f), ImVec2(cx + 3.5f, cy + 3.5f), tick, 1.4f);
            draw->AddLine(ImVec2(cx + 3.5f, cy - 3.5f), ImVec2(cx - 3.5f, cy + 3.5f), tick, 1.4f);
        }
    }
    if (filter_clear || (filter_active && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        script_filter_[0] = '\0';
        filter_enter = false;
    }
    std::string filter = fx::palette_lower(script_filter_);
    if (filter_enter) {
        const int first = fx::script_first_match(workspace_scripts_, filter);
        if (first >= 0) open_path(workspace_scripts_[static_cast<size_t>(first)].path);
    }
    y += 38.0f;

    const float rows_bottom = std::max(org.y + y + 120.0f, org.y + height - 296.0f);
    const float row_h = 32.0f;
    {
        int visible_tabs = 0;
        for (int i = 0; i < static_cast<int>(tabs_.count()); ++i) {
            if (org.y + y + row_h > rows_bottom) break;
            EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
            const bool active = i == tabs_.active_index();
            ImGui::PushID(i);
            const ImVec2 pos(org.x + x, org.y + y);
            ImGui::SetCursorScreenPos(pos);
            // Tab rename in place (0.74.0): the rail twin of the strip edit —
            // Enter commits, Esc cancels, click-away commits.
            if (tab_rename_active_ && !tab_rename_strip_ && i == tab_rename_index_) {
                if (tab_rename_focus_) {
                    ImGui::SetKeyboardFocusHere();
                    tab_rename_focus_ = false;
                }
                ImGui::SetNextItemWidth(inner);
                if (ImGui::InputText("##tab-rename-rail", &tab_rename_buffer_,
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
                    commit_tab_rename(i);
                } else if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                    cancel_tab_rename();
                } else if (ImGui::IsItemDeactivated()) {
                    commit_tab_rename(i);
                }
                ImGui::PopID();
                y += row_h;
                continue;
            }
            ImGui::InvisibleButton("##rail-tab", ImVec2(inner, row_h));
            const bool hovered = ImGui::IsItemHovered();
            const float e = hover_weight(hovered && !active, reduce_motion_);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) select_tab(i);
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) close_tab(i);
            if (ImGui::BeginPopupContextItem("##tab-menu")) {
                if (ImGui::MenuItem("rename tab...")) rename_tab(i, false);
                if (ImGui::MenuItem("close")) close_tab(i);
                if (tabs_.count() > 1 && ImGui::MenuItem("close other tabs")) {
                    while (tabs_.count() > 1) {
                        const int keep = tabs_.active_index();
                        close_tab(keep == 0 ? 1 : 0);
                    }
                }
                if (tabs_.count() > 1 && ImGui::MenuItem("close all tabs")) {
                    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
                    close_tab(0);
                }
                ImGui::EndPopup();
            }
            const ImU32 bg = active ? theme.color(ThemeField::SurfaceRaised)
                                    : mix(0, theme.color(ThemeField::SurfaceHover), e);
            draw->AddRectFilled(pos, ImVec2(pos.x + inner, pos.y + row_h - 2.0f), bg, 7.0f);
            if (active) {
                draw->AddRectFilled(ImVec2(pos.x + 1.0f, pos.y + 7.0f), ImVec2(pos.x + 4.0f, pos.y + row_h - 9.0f),
                                    theme.color(ThemeField::Accent), 2.0f);
                // Glass sheen across the selected row.
                draw->AddRectFilledMultiColor(ImVec2(pos.x + 6.0f, pos.y), ImVec2(pos.x + inner, pos.y + row_h - 2.0f),
                                              fade(theme.color(ThemeField::Accent), 0.10f),
                                              fade(theme.color(ThemeField::Accent), 0.0f),
                                              fade(theme.color(ThemeField::Accent), 0.0f),
                                              fade(theme.color(ThemeField::Accent), 0.04f));
            }
            // File glyph: a small page with a folded corner.
            const ImVec2 gp(pos.x + 16.0f, pos.y + 15.0f);
            const ImU32 gink = active ? theme.color(ThemeField::Accent)
                                      : mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::TextDim), e);
            draw->AddRect(ImVec2(gp.x - 5.0f, gp.y - 6.0f), ImVec2(gp.x + 5.0f, gp.y + 6.0f), gink, 2.0f, 0, 1.6f);
            draw->AddLine(ImVec2(gp.x - 2.4f, gp.y - 1.0f), ImVec2(gp.x + 2.4f, gp.y - 1.0f), gink, 1.3f);
            draw->AddLine(ImVec2(gp.x - 2.4f, gp.y + 2.0f), ImVec2(gp.x + 1.0f, gp.y + 2.0f), gink, 1.3f);
            draw->PushClipRect(ImVec2(pos.x + 28.0f, pos.y), ImVec2(pos.x + inner - 22.0f, pos.y + row_h), true);
            draw->AddText(ImVec2(pos.x + 30.0f, pos.y + 7.0f),
                          active ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim), tab.name.c_str());
            draw->PopClipRect();
            if (tab.dirty) {
                draw->AddCircleFilled(ImVec2(pos.x + inner - 14.0f, pos.y + 15.0f), 3.0f,
                                      theme.color(ThemeField::Accent));
            }
            ImGui::PopID();
            y += row_h;
            ++visible_tabs;
        }
        (void)visible_tabs;
    }

    if (GetTickCount64() - last_scripts_scan_ > 2500) refresh_workspace_scripts();
    y += 6.0f;
    const int shown_scripts = fx::script_filter_count(workspace_scripts_, filter);
    rail_label(theme, x, y, inner, "WORKSPACE",
               fx::script_filter_label(shown_scripts, static_cast<int>(workspace_scripts_.size()), filter)
                   .c_str());
    y += 22.0f;
    {
        bool any = false;
        for (size_t i = 0; i < workspace_scripts_.size(); ++i) {
            if (org.y + y + 28.0f > rows_bottom) break;
            const auto& script = workspace_scripts_[i];
            if (!fx::script_filter_match(script.relative, filter)) continue;
            any = true;
            ImGui::PushID(static_cast<int>(1000 + i));
            const ImVec2 pos(org.x + x, org.y + y);
            ImGui::SetCursorScreenPos(pos);
            ImGui::InvisibleButton("##rail-ws", ImVec2(inner, 28));
            const bool hovered = ImGui::IsItemHovered();
            const float e = hover_weight(hovered, reduce_motion_);
            if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) open_path(script.path);
            if (hovered) ImGui::SetTooltip("open %s · right click to act", script.relative.c_str());
            if (ImGui::BeginPopupContextItem("##ws-script-menu")) {
                if (ImGui::MenuItem("open")) open_path(script.path);
                const std::wstring copy_path = script.path;
                const std::string copy_name = script.name;
                if (ImGui::MenuItem("run now")) {
                    open_path(copy_path);
                    execute();
                }
                if (ImGui::MenuItem("queue for run")) enqueue_script(script);
                if (ImGui::MenuItem("save")) {
                    open_path(copy_path);
                    save_script(false);
                }
                if (ImGui::MenuItem("copy path")) {
                    const std::string full = inject::wide_to_utf8(copy_path);
                    const std::string clip = fx::script_copy_path(script.relative, full);
                    if (!clip.empty()) {
                        ImGui::SetClipboardText(clip.c_str());
                        push("app", fx::script_copy_toast(script.relative, full));
                    }
                }
                if (ImGui::MenuItem("duplicate")) {
                    std::filesystem::path source(copy_path);
                    std::filesystem::path target = source.parent_path() /
                        (source.stem().wstring() + L"-copy" + source.extension().wstring());
                    for (int n = 2; n < 100 && std::filesystem::exists(target); ++n) {
                        target = source.parent_path() /
                            (source.stem().wstring() + L"-copy" + std::to_wstring(n) +
                             source.extension().wstring());
                    }
                    std::error_code copy_error;
                    if (std::filesystem::copy_file(source, target, copy_error)) {
                        push("app", "duplicated to " + inject::wide_to_utf8(target.filename().wstring()));
                        last_scripts_scan_ = 0;
                    } else {
                        push("error", "could not duplicate the script");
                    }
                }
                if (ImGui::MenuItem(pending_delete_path_ == copy_path ? "delete (click again to confirm)"
                                                                      : "delete")) {
                    if (pending_delete_path_ == copy_path) {
                        std::error_code remove_error;
                        if (std::filesystem::remove(copy_path, remove_error)) {
                            push("app", "deleted " + script.relative);
                            last_scripts_scan_ = 0;
                        } else {
                            push("error", "could not delete " + script.relative);
                        }
                        pending_delete_path_.clear();
                    } else {
                        pending_delete_path_ = copy_path;
                        toast("right click > delete again to confirm", fx::ToastKind::Info, 3200);
                    }
                }
                if (ImGui::MenuItem("rename...")) {
                    rename_path_ = copy_path;
                    rename_buffer_ = copy_name;
                    rename_status_.clear();
                    rename_open_ = true;
                    rename_focus_ = true;
                }
                ImGui::EndPopup();
            }
            draw->AddRectFilled(pos, ImVec2(pos.x + inner, pos.y + 26.0f),
                                mix(0, theme.color(ThemeField::SurfaceHover), e), 7.0f);
            draw->AddRect(ImVec2(pos.x + 14.0f, pos.y + 5.0f), ImVec2(pos.x + 24.0f, pos.y + 17.0f),
                          mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::Accent), e), 2.0f, 0, 1.5f);
            draw->PushClipRect(ImVec2(pos.x + 30.0f, pos.y), ImVec2(pos.x + inner - 4.0f, pos.y + 26.0f), true);
            draw->AddText(ImVec2(pos.x + 32.0f, pos.y + 5.0f),
                          mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e),
                          script.relative.c_str());
            draw->PopClipRect();
            ImGui::PopID();
            y += 28.0f;
        }
        if (workspace_scripts_.empty() || !any) {
            // 0.87.0: the empty line uses the same wording the tests pin, so a
            // filter with no hits names the query instead of a bare blank list.
            const std::string empty_line = workspace_scripts_.empty()
                ? std::string("no .lua scripts yet")
                : fx::script_filter_empty(shown_scripts, filter);
            draw->PushClipRect(ImVec2(org.x + x, org.y + y), ImVec2(org.x + x + inner, org.y + y + 22.0f), true);
            draw->AddText(ImVec2(org.x + x + 2.0f, org.y + y + 2.0f), theme.color(ThemeField::TextFaint),
                          empty_line.c_str());
            draw->PopClipRect();
            y += 22.0f;
        }
    }

    // ---- tools + toggles, pinned to the bottom ---------------------------
    float bottom = org.y + height - 14.0f;
    // Filter chips row for the console.
    const float chip_h = 24.0f;
    const float row_y = bottom - 62.0f;
    draw_caps_label(draw, ImVec2(org.x + x + 2.0f, row_y - 18.0f), theme.color(ThemeField::TextFaint), "OUTPUT", 1.4f);
    auto filter_chip = [&](const char* label, bool& value, ImU32 dot, float at_x) {
        ImGui::PushID(label);
        ImGui::SetCursorScreenPos(ImVec2(org.x + at_x, row_y));
        ImGui::InvisibleButton("##chip", ImVec2(58.0f, chip_h));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) value = !value;
        const float e = hover_weight(hovered, reduce_motion_);
        const ImU32 bg = value ? mix(theme.color(ThemeField::SurfaceRaised), theme.color(ThemeField::SurfaceHover), e)
                               : mix(0, theme.color(ThemeField::SurfaceRaised), 0.5f + 0.5f * e);
        const ImVec2 p(org.x + at_x, row_y);
        draw->AddRectFilled(p, ImVec2(p.x + 58.0f, p.y + chip_h), bg, 12.0f);
        if (value) draw->AddRect(p, ImVec2(p.x + 58.0f, p.y + chip_h), fade(dot, 0.45f), 12.0f, 0, 1.0f);
        draw->AddCircleFilled(ImVec2(p.x + 12.0f, p.y + 12.0f), 3.2f, value ? dot : fade(dot, 0.35f), 14);
        draw->AddText(ImVec2(p.x + 19.0f, p.y + 3.0f),
                      value ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextFaint), label);
        ImGui::PopID();
    };
    {
        const float gap = 2.0f;
        const float cw = 58.0f + gap;
        filter_chip("print", filter_print_, theme.color(ThemeField::TextDim), x);
        filter_chip("warn", filter_warn_, theme.color(ThemeField::Warning), x + cw);
        filter_chip("error", filter_error_, theme.color(ThemeField::Danger), x + cw * 2.0f);
        filter_chip("app", filter_app_, theme.color(ThemeField::Accent), x + cw * 3.0f);
    }

    // Tools: three per row, an icon over a short label, ghost tiles.
    // Focus mode while typing hides the tiles entirely; the output chips and
    // copy/clear stay, they are part of the working surface.
    if (fx::focus_chrome_visible(focus_mode_, editor_focused_)) {
        const char* labels[11] = {"presets", "history", "runs", "hub", "env", "updates",
                                  "autoexec", "autosave", "format", "explorer", "problems"};
        const char* tips[11] = {"save or apply workspace presets", "edit history · size before and after · repeat",
                                "run queue history · duration and retry", "script hub: RoScripts and ScriptBlox",
                                "environment: which executor functions the core provides",
                                "check for a newer release", "auto-execute workspace scripts on attach",
                                "autosave tabs with a file path", "format the tab before save and autosave",
                                "instance explorer: services and children of the game",
                                "problems: warnings and errors in the output"};
        const bool lit_state[11] = {false, false, false, false, false, false,
                                    autoexec_enabled_, autosave_enabled_, format_on_save_, false, false};
        const float bh = 46.0f;
        const float gap = 6.0f;
        const float bw = (inner - gap * 2.0f) / 3.0f;
        const float bw2 = (inner - gap) * 0.5f;
        const float grid_h = bh * 4.0f + gap * 3.0f;
        float ty = row_y - 18.0f - 8.0f - grid_h;
        for (int i = 0; i < 11; ++i) {
            const bool wide = i >= 9;
            const int col = wide ? (i - 9) : (i % 3);
            const float tile_w = wide ? bw2 : bw;
            const float bx = org.x + x + static_cast<float>(col) * (tile_w + gap);
            ImGui::PushID(3000 + i);
            ImGui::SetCursorScreenPos(ImVec2(bx, ty));
            ImGui::InvisibleButton("##tool", ImVec2(tile_w, bh));
            const bool hovered = ImGui::IsItemHovered();
            const float e = hover_weight(hovered, reduce_motion_);
            const bool lit = lit_state[i];
            if (ImGui::IsItemClicked()) {
                switch (i) {
                case 0: open_presets(); break;
                case 1: open_history(); break;
                case 2: open_queue_history(); break;
                case 3: open_hub(); break;
                case 4: env_open_ = true; break;
                case 5: updates_open_ = true; break;
                case 6:
                    autoexec_enabled_ = !autoexec_enabled_;
                    touch_state();
                    push("app", std::string("autoexec ") + (autoexec_enabled_ ? "on" : "off"));
                    break;
                case 7:
                    autosave_enabled_ = !autosave_enabled_;
                    touch_state();
                    push("app", std::string("autosave ") + (autosave_enabled_ ? "on" : "off"));
                    break;
                case 8:
                    format_on_save_ = !format_on_save_;
                    touch_state();
                    push("app", std::string("format on save ") + (format_on_save_ ? "on" : "off"));
                    break;
                case 9:
                    explorer_open_ = true;
                    problems_open_ = false;
                    break;
                case 10:
                    problems_open_ = true;
                    explorer_open_ = false;
                    break;
                }
            }
            if (hovered) {
                if (i == 6 || i == 7 || i == 8)
                    ImGui::SetTooltip("%s · %s", tips[i], lit ? "on" : "off");
                else
                    ImGui::SetTooltip("%s", tips[i]);
            }
            const ImVec2 t0(bx, ty);
            const ImVec2 t1(bx + tile_w, ty + bh);
            const ImU32 bg = lit ? fade(theme.color(ThemeField::Accent), 0.10f + 0.08f * e)
                                 : mix(theme.color(ThemeField::Surface), theme.color(ThemeField::SurfaceRaised), e);
            draw->AddRectFilled(t0, t1, bg, 8.0f);
            if (lit) {
                draw->AddRectFilledMultiColor(ImVec2(t0.x + 1.0f, t0.y + 1.0f), ImVec2(t1.x - 1.0f, t0.y + bh * 0.55f),
                                              fade(theme.color(ThemeField::Accent), 0.13f),
                                              fade(theme.color(ThemeField::Accent), 0.0f),
                                              fade(theme.color(ThemeField::Accent), 0.0f),
                                              fade(theme.color(ThemeField::Accent), 0.0f));
                draw->AddRect(t0, t1, fade(theme.color(ThemeField::Accent), 0.38f), 8.0f, 0, 1.0f);
            } else if (e > 0.02f) {
                draw->AddRect(t0, t1, fade(theme.color(ThemeField::BorderStrong), e), 8.0f, 0, 1.0f);
            }
            const ImU32 ink = lit ? theme.color(ThemeField::Accent)
                                  : mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::Text), 0.35f + 0.65f * e);
            draw_tool_icon(draw, ImVec2(bx + tile_w * 0.5f, ty + 16.0f), ink, i);
            const float lw = ImGui::CalcTextSize(labels[i]).x;
            draw->AddText(ImVec2(bx + (tile_w - lw) * 0.5f, ty + 29.0f),
                          lit ? theme.color(ThemeField::Text) : mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::TextDim), 0.4f + 0.6f * e),
                          labels[i]);
            ImGui::PopID();
            if (i == 2 || i == 5 || i == 8 || i == 10) ty += bh + gap;
        }
    }

    // Copy / clear output.
    {
        const float bw = (inner - 6.0f) * 0.5f;
        ImGui::SetCursorScreenPos(ImVec2(org.x + x, bottom - 32.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Button));
        if (ImGui::Button("copy output", ImVec2(bw, 30))) {
            std::string text;
            {
                std::lock_guard lock(console_mutex_);
                for (const auto& line : console_) text += "[" + line.level + "] " + line.text + "\n";
            }
            ImGui::SetClipboardText(text.c_str());
            push("app", "output copied");
        }
        ImGui::SameLine(0, 6);
        if (ImGui::Button("clear output", ImVec2(bw, 30))) {
            std::lock_guard lock(console_mutex_);
            console_.clear();
        }
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Tab strip

void App::draw_tab_strip() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##tabs", ImVec2(0, kTabsHeight), false, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 org = ImGui::GetWindowPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetWindowWidth();
    const bool compact = width < 760.0f;
    const float controls_width = compact ? 190.0f : 258.0f;

    draw->AddRectFilled(ImVec2(org.x, org.y + kTabsHeight - 1.0f), ImVec2(org.x + width, org.y + kTabsHeight),
                        theme.color(ThemeField::Border));

    float x = 8.0f;
    const float tab_top = 7.0f;
    const float tab_h = kTabsHeight - 7.0f;
    for (int i = 0; i < static_cast<int>(tabs_.count()); ++i) {
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        const bool active = i == tabs_.active_index();
        const float tab_width = compact
            ? std::clamp(ImGui::CalcTextSize(tab.name.c_str()).x + 44.0f, 84.0f, 132.0f)
            : std::clamp(ImGui::CalcTextSize(tab.name.c_str()).x + 62.0f, 124.0f, 236.0f);
        if (x + tab_width > width - controls_width - 40.0f) break;
        ImGui::PushID(i);
        const ImVec2 pos(org.x + x, org.y + tab_top);
        ImGui::SetCursorScreenPos(pos);
        // Tab rename in place (0.74.0): the renaming tab renders an inline
        // edit instead of the usual button + painted label. Enter commits
        // (an all-whitespace candidate keeps the old name), Esc cancels, a
        // click away commits like the modals do.
        if (tab_rename_active_ && tab_rename_strip_ && i == tab_rename_index_) {
            if (tab_rename_focus_) {
                ImGui::SetKeyboardFocusHere();
                tab_rename_focus_ = false;
            }
            ImGui::SetNextItemWidth(tab_width);
            if (ImGui::InputText("##tab-rename", &tab_rename_buffer_,
                                 ImGuiInputTextFlags_EnterReturnsTrue)) {
                commit_tab_rename(i);
            } else if (ImGui::IsItemFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                cancel_tab_rename();
            } else if (ImGui::IsItemDeactivated()) {
                commit_tab_rename(i);
            }
            ImGui::PopID();
            x += tab_width + 4.0f;
            continue;
        }
        ImGui::InvisibleButton("##tab", ImVec2(tab_width, tab_h));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            if (ImGui::GetIO().MousePos.x > pos.x + tab_width - 24.0f) {
                close_tab(i);
                ImGui::PopID();
                break;
            }
            select_tab(i);
        }
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) close_tab(i);
        if (ImGui::BeginPopupContextItem("##tab-menu")) {
            if (ImGui::MenuItem("rename tab...")) rename_tab(i, true);
            if (ImGui::MenuItem("close")) close_tab(i);
            ImGui::EndPopup();
        }
        const float e = hover_weight(hovered && !active, reduce_motion_);
        if (active) {
            draw->AddRectFilled(pos, ImVec2(pos.x + tab_width, pos.y + tab_h), theme.color(ThemeField::Background),
                                8.0f, ImDrawFlags_RoundCornersTop);
            draw->AddRectFilled(ImVec2(pos.x + 10.0f, pos.y), ImVec2(pos.x + tab_width - 10.0f, pos.y + 2.0f),
                                theme.color(ThemeField::Accent), 1.0f);
        } else {
            draw->AddRectFilled(pos, ImVec2(pos.x + tab_width, pos.y + tab_h - 4.0f),
                                mix(0, theme.color(ThemeField::SurfaceRaised), e), 7.0f);
        }
        draw->PushClipRect(pos, ImVec2(pos.x + tab_width - 32.0f, pos.y + tab_h), true);
        draw->AddText(ImVec2(pos.x + 13.0f, pos.y + (tab_h - ImGui::GetFontSize()) * 0.5f),
                      active ? theme.color(ThemeField::Text)
                             : mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::TextDim), 0.4f + 0.6f * e),
                      tab.name.c_str());
        draw->PopClipRect();
        // Unsaved-changes dot (0.78.0): the visibility decision rides the
        // pure helper — a pinned tab keeps its dot (pin bar left, dot
        // right), an overflowing label hides it, a rename hides it too.
        const bool dot_overflow = dots::tab_dot_overflows(ImGui::CalcTextSize(tab.name.c_str()).x, tab_width);
        const bool dot_renaming = tab_rename_active_ && tab_rename_strip_ && i == tab_rename_index_;
        if (dots::tab_dot_visible(tab.dirty, tab.pinned, dot_renaming, dot_overflow)) {
            draw->AddCircleFilled(ImVec2(pos.x + tab_width - 31.0f, pos.y + tab_h * 0.5f), 3.0f,
                                  theme.color(ThemeField::Accent));
        }
        if (hovered || active) {
            const ImVec2 cc(pos.x + tab_width - 15.0f, pos.y + tab_h * 0.5f);
            draw->AddCircleFilled(cc, 9.0f, hovered ? theme.color(ThemeField::SurfaceHover) : 0);
            draw_close(draw, cc, active ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::TextFaint));
        }
        ImGui::PopID();
        x += tab_width + 4.0f;
    }

    // "+" new tab.
    {
        ImGui::SetCursorScreenPos(ImVec2(org.x + x, org.y + tab_top));
        ImGui::PushID("##newtab");
        float e = 0.0f;
        float bg = 0.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (icon_button("##plus", ImVec2(30, tab_h - 2.0f), e, reduce_motion_, bg)) new_tab();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("new tab · Ctrl+N");
        draw->AddRectFilled(pos, ImVec2(pos.x + 30, pos.y + tab_h - 2.0f),
                            mix(0, theme.color(ThemeField::SurfaceRaised), e), 7.0f);
        const ImU32 ink = mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Accent), e);
        draw->AddLine(ImVec2(pos.x + 10.0f, pos.y + (tab_h - 2.0f) * 0.5f),
                      ImVec2(pos.x + 20.0f, pos.y + (tab_h - 2.0f) * 0.5f), ink, 1.9f);
        draw->AddLine(ImVec2(pos.x + 15.0f, pos.y + (tab_h - 2.0f) * 0.5f - 5.0f),
                      ImVec2(pos.x + 15.0f, pos.y + (tab_h - 2.0f) * 0.5f + 5.0f), ink, 1.9f);
        ImGui::PopID();
        x += 40.0f;
    }
    if (!compact && width > 980.0f) {
        draw->AddText(ImVec2(org.x + x, org.y + 15.0f), theme.color(ThemeField::TextFaint),
                      "ctrl+n new · ctrl+w close · ctrl+p files");
    }

    // Right cluster: run (primary), open, save.
    const float btn_y = 8.0f;
    const float run_w = compact ? 62.0f : 92.0f;
    const float file_w = compact ? 54.0f : 70.0f;
    {
        const float rx = width - controls_width + 12.0f;
        const ImVec2 pos(org.x + rx, org.y + btn_y);
        ImGui::SetCursorScreenPos(pos);
        const bool disabled = executing_.load();
        ImGui::PushID("##run");
        ImGui::BeginDisabled(disabled);
        ImGui::InvisibleButton("##run-btn", ImVec2(run_w, 28));
        const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
        const bool held = ImGui::IsItemActive();
        if (ImGui::IsItemClicked() && !disabled) execute();
        ImGui::EndDisabled();
        const ImU32 base = disabled ? fade(theme.color(ThemeField::Accent), 0.35f) : theme.color(ThemeField::Accent);
        const ImU32 fill = held ? fade(base, 0.82f) : hovered ? theme.color(ThemeField::AccentHover) : base;
        draw->AddRectFilled(pos, ImVec2(pos.x + run_w, pos.y + 28), fill, 8.0f);
        const ImU32 ink = theme.color(ThemeField::AccentText);
        draw_play(draw, ImVec2(pos.x + 15.0f, pos.y + 14.0f), ink);
        const std::string label = executing_.load() ? "run..." : (compact ? "run" : "run  F5");
        draw->AddText(ImVec2(pos.x + 25.0f, pos.y + 5.0f), ink, label.c_str());
        if (hovered && !disabled) ImGui::SetTooltip("run the active script (F5)");
        ImGui::PopID();
    }
    auto ghost = [&](const char* id, const char* label, float w, float dx, int icon) -> bool {
        ImGui::PushID(id);
        const ImVec2 pos(org.x + dx, org.y + btn_y);
        ImGui::SetCursorScreenPos(pos);
        float e = 0.0f;
        float bg = 0.0f;
        const bool clicked = icon_button(id, ImVec2(w, 28), e, reduce_motion_, bg);
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 28),
                            mix(theme.color(ThemeField::SurfaceRaised), theme.color(ThemeField::SurfaceHover), e), 8.0f);
        const ImU32 ink = mix(theme.color(ThemeField::TextDim), theme.color(ThemeField::Text), e);
        if (icon == 1) draw_folder(draw, ImVec2(pos.x + 15.0f, pos.y + 14.0f), ink);
        if (icon == 2) draw_save(draw, ImVec2(pos.x + 15.0f, pos.y + 14.0f), ink);
        if (icon != 0 && !compact) draw->AddText(ImVec2(pos.x + 26.0f, pos.y + 5.0f), ink, label);
        if (icon == 0) {
            const float lw = ImGui::CalcTextSize(label).x;
            draw->AddText(ImVec2(pos.x + (w - lw) * 0.5f, pos.y + 5.0f), ink, label);
        }
        ImGui::PopID();
        return clicked;
    };
    const float rx = width - controls_width + 12.0f;
    if (ghost("##open", "open", file_w, rx + run_w + 6.0f, 1)) open_script();
    if (ghost("##save", "save", file_w, rx + run_w + 6.0f + file_w + 6.0f, 2)) save_script(false);

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Output console

void App::draw_console() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##console", ImVec2(0, console_height_), false, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 org = ImGui::GetWindowPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetWindowWidth();
    const float height = ImGui::GetWindowHeight();

    draw->AddRectFilled(ImVec2(org.x, org.y), ImVec2(org.x + width, org.y + 1.0f), theme.color(ThemeField::Border));
    // Accent tick on the left edge of the console header.
    draw->AddRectFilled(ImVec2(org.x + 14.0f, org.y + 13.0f), ImVec2(org.x + 17.0f, org.y + 24.0f),
                        theme.color(ThemeField::Accent), 1.5f);
    draw_terminal(draw, ImVec2(org.x + 30.0f, org.y + 18.5f), theme.color(ThemeField::Accent));
    draw_caps_label(draw, ImVec2(org.x + 43.0f, org.y + 11.0f), theme.color(ThemeField::TextDim), "OUTPUT", 1.4f);

    size_t total = 0;
    size_t warn_count = 0;
    size_t error_count = 0;
    {
        std::lock_guard lock(console_mutex_);
        for (const auto& line : console_) {
            ++total;
            if (line.level == "warn") ++warn_count;
            if (line.level == "error") ++error_count;
        }
    }
    {
        const std::string count_text = std::to_string(total) + (total == 1 ? " line" : " lines");
        draw->AddText(ImVec2(org.x + 122.0f, org.y + 10.0f), theme.color(ThemeField::TextFaint), count_text.c_str());
        float cx = org.x + 122.0f + ImGui::CalcTextSize(count_text.c_str()).x + 10.0f;
        const bool roomy = width >= 620.0f;
        if (!roomy && width >= 500.0f) {
            // Compact header: one "N problems" pill instead of two that would overlap the actions.
            if (warn_count + error_count > 0) {
                const std::string t = std::to_string(warn_count + error_count) + (warn_count + error_count == 1 ? " problem" : " problems");
                const ImU32 ink = error_count ? theme.color(ThemeField::Danger) : theme.color(ThemeField::Warning);
                draw->AddRectFilled(ImVec2(cx, org.y + 9.0f), ImVec2(cx + ImGui::CalcTextSize(t.c_str()).x + 14.0f, org.y + 28.0f),
                                    fade(ink, 0.15f), 9.0f);
                draw->AddText(ImVec2(cx + 7.0f, org.y + 10.5f), ink, t.c_str());
            }
        }
        if (roomy && warn_count) {
            const std::string t = std::to_string(warn_count) + " warn";
            draw->AddRectFilled(ImVec2(cx, org.y + 9.0f), ImVec2(cx + ImGui::CalcTextSize(t.c_str()).x + 14.0f, org.y + 28.0f),
                                fade(theme.color(ThemeField::Warning), 0.14f), 9.0f);
            draw->AddText(ImVec2(cx + 7.0f, org.y + 10.5f), theme.color(ThemeField::Warning), t.c_str());
            cx += ImGui::CalcTextSize(t.c_str()).x + 20.0f;
        }
        if (roomy && error_count) {
            const std::string t = std::to_string(error_count) + " error" + (error_count == 1 ? "" : "s");
            draw->AddRectFilled(ImVec2(cx, org.y + 9.0f), ImVec2(cx + ImGui::CalcTextSize(t.c_str()).x + 14.0f, org.y + 28.0f),
                                fade(theme.color(ThemeField::Danger), 0.16f), 9.0f);
            draw->AddText(ImVec2(cx + 7.0f, org.y + 10.5f), theme.color(ThemeField::Danger), t.c_str());
        }
    }

    // Problems chip: show only warnings and errors while lit.
    static bool problems_only = false;
    {
        const size_t problems = warn_count + error_count;
        const std::string label = "problems " + std::to_string(problems);
        const float w = ImGui::CalcTextSize(label.c_str()).x + 26.0f;
        const std::string counts = std::to_string(total) + (total == 1 ? " line" : " lines");
        float lx = org.x + 122.0f + ImGui::CalcTextSize(counts.c_str()).x + 10.0f;
        if (warn_count) lx += ImGui::CalcTextSize((std::to_string(warn_count) + " warn").c_str()).x + 20.0f;
        if (error_count) lx += ImGui::CalcTextSize((std::to_string(error_count) + " error" + (error_count == 1 ? "" : "s")).c_str()).x + 20.0f;
        lx += 6.0f;
        if (width > 760.0f && lx + w < org.x + width - 220.0f) {
            ImGui::PushID("##problems-chip");
            const ImVec2 pos(lx, org.y + 9.0f);
            ImGui::SetCursorScreenPos(pos);
            float e = 0.0f;
            float bg = 0.0f;
            if (icon_button("##problems", ImVec2(w, 20), e, reduce_motion_, bg, problems_only)) problems_only = !problems_only;
            const ImU32 fill = problems_only ? fade(theme.color(ThemeField::Accent), 0.16f)
                                             : mix(0, theme.color(ThemeField::SurfaceRaised), e);
            draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 20), fill, 10.0f);
            if (problems_only) draw->AddRect(pos, ImVec2(pos.x + w, pos.y + 20), fade(theme.color(ThemeField::Accent), 0.5f), 10.0f, 0, 1.0f);
            draw->AddCircleFilled(ImVec2(pos.x + 11.0f, pos.y + 10.0f), 2.8f,
                                  problems ? (error_count ? theme.color(ThemeField::Danger) : theme.color(ThemeField::Warning))
                                           : theme.color(ThemeField::TextFaint), 12);
            draw->AddText(ImVec2(pos.x + 18.0f, pos.y + 2.5f),
                          problems_only ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextDim), label.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("show only warnings and errors");
            ImGui::PopID();
        }
    }

    // Header actions, right aligned: follow chip, save, clear.
    auto header_btn = [&](const char* id, const char* label, float w, float right_edge, bool lit) -> bool {
        ImGui::PushID(id);
        const ImVec2 pos(org.x + right_edge - w, org.y + 9.0f);
        ImGui::SetCursorScreenPos(pos);
        float e = 0.0f;
        float bg = 0.0f;
        const bool clicked = icon_button(id, ImVec2(w, 22), e, reduce_motion_, bg, lit);
        const ImU32 fill = lit ? fade(theme.color(ThemeField::Accent), 0.14f)
                               : mix(0, theme.color(ThemeField::SurfaceRaised), e);
        draw->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 22), fill, 7.0f);
        const ImU32 ink = lit ? theme.color(ThemeField::Accent)
                              : mix(theme.color(ThemeField::TextFaint), theme.color(ThemeField::Text), e);
        if (lit) {
            draw->AddLine(ImVec2(pos.x + 7.0f, pos.y + 11.0f), ImVec2(pos.x + 10.0f, pos.y + 14.0f), ink, 1.8f);
            draw->AddLine(ImVec2(pos.x + 10.0f, pos.y + 14.0f), ImVec2(pos.x + 15.0f, pos.y + 7.0f), ink, 1.8f);
            draw->AddText(ImVec2(pos.x + 19.0f, pos.y + 3.0f), ink, label);
        } else {
            const float lw = ImGui::CalcTextSize(label).x;
            draw->AddText(ImVec2(pos.x + (w - lw) * 0.5f, pos.y + 3.0f), ink, label);
        }
        ImGui::PopID();
        return clicked;
    };
    {
        float rx = width - 10.0f;
        if (header_btn("##clear", "clear", 52.0f, rx, false)) {
            std::lock_guard lock(console_mutex_);
            console_.clear();
        }
        rx -= 58.0f;
        if (header_btn("##save", "save", 46.0f, rx, false)) save_console_output();
        rx -= 52.0f;
        if (header_btn("##follow", "follow", 68.0f, rx, follow_)) follow_ = !follow_;
    }

    // Log well.
    const float well_top = 36.0f;
    const ImVec2 well(org.x + 10.0f, org.y + well_top);
    const ImVec2 well_max(org.x + width - 10.0f, org.y + height - 8.0f);
    if (well_max.y > well.y + 10.0f) {
        draw->AddRectFilled(well, well_max, theme.color(ThemeField::Background), 8.0f);
        draw->AddRect(well, well_max, fade(theme.color(ThemeField::Border), 0.7f), 8.0f, 0, 1.0f);
    }
    ImGui::SetCursorScreenPos(ImVec2(well.x + 1.0f, well.y + 6.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##log", ImVec2(std::max(10.0f, well_max.x - well.x - 10.0f), std::max(10.0f, well_max.y - well.y - 8.0f)),
                      false);
    if (mono) ImGui::PushFont(mono, 0.0f);
    {
        std::lock_guard lock(console_mutex_);
        for (const auto& line : console_) {
            const bool visible = (line.level == "print" && filter_print_) ||
                                 (line.level == "warn" && filter_warn_) ||
                                 (line.level == "error" && filter_error_) ||
                                 (line.level != "print" && line.level != "warn" && line.level != "error" &&
                                  filter_app_);
            if (problems_only && line.level != "warn" && line.level != "error") continue;
            if (!visible) continue;
            const ImU32 lc = level_color(theme, line.level);
            const ImVec2 lp = ImGui::GetCursorScreenPos();
            ImDrawList* ld = ImGui::GetWindowDrawList();
            ld->AddCircleFilled(ImVec2(lp.x + 5.0f, lp.y + 9.0f), 2.6f, lc, 12);
            ld->AddText(ImVec2(lp.x + 14.0f, lp.y), theme.color(ThemeField::TextFaint), line.time.c_str());
            const float tw = ImGui::CalcTextSize(line.time.c_str()).x;
            ld->AddText(ImVec2(lp.x + 14.0f + tw + 12.0f, lp.y), lc, line.text.c_str());
            ImGui::Dummy(ImVec2(4.0f, ImGui::GetTextLineHeight() + 2.0f));
        }
    }
    if (follow_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) ImGui::SetScrollHereY(1.0f);
    if (mono) ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Status strip

void App::draw_status_bar() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##status", ImVec2(0, kStatusHeight), false, ImGuiWindowFlags_NoScrollbar);
    const ImVec2 org = ImGui::GetWindowPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float bar_width = ImGui::GetWindowWidth();
    const bool compact_status = bar_width < 760.0f;
    // Word-count popover (0.77.0): per-frame segment state. `live` means the
    // segment was drawn this frame; `toggle` records a same-frame segment
    // click so the click-away check below never re-closes what it just opened.
    bool wc_popover_live = false;
    bool wc_popover_toggle = false;
    draw->AddRectFilled(ImVec2(org.x, org.y), ImVec2(org.x + bar_width, org.y + 1.0f), theme.color(ThemeField::Border));
    draw->AddRectFilledMultiColor(ImVec2(org.x, org.y), ImVec2(org.x + kRailWidth, org.y + 2.0f),
                                  fade(theme.color(ThemeField::Accent), 0.55f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.0f),
                                  fade(theme.color(ThemeField::Accent), 0.45f));

    Session copy;
    std::string result;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
        result = last_result_;
    }
    std::string offsets_line;
    {
        std::lock_guard lock(console_mutex_);
        offsets_line = offsets_line_;
    }
    const bool offsets_bad = offsets_line.find("not attaching") != std::string::npos ||
                             offsets_line.find("unknown") != std::string::npos ||
                             offsets_line.find("incomplete") != std::string::npos;
    const bool live = connected_.load();
    const bool attaching_wait = wait_started_ != 0;
    const bool attaching_core = pending_core_pid_ != 0;
    const ImU32 state = live ? theme.color(ThemeField::Success)
                             : (attaching_wait || attaching_core) ? theme.color(ThemeField::Warning)
                                                                  : theme.color(ThemeField::TextFaint);
    float x = 14.0f;
    const float cy = org.y + kStatusHeight * 0.5f;
    if (!live && (attaching_wait || attaching_core)) {
        draw_spinner(draw, ImVec2(org.x + x + 3.0f, cy), 5.4f, state, 1.7f, reduce_motion_);
    } else {
        draw->AddCircleFilled(ImVec2(org.x + x + 3.0f, cy), 3.8f, state, 14);
        if (live) draw->AddCircle(ImVec2(org.x + x + 3.0f, cy), 6.2f, fade(state, 0.35f), 16, 1.4f);
    }
    x += 14.0f;

    auto text_w = [](const std::string& t) { return ImGui::CalcTextSize(t.c_str()).x; };
    auto put = [&](const std::string& t, ImU32 ink) {
        draw->AddText(ImVec2(org.x + x, org.y + (kStatusHeight - ImGui::GetFontSize()) * 0.5f - 1.0f), ink, t.c_str());
        x += text_w(t);
    };
    auto sep = [&]() {
        x += 9.0f;
        draw->AddRectFilled(ImVec2(org.x + x, org.y + 9.0f), ImVec2(org.x + x + 1.0f, org.y + kStatusHeight - 9.0f),
                            theme.color(ThemeField::Border), 0.0f);
        x += 10.0f;
    };

    if (live) {
        put("attached · pid " + std::to_string(copy.pid) + " · " + (copy.mode.empty() ? "core" : copy.mode),
            theme.color(ThemeField::TextDim));
    } else {
        // The sandbox is only the fallback state. While a real attach is in
        // progress, or a loaded game is waiting for the attach click, the bar
        // must say so instead of telling the player to run in the sandbox.
        if (attaching_wait || attaching_core) {
            const std::string line =
                attaching_wait
                    ? inject::wait_line(inject::wait_remaining_ms(
                          static_cast<int>(GetTickCount64() - wait_started_)))
                    : "attaching · waiting for core · " +
                          std::to_string(std::max<int>(
                              0, 45 - static_cast<int>((GetTickCount64() - pending_core_at_) / 1000))) +
                          "s";
            put(line, theme.color(ThemeField::Warning));
        } else {
            put("disconnected", theme.color(ThemeField::TextFaint));
            if (!compact_status) {
                x += 6.0f;
                if (inject::game_loaded(targets_)) {
                    put("game detected - press attach", theme.color(ThemeField::TextDim));
                } else {
                    put("F5 runs in the sandbox", theme.color(ThemeField::TextFaint));
                }
            } else if (offsets_bad) {
                x += 6.0f;
                put("no offsets", theme.color(ThemeField::Warning));
            }
        }
    }

    // Compact bar: the uptime rides right after the state, no separators.
    if (compact_status) {
        x += 6.0f;
        put(fx::uptime_status_line(GetTickCount64() - process_start_tick_),
            theme.color(ThemeField::TextFaint));
    }

    if (!compact_status) {
        if (!offsets_line.empty()) {
            sep();
            put(offsets_line, offsets_bad ? theme.color(ThemeField::Warning)
                                          : theme.color(ThemeField::TextDim));
        }
        if (!result.empty()) {
            sep();
            put(result, theme.color(ThemeField::TextDim));
        }
        const int active = tabs_.active_index();
        if (active >= 0 && active < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(active);
            const TextEditor::Coordinates cursor = editor.GetCursorPosition();
            sep();
            put("ln " + std::to_string(cursor.mLine + 1) + ", col " + std::to_string(cursor.mColumn + 1),
                theme.color(ThemeField::TextFaint));
            // Column-80 ruler chip: warning tint only when the active line
            // crosses the ruler (tabs count as 4, whitespace-only lines never
            // mark). Pure maths lives in ui/line_ruler.hpp.
            if (ruler::ruler_mark(editor.GetCurrentLineText())) {
                x += 6.0f;
                put("col 80", theme.color(ThemeField::Warning));
            }
            if (editor.HasSelection()) {
                x += 6.0f;
                put("sel " + std::to_string(editor.GetSelectedText().size()), theme.color(ThemeField::TextFaint));
            }
            const std::string document = editor.GetText();
            x += 6.0f;
            put(document.find("\r\n") != std::string::npos ? "crlf" : "lf", theme.color(ThemeField::TextFaint));
            const std::string encoding_badge = encoding::status_badge(document);
            if (!encoding_badge.empty()) {
                x += 6.0f;
                put(encoding_badge, theme.color(ThemeField::Accent));
            }
            const EditorTab& tab = tabs_.items()[static_cast<size_t>(active)];
            const size_t marks = cae::bookmarks::inside(tab.bookmarks, editor.GetTotalLines()).size();
            if (marks > 0) {
                x += 6.0f;
                put("bm " + std::to_string(marks), theme.color(ThemeField::Accent));
            }
            // Live word/char count of the active buffer; nothing drawn on
            // empty. Word-count popover (0.77.0): the segment is clickable —
            // it opens the detail counts above the bar.
            const std::string words_segment = fx::word_count_segment(document);
            if (!words_segment.empty()) {
                x += 6.0f;
                const float seg_x = x;
                put(words_segment, theme.color(ThemeField::TextFaint));
                wc_popover_x_ = org.x + seg_x;
                wc_popover_w_ = text_w(words_segment);
                wc_popover_live = true;
                ImGui::PushID("##wc-seg");
                ImGui::SetCursorScreenPos(ImVec2(org.x + seg_x, org.y + 3.0f));
                if (ImGui::InvisibleButton("##wcseg", ImVec2(wc_popover_w_, kStatusHeight - 6.0f))) {
                    wc_popover_open_ = !wc_popover_open_;
                    wc_popover_toggle = true;
                }
                const bool seg_hover = ImGui::IsItemHovered();
                if (seg_hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                // A hairline underline marks the segment as clickable; it
                // warms up on hover or while the popover is open. Plain
                // show/hide — reduced motion changes nothing.
                draw->AddRectFilled(ImVec2(org.x + seg_x, org.y + kStatusHeight - 6.0f),
                                    ImVec2(org.x + seg_x + wc_popover_w_, org.y + kStatusHeight - 5.0f),
                                    fade(theme.color(ThemeField::Accent),
                                         (seg_hover || wc_popover_open_) ? 0.55f : 0.0f));
                ImGui::PopID();
            }
        }
        const std::string queue_text = cae::runqueue::progress_text(run_queue_);
        if (!queue_text.empty()) {
            sep();
            put(queue_text, theme.color(ThemeField::Accent));
        }
        // Session uptime since the workspace process started: ambient state,
        // never a toast.
        sep();
        put(fx::uptime_status_line(GetTickCount64() - process_start_tick_),
            theme.color(ThemeField::TextFaint));
    }

    // Right: backup-now pill, shortcuts hint and version pill (opens the
    // updates panel).
    {
        const std::string ver = std::string("v") + version();
        const float vw = ImGui::CalcTextSize(ver.c_str()).x + 16.0f;
        const char* backup_label = fx::backup_now_button_text();
        const float bw = ImGui::CalcTextSize(backup_label).x + 16.0f;
        const float vx = bar_width - vw - 10.0f;
        const float bx = vx - bw - 8.0f;
        ImGui::PushID("##status-backup");
        const ImVec2 bpos(org.x + bx, org.y + 4.0f);
        ImGui::SetCursorScreenPos(bpos);
        float be = 0.0f;
        float bbg = 0.0f;
        if (icon_button("##backup-now", ImVec2(bw, 22), be, reduce_motion_, bbg)) backup_now();
        draw->AddRectFilled(bpos, ImVec2(bpos.x + bw, bpos.y + 22),
                            mix(fade(theme.color(ThemeField::Accent), 0.08f), fade(theme.color(ThemeField::Accent), 0.22f), be),
                            8.0f);
        draw->AddText(ImVec2(bpos.x + 8.0f, bpos.y + 3.0f), theme.color(ThemeField::Text), backup_label);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("save the active buffer now, like ctrl+s");
        ImGui::PopID();
        ImGui::PushID("##status-version");
        const ImVec2 pos(org.x + vx, org.y + 4.0f);
        ImGui::SetCursorScreenPos(pos);
        float e = 0.0f;
        float bg = 0.0f;
        if (icon_button("##ver", ImVec2(vw, 22), e, reduce_motion_, bg)) updates_open_ = true;
        draw->AddRectFilled(pos, ImVec2(pos.x + vw, pos.y + 22),
                            mix(fade(theme.color(ThemeField::Accent), 0.08f), fade(theme.color(ThemeField::Accent), 0.22f), e),
                            8.0f);
        draw->AddText(ImVec2(pos.x + 8.0f, pos.y + 3.0f), theme.color(ThemeField::Accent), ver.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("check for updates");
        ImGui::PopID();

        if (!compact_status) {
            const char* hint = bar_width >= 1340.0f
                                   ? "F5 run · Ctrl+S save · Ctrl+G line · Ctrl+P files · Ctrl+Space complete · Ctrl+= zoom"
                                   : bar_width >= 1160.0f ? "F5 run · Ctrl+P files · Ctrl+Space complete"
                                                          : "F5 run · Ctrl+P files";
            const float hw = ImGui::CalcTextSize(hint).x;
            const float hx = bx - hw - 16.0f;
            const bool hint_drawn = hx > x + 12.0f;
            if (hint_drawn) {
                draw->AddText(ImVec2(org.x + hx, org.y + (kStatusHeight - ImGui::GetFontSize()) * 0.5f - 1.0f),
                              theme.color(ThemeField::TextFaint), hint);
            }
            // Zoom badge (0.78.0): a tiny percentage chip while the font
            // ladder sits off 100 %, held two seconds after the last zoom
            // change, then faded over the tail. Rides left of the hint —
            // the strip's only zoom reference is the Ctrl+= it names.
            // Reduced motion is a plain show/hide. The compact bar skips it.
            const std::string zoom_label = fx::zoom_percent_label(font_size_);
            const ULONGLONG zoom_now = GetTickCount64();
            if (!zoom_label.empty() && fx::zoom_badge_visible(zoom_badge_born_, zoom_now)) {
                const float zw = ImGui::CalcTextSize(zoom_label.c_str()).x + 14.0f;
                const float zx = (hint_drawn ? hx : bx) - zw - 12.0f;
                if (zx > x + 12.0f) {
                    const float alpha = fx::zoom_badge_alpha(zoom_badge_born_, zoom_now, reduce_motion_);
                    const ImVec2 zpos(org.x + zx, org.y + 4.0f);
                    draw->AddRectFilled(zpos, ImVec2(zpos.x + zw, zpos.y + 22),
                                        fade(theme.color(ThemeField::Accent), 0.14f * alpha), 8.0f);
                    draw->AddText(ImVec2(zpos.x + 7.0f, zpos.y + 3.0f),
                                  fade(theme.color(ThemeField::Accent), 0.95f * alpha), zoom_label.c_str());
                }
            }
        }
    }

    // Word-count popover (0.77.0): the detail counts above the clicked
    // segment. The segment only exists over a non-empty buffer — an empty
    // one closes the popover; a click anywhere else closes it too. The
    // window sits flush above the status bar, clamped inside the viewport.
    if (wc_popover_open_ && !wc_popover_live) wc_popover_open_ = false;
    if (wc_popover_open_) {
        const int wc_active = tabs_.active_index();
        const std::string wc_document =
            wc_active >= 0 && wc_active < static_cast<int>(editors_.size())
                ? editor_at(wc_active).GetText()
                : std::string();
        const std::vector<std::pair<std::string, std::string>> wc_rows =
            fx::wc_popover_rows(wc_document);
        if (wc_rows.empty()) {
            wc_popover_open_ = false;
        } else {
            const float pad = 10.0f;
            const float width = 216.0f;
            const float row_h = ImGui::GetTextLineHeightWithSpacing();
            const float height = (static_cast<float>(wc_rows.size()) + 1.0f) * row_h + 2.0f * pad;
            const float px = std::min(std::max(org.x + 8.0f, wc_popover_x_ - 12.0f),
                                      org.x + bar_width - width - 8.0f);
            ImGui::SetNextWindowPos(ImVec2(px, org.y - height - 8.0f));
            ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::SurfaceRaised));
            ImGui::PushStyleColor(ImGuiCol_Border, theme.color(ThemeField::BorderStrong));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad - 2.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
            ImGui::Begin("##wc-popover", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_AlwaysAutoResize);
            ImGui::TextDisabled("document");
            for (const auto& row : wc_rows) {
                ImGui::TextUnformatted(row.first.c_str());
                const float value_w = ImGui::CalcTextSize(row.second.c_str()).x;
                ImGui::SameLine(width - 2.0f * pad - value_w);
                ImGui::TextUnformatted(row.second.c_str());
            }
            // A click that is neither the segment nor the popover dismisses
            // it — the popover never pins itself over the workspace.
            if (ImGui::IsMouseClicked(0) && !ImGui::IsWindowHovered() && !wc_popover_toggle) {
                wc_popover_open_ = false;
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Keyboard shortcuts sheet (F1, or the "?" chip in the topbar)

void App::draw_shortcuts_modal() {
    if (!shortcuts_open_) return;
    const Theme& theme = active_theme_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(840.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(618.0f, viewport->WorkSize.y - 30.0f);
    const bool narrow = width < 640.0f;
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));

    struct KeyRow { const char* keys; const char* what; };
    struct KeyGroup { const char* title; const KeyRow* rows; int count; };
    static const KeyRow kRun[] = {
        {"F5", "run the active tab"},
        {"Ctrl+Shift+S", "attach the sandbox"},
        {"Ctrl+Alt+R", "attach Roblox"},
        {"Shift+Alt+F", "Luau format preview"},
    };
    static const KeyRow kFiles[] = {
        {"Ctrl+N", "new tab"},
        {"Ctrl+W", "close tab"},
        {"Ctrl+Tab", "next tab (add Shift for previous)"},
        {"Ctrl+S", "save"},
        {"Ctrl+Alt+S", "save as"},
        {"Ctrl+P", "command palette: files, recent, symbols, commands"},
        {"Ctrl+K", "command palette: commands, themes, tabs"},
        {"Ctrl+Shift+F", "find in all tabs"},
    };
    static const KeyRow kEdit[] = {
        {"Ctrl+Space", "autocomplete at the cursor"},
        {"Ctrl+F", "find in this tab"},
        {"Ctrl+H", "replace"},
        {"F3", "next match (Shift+F3 previous)"},
        {"Ctrl+G", "go to line"},
        {"Ctrl+Shift+O", "function outline"},
        {"Ctrl+D", "duplicate the line"},
        {"Ctrl+/", "toggle line comment"},
        {"Ctrl+B", "go to matching bracket"},
        {"Alt+Up/Down", "move the line"},
        {"Ctrl+] / [", "indent / outdent"},
        {"Ctrl+F2", "toggle bookmark"},
        {"F2", "next bookmark (Shift+F2 previous)"},
        {"Ctrl+Shift+U/L/I", "upper / lower / invert case"},
    };
    static const KeyRow kView[] = {
        {"F1", "this shortcuts sheet"},
        {"Ctrl+=", "zoom in"},
        {"Ctrl+-", "zoom out"},
        {"Ctrl+0", "reset zoom"},
        {"Esc", "close a popup, the palette or find"},
        {"Ctrl+T", "cycle the accent preset"},
        {"Ctrl+Shift+R", "toggle rgb cycling"},
        {"right-click", "script menu: open, run now, queue, save, rename, duplicate, delete"},
    };
    static const KeyGroup kLeft[] = {
        {"RUN", kRun, static_cast<int>(sizeof(kRun) / sizeof(kRun[0]))},
        {"FILES & TABS", kFiles, static_cast<int>(sizeof(kFiles) / sizeof(kFiles[0]))},
    };
    static const KeyGroup kRight[] = {
        {"EDIT", kEdit, static_cast<int>(sizeof(kEdit) / sizeof(kEdit[0]))},
        {"VIEW & WINDOW", kView, static_cast<int>(sizeof(kView) / sizeof(kView[0]))},
    };

    bool open = true;
    if (ImGui::Begin("##shortcuts-sheet", &open,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 org = ImGui::GetWindowPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float ww = ImGui::GetWindowWidth();
        const float header_h = 54.0f;
        // Glass header: accent wash bleeding from the left, top highlight and hairline.
        dl->AddRectFilledMultiColor(ImVec2(org.x + 1.0f, org.y + 1.0f), ImVec2(org.x + ww - 1.0f, org.y + header_h),
                                    fade(theme.color(ThemeField::Accent), 0.13f),
                                    fade(theme.color(ThemeField::Surface), 0.0f),
                                    fade(theme.color(ThemeField::Surface), 0.0f),
                                    fade(theme.color(ThemeField::Accent), 0.03f));
        dl->AddLine(ImVec2(org.x + 1.0f, org.y + 1.0f), ImVec2(org.x + ww - 1.0f, org.y + 1.0f),
                    fade(theme.color(ThemeField::Text), 0.09f), 1.0f);
        dl->AddRectFilled(ImVec2(org.x + 1.0f, org.y + header_h), ImVec2(org.x + ww - 1.0f, org.y + header_h + 1.0f),
                          theme.color(ThemeField::Border));
        draw_caps_label(dl, ImVec2(org.x + 18.0f, org.y + 11.0f), theme.color(ThemeField::Accent), "REFERENCE", 1.6f);
        dl->AddText(ImVec2(org.x + 18.0f, org.y + 25.0f), theme.color(ThemeField::Text), "Keyboard shortcuts");
        {
            const char* meta = narrow ? "F1" : "Esc closes  ·  F1 toggles";
            const float mw = ImGui::CalcTextSize(meta).x;
            dl->AddText(ImVec2(org.x + ww - mw - 96.0f, org.y + 27.0f), theme.color(ThemeField::TextFaint), meta);
            ImGui::SetCursorPos(ImVec2(ww - 82.0f, 15.0f));
            if (ImGui::Button("close", ImVec2(64, 26))) shortcuts_open_ = false;
        }
        ImGui::SetCursorPos(ImVec2(18.0f, header_h + 12.0f));
        ImGui::BeginChild("##shortcuts-scroll", ImVec2(ww - 36.0f, height - header_h - 26.0f), false);
        ImDrawList* cdl = ImGui::GetWindowDrawList();
        const float avail = ImGui::GetContentRegionAvail().x;
        const float col_w = narrow ? avail : (avail - 20.0f) * 0.5f;
        const float key_w = narrow ? 104.0f : 122.0f;
        auto draw_group = [&](const KeyGroup& g) {
            const ImVec2 start = ImGui::GetCursorScreenPos();
            cdl->AddRectFilled(ImVec2(start.x, start.y + 3.0f), ImVec2(start.x + 2.0f, start.y + 12.0f),
                               theme.color(ThemeField::Accent), 1.0f);
            draw_caps_label(cdl, ImVec2(start.x + 9.0f, start.y), theme.color(ThemeField::TextFaint), g.title, 1.4f);
            ImGui::Dummy(ImVec2(col_w, 25.0f));
            for (int i = 0; i < g.count; ++i) {
                const ImVec2 row = ImGui::GetCursorScreenPos();
                const ImVec2 kp(row.x, row.y + 3.0f);
                const ImU32 pill_bg = theme.color(ThemeField::SurfaceRaised);
                cdl->AddRectFilled(kp, ImVec2(kp.x + key_w, kp.y + 20.0f), pill_bg, 5.0f);
                cdl->AddRectFilledMultiColor(kp, ImVec2(kp.x + key_w, kp.y + 9.0f),
                                             fade(theme.color(ThemeField::Text), 0.07f),
                                             fade(theme.color(ThemeField::Text), 0.07f),
                                             fade(theme.color(ThemeField::Text), 0.0f),
                                             fade(theme.color(ThemeField::Text), 0.0f));
                cdl->AddRect(kp, ImVec2(kp.x + key_w, kp.y + 20.0f),
                             fade(theme.color(ThemeField::BorderStrong), 0.9f), 5.0f, 0, 1.0f);
                cdl->AddLine(ImVec2(kp.x + 7.0f, kp.y + 19.4f), ImVec2(kp.x + key_w - 7.0f, kp.y + 19.4f),
                             fade(theme.color(ThemeField::Text), 0.16f), 1.0f);
                cdl->PushClipRect(ImVec2(kp.x + 2.0f, kp.y), ImVec2(kp.x + key_w - 2.0f, kp.y + 20.0f), true);
                cdl->AddText(ImVec2(kp.x + 8.0f, kp.y + 3.0f), theme.color(ThemeField::Text), g.rows[i].keys);
                cdl->PopClipRect();
                cdl->PushClipRect(ImVec2(row.x + key_w + 8.0f, row.y), ImVec2(start.x + col_w, row.y + 26.0f), true);
                cdl->AddText(ImVec2(row.x + key_w + 8.0f, row.y + 5.0f), theme.color(ThemeField::TextDim),
                             g.rows[i].what);
                cdl->PopClipRect();
                ImGui::Dummy(ImVec2(col_w, 27.0f));
            }
            ImGui::Dummy(ImVec2(col_w, 10.0f));
        };
        ImGui::BeginGroup();
        for (const KeyGroup& g : kLeft) draw_group(g);
        ImGui::EndGroup();
        if (!narrow) {
            ImGui::SameLine(0.0f, 20.0f);
            ImGui::BeginGroup();
            for (const KeyGroup& g : kRight) draw_group(g);
            ImGui::EndGroup();
        } else {
            for (const KeyGroup& g : kRight) draw_group(g);
        }
        ImGui::EndChild();
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    if (!open) shortcuts_open_ = false;
}

void App::draw_tips_modal() {
    if (!tips_open_) return;
    const Theme& theme = active_theme_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(470.0f, viewport->WorkSize.x - 24.0f);
    ImGui::SetNextWindowSize(ImVec2(width, 58.0f + 34.0f * 3.0f + 62.0f), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.35f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    bool open = true;
    if (ImGui::Begin("##first-run-tips", &open,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 org = ImGui::GetWindowPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float ww = ImGui::GetWindowWidth();
        const float header_h = 54.0f;
        dl->AddRectFilledMultiColor(ImVec2(org.x + 1.0f, org.y + 1.0f),
                                    ImVec2(org.x + ww - 1.0f, org.y + header_h),
                                    fade(theme.color(ThemeField::Accent), 0.13f),
                                    fade(theme.color(ThemeField::Surface), 0.0f),
                                    fade(theme.color(ThemeField::Surface), 0.0f),
                                    fade(theme.color(ThemeField::Accent), 0.03f));
        dl->AddRectFilled(ImVec2(org.x + 1.0f, org.y + header_h),
                          ImVec2(org.x + ww - 1.0f, org.y + header_h + 1.0f),
                          theme.color(ThemeField::Border));
        draw_caps_label(dl, ImVec2(org.x + 18.0f, org.y + 11.0f), theme.color(ThemeField::Accent),
                        "FIRST RUN", 1.6f);
        dl->AddText(ImVec2(org.x + 18.0f, org.y + 25.0f), theme.color(ThemeField::Text),
                    "Three tips to start fast");
        ImGui::SetCursorPos(ImVec2(18.0f, header_h + 12.0f));
        const float key_w = 108.0f;
        for (const fx::FirstRunTip& tip : fx::first_run_tips()) {
            const ImVec2 row = ImGui::GetCursorScreenPos();
            const ImVec2 kp(row.x, row.y + 3.0f);
            dl->AddRectFilled(kp, ImVec2(kp.x + key_w, kp.y + 20.0f),
                              theme.color(ThemeField::SurfaceRaised), 5.0f);
            dl->AddRect(kp, ImVec2(kp.x + key_w, kp.y + 20.0f),
                        fade(theme.color(ThemeField::BorderStrong), 0.9f), 5.0f, 0, 1.0f);
            dl->PushClipRect(ImVec2(kp.x + 2.0f, kp.y), ImVec2(kp.x + key_w - 2.0f, kp.y + 20.0f),
                             true);
            dl->AddText(ImVec2(kp.x + 8.0f, kp.y + 3.0f), theme.color(ThemeField::Text), tip.chord);
            dl->PopClipRect();
            dl->AddText(ImVec2(row.x + key_w + 8.0f, row.y + 5.0f), theme.color(ThemeField::TextDim),
                        tip.text);
            ImGui::Dummy(ImVec2(ww - 36.0f, 34.0f));
        }
        ImGui::SetCursorPosY(header_h + 12.0f + 34.0f * 3.0f + 8.0f);
        const char* hint = "the full list lives in F1";
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted(hint);
        ImGui::PopStyleColor();
        ImGui::SameLine(ww - 90.0f);
        if (ImGui::Button("got it", ImVec2(72, 26))) {
            dismiss_first_run_tips();
            push("app", "tips dismissed; F1 shows every shortcut");
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    // Clicking the X in the corner counts as a dismissal too: the strip must
    // never come back from a stray close.
    if (!open) dismiss_first_run_tips();
}

// ---------------------------------------------------------------------------
// Toasts

void App::draw_toasts() {
    if (toasts_.empty()) return;
    const Theme& theme = active_theme_;
    const ULONGLONG now = GetTickCount64();
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                 [now](const Toast& toast) { return toast.until <= now; }),
                  toasts_.end());
    if (toasts_.empty()) return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 base(viewport->WorkPos.x + viewport->WorkSize.x - 24.0f,
                      viewport->WorkPos.y + viewport->WorkSize.y - 42.0f);
    for (size_t i = 0; i < toasts_.size(); ++i) {
        Toast& toast = toasts_[toasts_.size() - 1 - i];
        // Fade the final 350 ms away (opacity only, no transform, skipped when
        // reduce motion is on): the toast sits still while it disappears.
        const float opacity = fx::toast_opacity(
            now, toast.born, toast.until > toast.born ? toast.until - toast.born : 0,
            reduce_motion_);
        if (opacity <= 0.0f) continue;
        const ImU32 tick = toast.kind == fx::ToastKind::Error ? theme.color(ThemeField::Danger)
                           : toast.kind == fx::ToastKind::Success
                               ? theme.color(ThemeField::Success)
                               : theme.color(ThemeField::Accent);
        ImGui::SetNextWindowPos(ImVec2(base.x, base.y - static_cast<float>(i) * 46.0f), ImGuiCond_Always,
                                ImVec2(1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg,
                              color_of(theme, ThemeField::SurfaceRaised, 0.98f * opacity));
        ImGui::PushStyleColor(ImGuiCol_Border,
                              toast.kind == fx::ToastKind::Error
                                  ? fade(theme.color(ThemeField::Danger), 0.7f * opacity)
                                  : fade(tick, 0.45f * opacity));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text, opacity));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28, 11));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
        // Click-to-copy (0.75.0): the toast takes the mouse now, so a click
        // copies the text instead of falling through to the editor behind it.
        ImGui::Begin("##toast", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        const ImVec2 tp = ImGui::GetWindowPos();
        const float th = ImGui::GetWindowHeight();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(tp.x + 5.0f, tp.y + 10.0f),
                                                  ImVec2(tp.x + 7.5f, tp.y + th - 10.0f),
                                                  fade(tick, opacity), 1.25f);
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(tp.x + 15.0f, tp.y + th * 0.5f), 2.8f,
                                                    fade(tick, opacity), 12);
        ImGui::TextUnformatted(toast.text.c_str());
        // The "copied" tick (0.75.0): a small check plus the word, success
        // tinted, for the hold window after the click. A plain show/hide —
        // reduced motion changes nothing, there is no animation to skip.
        if (fx::toast_copy_tick_visible(toast.copied_at, now)) {
            ImGui::SameLine(0.0f, 10.0f);
            const ImVec2 cp = ImGui::GetCursorScreenPos();
            ImDrawList* list = ImGui::GetWindowDrawList();
            const ImU32 ink = fade(theme.color(ThemeField::Success), opacity);
            list->AddLine(ImVec2(cp.x + 1.0f, cp.y + 9.0f), ImVec2(cp.x + 4.0f, cp.y + 12.0f), ink,
                          1.6f);
            list->AddLine(ImVec2(cp.x + 4.0f, cp.y + 12.0f), ImVec2(cp.x + 10.0f, cp.y + 3.0f), ink,
                          1.6f);
            ImGui::Dummy(ImVec2(12.0f, 0.0f));
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::TextUnformatted("copied");
        }
        // Hit test through the pure helpers (ui/toast_copy.hpp and
        // ui/toast_dismiss.hpp): the close square wins the click, the rest
        // of the toast copies. Out of both, the click falls through.
        const fx::ToastRect rect{tp.x, tp.y, ImGui::GetWindowWidth(), th};
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        bool dismissed = false;
        if (fx::toast_close_hit(rect, mouse.x, mouse.y)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsMouseClicked(0)) dismissed = true;
        } else if (fx::toast_rect_contains(rect, mouse.x, mouse.y)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsMouseClicked(0)) {
                ImGui::SetClipboardText(toast.text.c_str());
                toast.copied_at = now;
                log_action("app", "toast copied to the clipboard");
            }
        }
        // The × itself: two crossed strokes in the right padding band,
        // brighter under the cursor. A plain show/hide — reduced motion
        // changes nothing.
        const ImU32 close_ink = fx::toast_close_hit(rect, mouse.x, mouse.y)
                                    ? fade(theme.color(ThemeField::Text), opacity)
                                    : fade(theme.color(ThemeField::TextFaint), opacity);
        const ImVec2 cc(tp.x + rect.w - 15.0f, tp.y + th * 0.5f);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(cc.x - 3.5f, cc.y - 3.5f),
                                            ImVec2(cc.x + 3.5f, cc.y + 3.5f), close_ink, 1.4f);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(cc.x - 3.5f, cc.y + 3.5f),
                                            ImVec2(cc.x + 3.5f, cc.y - 3.5f), close_ink, 1.4f);
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
        if (dismissed) {
            // The loop draws the stack back to front; map the drawn slot
            // back to the stack index before the removal. One dismissal per
            // frame — the toasts never overlap, so the × hit is unique.
            dismiss_toast(toasts_.size() - 1 - i);
            break;
        }
    }
}

} // namespace cae::ui
