#pragma once

#include <cstddef>
#include <string>

namespace cae::editops {

struct DupResult {
    bool ok = false;
    std::string text;
    size_t cursor = 0;
};

struct CommentResult {
    bool ok = false;
    bool commented = false;
    std::string text;
    size_t sel_start = 0;
    size_t sel_end = 0;
};

// Duplicates the whole line that holds `cursor` (the copy goes right below it).
// The cursor lands at the same column on the copy. Returns ok=false only when
// the cursor cannot be clamped into the text.
DupResult duplicate_line(const std::string& text, size_t cursor);

// Toggles Lua line comments ("-- ") on every line touched by the selection, or
// on the cursor line when the selection is empty. Blank lines are left alone;
// when all non-blank lines are already commented the marker is removed,
// otherwise it is added to the lines that do not have it yet. The selection
// is mapped onto the new text.
CommentResult toggle_comment(const std::string& text, size_t sel_start, size_t sel_end);

} // namespace cae::editops
