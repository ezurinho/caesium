#pragma once

// Pure logic behind focus mode (Ctrl+Alt+F, the settings toggle and the palette
// command): with focus mode on and the main editor focused, the non-essential
// chrome steps aside so the script is the only thing on screen. The sidebar
// tool tiles hide outright; banner strips stay but dim, so a degraded-core
// warning is still faintly legible while you type. Header-only and free of
// windows.h / ImGui so the unit tests can drive the visibility without a
// window or a GPU.

namespace cae::ui::fx {

// Alpha the dimmable chrome (banner strips) draws at while focus mode is
// hiding the rest. Not animated: an instant state, nothing to respect
// reduced-motion for.
inline constexpr float kFocusDimAlpha = 0.55f;

// True when the hideable chrome (sidebar tool tiles) should draw at all.
inline bool focus_chrome_visible(bool focus_mode, bool editor_focused) {
    return !(focus_mode && editor_focused);
}

// Alpha for the dimmable chrome (banner strips): 1.0 outside focus typing,
// kFocusDimAlpha inside.
inline float focus_chrome_alpha(bool focus_mode, bool editor_focused) {
    return (focus_mode && editor_focused) ? kFocusDimAlpha : 1.0f;
}

} // namespace cae::ui::fx
