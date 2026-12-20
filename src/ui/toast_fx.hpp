#pragma once

// Pure maths behind the toast notifications and the overlay opacity slider.
// Header-only and free of windows.h / ImGui so the unit tests can drive the
// timing and clamping rules without a window, a GPU or a settings file.

#include <algorithm>
#include <cmath>

namespace cae::ui::fx {

// Toast severity: Info uses the theme accent, Success the green, Error red.
enum class ToastKind { Info, Success, Error };

// A toast sits at full opacity for its whole life and fades only over the
// final window, so the message stays readable for as long as possible. The
// fade is opacity-only (no transform), and reduce motion skips it entirely.
inline constexpr unsigned long long kToastFadeMs = 350;
inline constexpr unsigned long long kToastDefaultTtlMs = 4000;

// Opacity (1 -> 0) of a toast born at `born` with a lifetime of `ttl_ms`,
// evaluated at `now`. Smoothstep on the way down so the fade eases out
// instead of dropping linearly. Reduce motion keeps it at full opacity until
// the toast expires, then it simply disappears.
inline float toast_opacity(unsigned long long now, unsigned long long born,
                           unsigned long long ttl_ms, bool reduce_motion) {
    if (reduce_motion) return 1.0f;
    if (ttl_ms == 0) return 0.0f;
    const long long remaining = static_cast<long long>(born) + static_cast<long long>(ttl_ms) -
                                static_cast<long long>(now);
    if (remaining <= 0) return 0.0f;
    if (remaining >= static_cast<long long>(ttl_ms)) return 1.0f;
    const long long fade = std::min<long long>(static_cast<long long>(kToastFadeMs),
                                               static_cast<long long>(ttl_ms));
    if (remaining >= fade) return 1.0f;
    const float t = static_cast<float>(remaining) / static_cast<float>(fade);
    return t * t * (3.0f - 2.0f * t);
}

inline constexpr float kOverlayOpacityMin = 0.50f;
inline constexpr float kOverlayOpacityMax = 1.0f;

// The overlay opacity slider feeds the whole menu alpha: 1.0 is the normal
// fully opaque menu, 0.50 the floor. Junk (NaN/inf) snaps to opaque.
inline float clamp_overlay_opacity(float value) {
    if (!std::isfinite(value)) return kOverlayOpacityMax;
    return std::clamp(value, kOverlayOpacityMin, kOverlayOpacityMax);
}

// Percent form used by the 50..100 slider, rounded so 100 stays 100.
inline int overlay_opacity_percent(float value) {
    return static_cast<int>(std::lround(clamp_overlay_opacity(value) * 100.0f));
}

inline float overlay_opacity_from_percent(int percent) {
    return clamp_overlay_opacity(static_cast<float>(percent) / 100.0f);
}

// Accent preset picker state: -1 is "theme default", then one slot per preset
// in accent_presets(). Cycling steps forward and wraps from the last preset
// back to the default. An empty or corrupted count pins to the default.
inline int accent_preset_next(int current, int preset_count) {
    if (preset_count <= 0) return -1;
    if (current < -1 || current >= preset_count) return -1;
    return current + 1 >= preset_count ? -1 : current + 1;
}

} // namespace cae::ui::fx
