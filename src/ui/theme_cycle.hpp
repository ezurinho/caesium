#pragma once

// Pure logic behind quick theme cycling: the next skin in the themes panel's
// list, wrapping from the last skin back to the first. Header-only and free
// of windows.h / ImGui so the unit tests can drive the wrap and the clamps
// without a window or a GPU.

namespace cae::ui::fx {

// Next index into themes(): forward with wrap. A count of zero or less and a
// corrupt current index (negative or past the end) fall back to the first
// skin, the same clamped-restore rule the saved theme index uses.
inline int theme_cycle_next(int current, int theme_count) {
    if (theme_count <= 0) return 0;
    if (current < 0 || current >= theme_count) return 0;
    return (current + 1) % theme_count;
}

} // namespace cae::ui::fx
