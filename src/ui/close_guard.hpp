#pragma once

// Close safeguard: unsaved edits are one stray click on the window's X from
// gone. When at least one buffer is dirty, the first close request shows a
// one-time confirm strip instead of quitting; confirming starts a five-minute
// grace window, so a quick double-close (impatient click, second confirm
// click on the same X) still closes without asking twice. Clean buffers skip
// the strip entirely. Header-only and free of windows.h / ImGui so the unit
// tests can drive the decision without a window or a GPU.

#include <string>

namespace cae::ui::fx {

// How long a confirmed close stays confirmed.
inline constexpr unsigned long long kCloseGraceMs = 5ull * 60 * 1000;

// True when the close affordance must show the confirm strip instead of
// quitting: at least one dirty buffer, and either the user has not confirmed
// a close yet this session or the five-minute grace window has elapsed.
// A zero confirmed tick means "never confirmed" and always confirms.
inline bool should_confirm_close(int dirty_count, unsigned long long now_ms,
                                 unsigned long long confirmed_ms) {
    if (dirty_count <= 0) return false;
    if (confirmed_ms == 0) return true;
    // A tick that has not advanced past the confirmation never reads as an
    // elapsed grace window.
    if (now_ms <= confirmed_ms) return false;
    return now_ms - confirmed_ms >= kCloseGraceMs;
}

// The strip text, pinned here so the test locks the wording.
inline std::string close_confirm_text(int dirty_count) {
    if (dirty_count <= 0) return {};
    return std::to_string(dirty_count) +
           (dirty_count == 1 ? " unsaved edit \xe2\x80\x94 leave anyway?"
                             : " unsaved edits \xe2\x80\x94 leave anyway?");
}

} // namespace cae::ui::fx
