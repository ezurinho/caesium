#pragma once

// Pure logic behind the click-to-copy toast: a click inside a toast's rect
// copies its text and a small "copied" tick marks the toast for a moment.
// Header-only and free of windows.h / ImGui so the unit tests can drive the
// hit tests without a window, a GPU or a settings file.

#include <cstddef>
#include <vector>

namespace cae::ui::fx {

// A toast's on-screen rectangle in pixels — the same rect the window is
// drawn at (position is the top-left corner; the live draw fills this from
// GetWindowPos / GetWindowWidth / GetWindowHeight).
struct ToastRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// In-bounds/outs: a degenerate rect (zero width or height) never contains.
inline bool toast_rect_contains(const ToastRect& rect, float px, float py) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return false;
    return px >= rect.x && px < rect.x + rect.w && py >= rect.y && py < rect.y + rect.h;
}

// Index of the toast under the point, or -1 on a miss. `rects` is in draw
// order (index 0 drawn first, stacked at the bottom); the topmost — the last
// drawn — wins an overlap.
inline int toast_hit_index(const std::vector<ToastRect>& rects, float px, float py) {
    for (size_t i = rects.size(); i-- > 0;) {
        if (toast_rect_contains(rects[i], px, py)) return static_cast<int>(i);
    }
    return -1;
}

// How long the "copied" tick stays on after a click.
inline constexpr unsigned long long kToastCopyTickMs = 1200;

// The tick shows for the hold window after the copy; a toast never clicked
// (copied_at == 0) never shows one, and reduce-motion lives here too: the
// tick is a plain show/hide, no animation either way.
inline bool toast_copy_tick_visible(unsigned long long copied_at, unsigned long long now,
                                    unsigned long long hold_ms = kToastCopyTickMs) {
    if (copied_at == 0) return false;
    return now >= copied_at && now - copied_at < hold_ms;
}

} // namespace cae::ui::fx
