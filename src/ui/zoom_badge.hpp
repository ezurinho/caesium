#pragma once

// Pure logic behind the zoom badge (0.78.0): a tiny "125%" chip in the status
// bar that shows while the font ladder sits off 100 % and fades two seconds
// after the last zoom change. Header-only and free of windows.h / ImGui so
// the unit tests can drive the formatter and the flash window without a
// window or a GPU.

#include <string>

namespace cae::ui::fx {

// The size the percentage reads against: the settings default the ladder
// clamps around.
inline constexpr int kZoomBaseFontSize = 16;
// How long the badge stays on after the last zoom change.
inline constexpr unsigned long long kZoomBadgeHoldMs = 2000;
// The fade-out tail; reduced motion skips it (plain show/hide).
inline constexpr unsigned long long kZoomBadgeFadeMs = 300;

// Rounded zoom percentage of a font size against the base, round-half-up so
// the 87.5 % rung (14 px) reads 88 % — a whole-percentage chip promises half
// a percent of granularity and an even 87/88 split keeps it. A non-positive
// size (a corrupt settings restore) reads as 100 % rather than inventing a
// negative chip.
inline int zoom_percent(int font_size, int base = kZoomBaseFontSize) {
    if (base <= 0 || font_size <= 0) return 100;
    return (font_size * 200 + base) / (base * 2);
}

// "125%" — empty at 100 %, the badge never drawing at the default zoom.
inline std::string zoom_percent_label(int font_size, int base = kZoomBaseFontSize) {
    const int pct = zoom_percent(font_size, base);
    if (pct == 100) return {};
    return std::to_string(pct) + "%";
}

// The badge is on for the hold window after the last zoom change; a session
// that never zoomed (born == 0) never shows one.
inline bool zoom_badge_visible(unsigned long long born_ms, unsigned long long now,
                               unsigned long long hold_ms = kZoomBadgeHoldMs) {
    if (born_ms == 0) return false;
    return now >= born_ms && now - born_ms < hold_ms;
}

// Opacity fraction [0,1] across the badge's life: full until the fade tail,
// then linear down to zero across the tail. Reduced motion is a plain
// show/hide at full opacity for the whole hold — no animation either way.
inline float zoom_badge_alpha(unsigned long long born_ms, unsigned long long now,
                              bool reduced_motion = false,
                              unsigned long long hold_ms = kZoomBadgeHoldMs,
                              unsigned long long fade_ms = kZoomBadgeFadeMs) {
    if (!zoom_badge_visible(born_ms, now, hold_ms)) return 0.0f;
    if (reduced_motion || fade_ms == 0) return 1.0f;
    const unsigned long long age = now - born_ms;
    if (age + fade_ms <= hold_ms) return 1.0f;
    const unsigned long long into_fade = age - (hold_ms - fade_ms);
    return 1.0f - static_cast<float>(into_fade) / static_cast<float>(fade_ms);
}

} // namespace cae::ui::fx
