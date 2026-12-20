#pragma once

// Pure logic behind the Script Hub filter row. Reuses the command palette
// scoring (prefix > word start > substring) so the hub filter ranks with the
// same quality order the Ctrl+K overlay uses. Header-only and free of
// windows.h / ImGui so the unit tests can drive it without a window.

#include "common/scripthub.hpp"
#include "ui/command_palette.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace cae::ui::fx {

// Best palette score for one hub row: the lowercased query scores against
// the title, the game and the source, and the row ranks as the best of the
// three. An empty query scores 0 and keeps the listing order.
inline int hub_row_score(const hub::Entry& entry, const std::string& query_lower) {
    const int title_score = palette_score(palette_lower(entry.title), query_lower);
    const int game_score = palette_score(palette_lower(entry.game), query_lower);
    const int source_score = palette_score(palette_lower(entry.source), query_lower);
    return std::max({title_score, game_score, source_score});
}

// Selected row under a filter, for the keyboard-first hub: arrow keys move a
// selection highlight over the ranked rows and Enter runs it. Returns the new
// selected display-row index after moving `delta` rows in a list of `count`
// visible rows. An empty list (count <= 0) is always -1. Up from the top row
// wraps to the last row, Down from the last row wraps to the first; a
// selection past a shrunk list re-enters at the nearest end the movement
// comes from (Up -> last row, Down/none -> first row) and delta == 0 clamps
// an out-of-range selection instead of moving it.
inline int hub_selection_move(int selected, int count, int delta) {
    if (count <= 0) return -1;
    if (selected < 0 || selected >= count) {
        if (delta == 0) return selected < 0 ? -1 : count - 1;
        return delta < 0 ? count - 1 : 0;
    }
    const int moved = (selected + delta) % count;
    return moved < 0 ? moved + count : moved;
}

// Visible hub rows: the same gating the hub already applies (query, source,
// keyless, favorites-only, recently-run-only) plus a palette ranking, best
// score first with ties keeping the listing order. The indices point into
// `entries`; an empty result leaves the muted "no scripts match" row to draw.
inline std::vector<int> hub_search_rows(const std::vector<hub::Entry>& entries,
                                        const std::string& query, const std::string& source,
                                        bool only_keyless, bool favorites_only, bool recent_only,
                                        const std::vector<std::string>& favorites,
                                        const std::vector<std::string>& recent) {
    const std::string query_lower = palette_lower(query);
    struct Ranked {
        int index;
        int score;
    };
    std::vector<Ranked> ranked;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!hub::matches_list(entries[i], query, source, only_keyless, favorites_only,
                               recent_only, favorites, recent)) {
            continue;
        }
        ranked.push_back({static_cast<int>(i), hub_row_score(entries[i], query_lower)});
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
    std::vector<int> rows;
    rows.reserve(ranked.size());
    for (const Ranked& row : ranked) rows.push_back(row.index);
    return rows;
}

} // namespace cae::ui::fx
