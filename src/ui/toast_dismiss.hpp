#pragma once

// Pure logic behind the toast dismissal button: a small × in the toast's
// right padding kills just that toast. The hit test is the close square only —
// the rest of the toast stays click-to-copy territory (0.75.0). Header-only
// and free of windows.h / ImGui so the unit tests can drive the geometry and
// the removal without a window or a GPU.

#include "ui/toast_copy.hpp"

#include <cstddef>
#include <vector>

namespace cae::ui::fx {

// The close square's hit rect for a toast drawn at `toast`: an 18 px square
// vertically centred in the toast, inset 6 px from the right edge (the right
// padding band the draw leaves clear for it). A degenerate toast rect yields
// a degenerate close rect, which contains nothing.
inline ToastRect toast_close_rect(const ToastRect& toast) {
    constexpr float kSize = 18.0f;
    constexpr float kInset = 6.0f;
    ToastRect close;
    if (toast.w <= 0.0f || toast.h <= 0.0f) return close;
    close.w = kSize;
    close.h = kSize;
    close.x = toast.x + toast.w - kInset - kSize;
    close.y = toast.y + (toast.h - kSize) * 0.5f;
    return close;
}

// True when the point lands on the × of the toast at `toast`.
inline bool toast_close_hit(const ToastRect& toast, float px, float py) {
    return toast_rect_contains(toast_close_rect(toast), px, py);
}

// Removes the toast at `index`, and only that one — order preserved, indices
// shift down past the removal. Out-of-bounds (or an empty stack) is a no-op
// that reports false, so a stale hit can never drop the wrong toast.
template <typename T>
inline bool toast_remove_at(std::vector<T>& toasts, size_t index) {
    if (index >= toasts.size()) return false;
    toasts.erase(toasts.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

} // namespace cae::ui::fx
