#pragma once

#include <string>
#include <vector>

namespace cae::guides {

// One line that shows indent guides: the 0-based line number and how many
// guide columns it draws.
struct LineGuide {
    int line = 0;
    int columns = 0;
};

// For each non-blank line, how many indent guides it shows: the leading
// whitespace measured in columns (a tab advances to the next tab stop) divided
// by indent_width, capped at max_levels. Lines with no indent and blank lines
// get no entry. A non-positive indent_width or max_levels gives an empty list.
std::vector<LineGuide> for_text(const std::string& text, int tab_size, int indent_width,
                                int max_levels = 8);

} // namespace cae::guides
