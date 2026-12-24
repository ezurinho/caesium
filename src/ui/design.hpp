#pragma once

// Shared design tokens and pure layout maths for the workspace UI.
// Header-only and free of ImGui / windows.h so the unit tests can drive the
// contrast checks, the topbar solver and the motion helpers without a window.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cae::ui::design {

// Spacing scale (logical px at 100% DPI).
inline constexpr float kSpace1 = 4.0f;
inline constexpr float kSpace2 = 8.0f;
inline constexpr float kSpace3 = 12.0f;
inline constexpr float kSpace4 = 16.0f;
inline constexpr float kSpace5 = 24.0f;
inline constexpr float kSpace6 = 32.0f;

// Radius scale: small controls, cards, floating panels.
inline constexpr float kRadiusSm = 6.0f;
inline constexpr float kRadiusMd = 10.0f;
inline constexpr float kRadiusLg = 14.0f;

// WCAG 2.x relative luminance and contrast ratio for 0xRRGGBB colours.
inline float srgb_to_linear(uint32_t channel) {
    const float c = static_cast<float>(channel & 0xFF) / 255.0f;
    return c <= 0.03928f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline float relative_luminance(uint32_t rgb) {
    const float r = srgb_to_linear((rgb >> 16) & 0xFF);
    const float g = srgb_to_linear((rgb >> 8) & 0xFF);
    const float b = srgb_to_linear(rgb & 0xFF);
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

inline float contrast_ratio(uint32_t a, uint32_t b) {
    const float la = relative_luminance(a);
    const float lb = relative_luminance(b);
    const float hi = std::max(la, lb);
    const float lo = std::min(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

// Topbar layout: the brand sits on the left, the right cluster is anchored to
// the right edge, and the attach group (target picker, attach, sandbox) takes
// the free space between them. When the window is too narrow the target
// picker hides first, then the whole attach group. Nothing ever overlaps.
struct TopbarSlots {
    float right_x = 0.0f;
    float pill_x = -1.0f;
    float pill_w = 0.0f;
    float target_x = -1.0f;
    float target_w = 0.0f;
    float attach_x = -1.0f;
    float attach_w = 0.0f;
    float sandbox_x = -1.0f;
    float sandbox_w = 0.0f;
    bool show_pill = false;
    bool show_target = false;
    bool show_attach = false;
};

inline TopbarSlots topbar_slots(float width, float brand_right, float right_cluster_w,
                                float pill_w, float target_w, float attach_w, float sandbox_w,
                                float gap = 8.0f, float edge = 14.0f) {
    TopbarSlots s;
    s.right_x = width - edge - right_cluster_w;
    float cursor = s.right_x - gap;
    if (pill_w > 0.0f && cursor - pill_w >= brand_right + gap) {
        s.show_pill = true;
        s.pill_w = pill_w;
        s.pill_x = cursor - pill_w;
        cursor = s.pill_x - gap;
    }
    const float group_w = target_w + gap + attach_w + gap + sandbox_w;
    const float avail = cursor - brand_right - gap;
    if (target_w > 0.0f && attach_w > 0.0f && sandbox_w > 0.0f && avail >= group_w) {
        s.show_target = true;
        s.show_attach = true;
        s.target_w = target_w;
        s.target_x = cursor - group_w;
        s.attach_w = attach_w;
        s.attach_x = s.target_x + target_w + gap;
        s.sandbox_w = sandbox_w;
        s.sandbox_x = s.attach_x + attach_w + gap;
    } else if (attach_w > 0.0f && sandbox_w > 0.0f && avail >= attach_w + gap + sandbox_w) {
        s.show_attach = true;
        s.attach_w = attach_w;
        s.attach_x = cursor - (attach_w + gap + sandbox_w);
        s.sandbox_w = sandbox_w;
        s.sandbox_x = s.attach_x + attach_w + gap;
    } else if (attach_w > 0.0f && avail >= attach_w) {
        // Narrow window: the attach button alone still fits, so a phone-width
        // window can attach without opening the settings modal.
        s.show_attach = true;
        s.attach_w = attach_w;
        s.attach_x = cursor - attach_w;
        s.sandbox_w = 0.0f;
        s.sandbox_x = -1.0f;
    }
    return s;
}

// Simple mode keeps the top bar to the essentials: the update chip only
// shows when it needs attention, and the themes and help buttons live in
// advanced mode (or the settings modal). Tiny windows drop them too so the
// bar never overlaps.
struct TopbarChrome {
    bool update_chip = true;
    bool themes = true;
    bool help = true;
};

inline TopbarChrome topbar_chrome(bool simple_mode, bool update_attention, bool tiny) {
    TopbarChrome c;
    c.update_chip = update_attention || (!simple_mode && !tiny);
    c.themes = !simple_mode && !tiny;
    c.help = !simple_mode && !tiny;
    return c;
}

// Toast slide-in: 12 px from the right edge, eased out over 180 ms. Reduce
// motion returns 0 so the toast sits still.
inline constexpr float kToastSlidePx = 12.0f;
inline constexpr unsigned long long kToastSlideMs = 180;

inline float toast_slide_offset(unsigned long long now, unsigned long long born,
                                bool reduce_motion) {
    if (reduce_motion) return 0.0f;
    if (now <= born) return kToastSlidePx;
    const unsigned long long age = now - born;
    if (age >= kToastSlideMs) return 0.0f;
    const float t = static_cast<float>(age) / static_cast<float>(kToastSlideMs);
    const float eased = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    return kToastSlidePx * (1.0f - eased);
}

// Welcome panel: shown over the editor while the active tab is a fresh
// scratch tab (no file path, no text, not dirty).
inline bool welcome_visible(bool has_tab, bool has_path, bool has_text, bool dirty) {
    return has_tab && !has_path && !has_text && !dirty;
}

} // namespace cae::ui::design
