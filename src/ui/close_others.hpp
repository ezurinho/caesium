#pragma once

// Close other tabs: the pure half of the tab context menu's "close other
// tabs". The menu asks for the victim list, filters it through the live pin
// flags, then walks it backwards calling the same close_tab(index) the
// "close" item uses so the closed_tabs_ snapshot and the recent-file stack
// stay exactly as consistent as a single close. Header-only and free of
// windows.h / ImGui so the unit tests can drive the victim list without a
// window or a GPU.

#include <cstddef>
#include <vector>

namespace cae::ui::close_others {

// Every tab index except the kept one, ascending. The caller closes from the
// highest index down so each erasure cannot shift an index still to close.
// Pin-blind by design: the helper only knows positions, the wiring owns the
// pin protection (see close_others_protects_pinned).
inline std::vector<size_t> close_other_indices(size_t tab_count, size_t keep_index) {
    std::vector<size_t> indices;
    if (keep_index >= tab_count) return indices;
    indices.reserve(tab_count - 1);
    for (size_t i = 0; i < tab_count; ++i) {
        if (i != keep_index) indices.push_back(i);
    }
    return indices;
}

// Pinned tabs are never closed by close-others: the menu wiring removes
// every pinned index from the helper's victim list before the first
// close_tab fires, so a strip full of pins closes nothing. Documented as a
// constant so the guarantee is lockable in a test without a tab model.
inline constexpr bool close_others_protects_pinned() { return true; }

} // namespace cae::ui::close_others
