#pragma once

#include <stddef.h>

// Pure logic behind the Ctrl+= / Ctrl+- font quick-adjust: the console/editor
// font size walks a small preset ladder instead of free-stepping by 2, so the
// sizes a user cycles through are always readable ones. Header-only and free
// of windows.h / ImGui so the unit tests can drive the steps and the clamps
// without a window or a GPU. The settings-modal buttons and slider keep the
// free +/- stepping (settings_io::step_font_size); only the chords use this.

namespace cae::ui::fx {

// The readable sizes, matching settings_io's [12, 28] clamp window. Ascending
// and gap-free at the ends: 12 and 28 are the limits.
inline constexpr int kFontLadder[] = {12, 13, 14, 16, 18, 20, 22, 24, 26, 28};
inline constexpr int kFontLadderCount = static_cast<int>(sizeof(kFontLadder) / sizeof(kFontLadder[0]));

// Next (direction > 0) or previous (direction < 0) ladder size. A size already
// at the ladder end stays put, so the caller can show its "limit" feedback. A
// current size off the ladder (a restored odd value, or the free-step slider
// landing between rungs) snaps to the nearest rung in the walking direction.
inline int font_size_step(int current, int direction) {
    if (direction == 0 || kFontLadderCount == 0) return current;
    const int lo = kFontLadder[0];
    const int hi = kFontLadder[kFontLadderCount - 1];
    const int cur = current < lo ? lo : current > hi ? hi : current;
    if (direction > 0) {
        for (int i = 0; i < kFontLadderCount; ++i) {
            if (kFontLadder[i] > cur) return kFontLadder[i];
        }
        return cur; // already at the top rung
    }
    for (int i = kFontLadderCount - 1; i >= 0; --i) {
        if (kFontLadder[i] < cur) return kFontLadder[i];
    }
    return cur; // already at the bottom rung
}

} // namespace cae::ui::fx
