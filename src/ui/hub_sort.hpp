#pragma once

// Pure logic behind the Script Hub's "sort by runs" toggle: the visible rows
// reorder by per-listing run count (descending) instead of the filter's
// ranking order. Header-only and free of windows.h / ImGui so the unit tests
// can drive it without a window.

#include "common/scripthub.hpp"

#include <algorithm>
#include <vector>

namespace cae::ui::fx {

// Stable sort of the visible row indices by run count, most run first. Ties
// (including two listings never run) keep the incoming order, so turning the
// toggle off and on again always lands on the same list. The indices point
// into `entries`; anything absent from the counters sorts as zero runs.
inline std::vector<int> hub_rows_by_runs(const std::vector<hub::Entry>& entries,
                                         const hub::RunCounts& runs,
                                         const std::vector<int>& rows) {
    std::vector<int> sorted = rows;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [&entries, &runs](int a, int b) {
                         return hub::run_count(runs, entries[static_cast<size_t>(a)]) >
                                hub::run_count(runs, entries[static_cast<size_t>(b)]);
                     });
    return sorted;
}

} // namespace cae::ui::fx
