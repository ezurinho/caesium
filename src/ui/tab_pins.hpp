#pragma once

// Tab pinning: pinned tabs hold the front of the tab bar and never drop out
// of the tab-limit eviction — when the tab model is full the oldest unpinned
// tab is the one that goes. Header-only and free of windows.h / ImGui so the
// unit tests can drive the ordering and the eviction pick without a window
// or a GPU.

#include <vector>

namespace cae::ui::pins {

// Stable reorder for the tab strip: pinned tabs first, the original relative
// order kept inside each group. Returns the mapping new_index -> old_index
// so the caller can move parallel per-tab storage (editors) the same way.
inline std::vector<int> pinned_first_order(const std::vector<bool>& pinned) {
    std::vector<int> order;
    order.reserve(pinned.size());
    for (size_t i = 0; i < pinned.size(); ++i) {
        if (pinned[i]) order.push_back(static_cast<int>(i));
    }
    for (size_t i = 0; i < pinned.size(); ++i) {
        if (!pinned[i]) order.push_back(static_cast<int>(i));
    }
    return order;
}

// The tab the eviction takes: the oldest unpinned one (the first unpinned
// slot in strip order). -1 when every tab is pinned (or none exist) — a
// pinned tab never drops out, and a bar of pins refuses the new tab instead.
inline int first_unpinned_index(const std::vector<bool>& pinned) {
    for (size_t i = 0; i < pinned.size(); ++i) {
        if (!pinned[i]) return static_cast<int>(i);
    }
    return -1;
}

} // namespace cae::ui::pins
