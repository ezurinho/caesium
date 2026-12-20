#pragma once

// Pure logic behind the hub game filter: a small dropdown next to the hub
// search listing the distinct games across the current listings; picking one
// narrows the visible rows to that game, "All" clears the filter. Composes
// with the palette ranking and the sort-by-runs toggle — the game filter
// only drops rows, it never reorders. Header-only and free of windows.h /
// ImGui so the unit tests can drive it without a window or a network.

#include "common/scripthub.hpp"

#include <string>
#include <vector>

namespace cae::ui::fx {

// The distinct game names across the entries, in stable listing order (the
// order the first occurrence appears in). Empty game fields never become a
// filter choice — a listing without a game stays visible under every pick.
inline std::vector<std::string> hub_games(const std::vector<hub::Entry>& entries) {
    std::vector<std::string> games;
    for (const hub::Entry& entry : entries) {
        if (entry.game.empty()) continue;
        bool seen = false;
        for (const std::string& game : games) {
            if (game == entry.game) {
                seen = true;
                break;
            }
        }
        if (!seen) games.push_back(entry.game);
    }
    return games;
}

// The dropdown's row labels: "All" first, then the distinct games.
inline std::vector<std::string> hub_game_choices(const std::vector<hub::Entry>& entries) {
    std::vector<std::string> choices;
    choices.push_back("All");
    for (const std::string& game : hub_games(entries)) choices.push_back(game);
    return choices;
}

// Applies the game filter to an already-ranked list of row indices: keep the
// rows whose entry's game is `game`, stable order kept. An empty or "All"
// game is a no-op pass-through, and an empty result just comes back empty —
// the hub draws its muted "no scripts match" row for that, same as a dead
// text filter. Unknown games (a filter for a listing that scrolled away)
// filter everything out rather than guessing.
inline std::vector<int> hub_rows_by_game(const std::vector<hub::Entry>& entries,
                                         const std::vector<int>& ranked_rows,
                                         const std::string& game) {
    if (game.empty() || game == "All") return ranked_rows;
    std::vector<int> rows;
    rows.reserve(ranked_rows.size());
    for (const int index : ranked_rows) {
        if (entries[static_cast<size_t>(index)].game == game) rows.push_back(index);
    }
    return rows;
}

} // namespace cae::ui::fx
