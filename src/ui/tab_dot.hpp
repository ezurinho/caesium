#pragma once

// Pure logic behind the unsaved-changes dot (0.78.0): a small dot next to a
// tab's label while that tab holds unsaved edits (the dirty flag the tab
// model already carries). Header-only and free of windows.h / ImGui so the
// unit tests can drive the visibility decision without a window or a GPU.

namespace cae::ui::dots {

// True when the tab strip paints the dot. Dirty is the whole story on a
// pinned tab — the pin bar lives on the left edge, the dot on the right, so
// both read at once; a pin never suppresses the dot. It hides during the
// inline rename (the edit replaces the label the dot would ride beside) and
// on an overflowing label, where the strip clips the text and the dot would
// render unreadably over the glyphs.
inline bool tab_dot_visible(bool dirty, bool pinned, bool renaming, bool label_overflow) {
    (void)pinned; // named for the call site: pinned is never a suppression
    return dirty && !renaming && !label_overflow;
}

// The strip clips a tab's label 32 px short of the tab's right edge (the
// close zone) and paints the dot just right of that clip; once the label is
// wide enough to reach the clip there is no clear gap and the dot collides
// with the glyphs. A degenerate tab width overflows.
inline bool tab_dot_overflows(float label_width, float tab_width) {
    if (tab_width <= 0.0f) return true;
    return label_width > tab_width - 32.0f;
}

} // namespace cae::ui::dots
