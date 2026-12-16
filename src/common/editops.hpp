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

struct LinesResult {
    bool ok = false;
    bool changed = false;
    std::string text;
    size_t sel_start = 0;
    size_t sel_end = 0;
};

// Sorts the lines touched by [sel_start, sel_end) in byte order. An empty
// selection sorts every line of the document. Lines keep their own text
// (a trailing '\r' stays with its line); nothing outside the block moves and
// the final newline is preserved. The sort is stable, so equal lines stay in
// their original order. The selection is mapped onto the sorted block.
LinesResult sort_lines(const std::string& text, size_t sel_start, size_t sel_end,
                       bool descending);

// Strips trailing spaces, tabs and carriage returns from the lines touched by
// [sel_start, sel_end), or from every line when the selection is empty. The
// selection is mapped onto the trimmed text.
LinesResult trim_trailing_whitespace(const std::string& text, size_t sel_start, size_t sel_end);

// Toggles Lua line comments ("-- ") on every line touched by the selection, or
// on the cursor line when the selection is empty. Blank lines are left alone;
// when all non-blank lines are already commented the marker is removed,
// otherwise it is added to the lines that do not have it yet. The selection
// is mapped onto the new text.
CommentResult toggle_comment(const std::string& text, size_t sel_start, size_t sel_end);

// Result of a typing helper: text after the edit and where the cursor lands.
struct TypingResult {
    bool ok = false;
    bool changed = false;
    std::string text;
    size_t cursor = 0;
};

// Called after the editor inserted the newline for Enter: when the previous
// line opens a block (ends with then/do/function/else/repeat or { ( [), adds
// one indent (4 spaces) on the new line. Existing indentation copied by the
// editor is kept.
TypingResult auto_indent(const std::string& text, size_t cursor);

// Called after one character was typed at cursor-1: opens pairs for ( [ { ' "
// by inserting the closer at the cursor (cursor stays inside the pair), and
// skips over a closer or quote already at the cursor (removes the duplicate
// typed character right before it; cursor stays after the existing closer).
TypingResult auto_pair(const std::string& text, size_t cursor, char typed);

// Called after Backspace removed `removed` just before the cursor: when the
// removed character opened a pair and its closer sits at the cursor, removes
// the closer too.
TypingResult pair_backspace(const std::string& text, size_t cursor, char removed);

} // namespace cae::editops
