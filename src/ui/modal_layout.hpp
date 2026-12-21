#pragma once

// 0.81.0: pure layout for centered modals so they fit narrow windows.
// The updates modal used a fixed 520x360 box: at 390 px wide the box was
// wider than the window and its left edge (the mode line and the first
// buttons) was cut off. fit_modal clamps the box to the viewport and
// modal_button_width splits the footer row so every button stays inside
// the content area. Header-only, no windows.h / ImGui, unit tested.

namespace cae::ui::fx {

struct ModalBox {
    float width = 0.f;
    float height = 0.f;
};

// want_w / want_h: preferred box size; view_w / view_h: viewport work size;
// margin_x: total horizontal margin kept clear (both sides); top_margin: the
// vertical room reserved for the outer frame (title bar + footer margin).
inline ModalBox fit_modal(float want_w, float want_h, float view_w, float view_h,
                          float margin_x = 24.f, float top_margin = 60.f) {
    ModalBox box;
    box.width = want_w;
    const float max_w = view_w - margin_x;
    if (max_w < box.width) box.width = max_w;
    if (box.width < 200.f) box.width = 200.f;
    box.height = want_h;
    const float max_h = view_h - top_margin;
    if (max_h < box.height) box.height = max_h;
    if (box.height < 180.f) box.height = 180.f;
    return box;
}

// Equal-width footer buttons: preferred width, shrunk so `count` buttons and
// `count - 1` gaps fit in `avail` px. Never returns less than 40 px so a
// label stays readable even on the smallest window.
inline float modal_button_width(float avail, int count, float preferred, float spacing) {
    if (count < 1) count = 1;
    const float gaps = spacing * static_cast<float>(count - 1);
    const float share = (avail - gaps) / static_cast<float>(count);
    float width = preferred < share ? preferred : share;
    if (width < 40.f) width = 40.f;
    return width;
}

// Height left for a scrolling child inside the modal: the box height minus
// the fixed rows above and below it, never under `min_h`.
inline float modal_child_height(float box_h, float reserved, float min_h) {
    const float left = box_h - reserved;
    return left < min_h ? min_h : left;
}

} // namespace cae::ui::fx
