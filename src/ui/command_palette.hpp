#pragma once

// Pure logic behind the Ctrl+K command palette and the last-tab restore.
// Header-only and free of windows.h / ImGui so the unit tests can drive the
// filtering, scoring and clamping rules without a window, a GPU or a
// settings file.

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cae::ui::fx {

// One Ctrl+K command: label is the shown name, detail the muted right column
// and command the action id the App dispatches on.
struct CommandEntry {
    std::string label;
    std::string detail;
    std::string command;
};

inline std::string palette_lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// Score of a lowercased query against a lowercased haystack: -1 no match,
// else the quality — 3 prefix, 2 word start (after a space, slash, dash or
// colon), 1 substring anywhere. An empty query matches everything neutrally.
inline int palette_score(const std::string& haystack_lower, const std::string& query_lower) {
    if (query_lower.empty()) return 0;
    const size_t at = haystack_lower.find(query_lower);
    if (at == std::string::npos) return -1;
    if (at == 0) return 3;
    const char previous = haystack_lower[at - 1];
    if (previous == ' ' || previous == '/' || previous == '-' || previous == ':') return 2;
    return 1;
}

// Filters the command list for `query` (case-insensitive over label and
// detail), best score first with ties keeping the original order. At most
// `max_shown` indices come back; a non-positive cap returns nothing.
inline std::vector<int> command_palette_matches(const std::vector<CommandEntry>& entries,
                                                const std::string& query, int max_shown) {
    std::vector<int> matches;
    if (max_shown <= 0) return matches;
    const std::string query_lower = palette_lower(query);
    struct Ranked {
        int index;
        int score;
    };
    std::vector<Ranked> ranked;
    for (size_t i = 0; i < entries.size(); ++i) {
        const int label_score = palette_score(palette_lower(entries[i].label), query_lower);
        const int detail_score = palette_score(palette_lower(entries[i].detail), query_lower);
        const int score = std::max(label_score, detail_score);
        if (score < 0) continue;
        ranked.push_back({static_cast<int>(i), score});
    }
    std::stable_sort(ranked.begin(), ranked.end(),
                     [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
    if (static_cast<int>(ranked.size()) > max_shown) {
        ranked.resize(static_cast<size_t>(max_shown));
    }
    matches.reserve(ranked.size());
    for (const Ranked& row : ranked) matches.push_back(row.index);
    return matches;
}

// Selection step for the overlay: wraps in both directions and never escapes
// an empty or single-row list. `shown` is the number of visible rows.
inline int command_palette_step(int selected, int shown, int step) {
    if (shown <= 0) return 0;
    return (((selected + step) % shown) + shown) % shown;
}

// The persisted last tab is clamped into the live tab count: a corrupted or
// oversized value falls back to the first tab, no tabs means none (-1).
inline int clamp_last_tab(int index, size_t tab_count) {
    if (tab_count == 0) return -1;
    if (index < 0 || index >= static_cast<int>(tab_count)) return 0;
    return index;
}

} // namespace cae::ui::fx
