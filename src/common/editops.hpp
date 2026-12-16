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
    size_t removed = 0;  // lines dropped by dedupe_lines (0 for other edits)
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

// Sorts the lines touched by [sel_start, sel_end) by their length (without the
// trailing CR of a CRLF line), shortest first or longest first. An empty
// selection sorts every line. Equal lengths keep their original order, lines
// keep their own text and trailing newline, and the selection maps onto the
// sorted block.
LinesResult sort_lines_by_length(const std::string& text, size_t sel_start, size_t sel_end,
                                 bool descending);

// Drops repeated lines from the block touched by [sel_start, sel_end), keeping
// the first occurrence of each line in order. An empty selection runs over the
// whole document. removed counts the dropped lines; changed is false when every
// line was unique. Lines outside the block and the trailing newline stay put.
LinesResult dedupe_lines(const std::string& text, size_t sel_start, size_t sel_end);

// Strips trailing spaces, tabs and carriage returns from the lines touched by
// [sel_start, sel_end), or from every line when the selection is empty. The
// selection is mapped onto the trimmed text.
LinesResult trim_trailing_whitespace(const std::string& text, size_t sel_start, size_t sel_end);

// Moves the block of lines touched by [sel_start, sel_end) by one line: up when
// `direction` is negative, down when it is positive. With an empty selection
// the line holding the offset moves and the cursor keeps its column. Nothing
// moves at the first line (up) or the last line (down): changed is false and
// the text and selection come back untouched. The trailing newline stays put
// and the selection follows the block.
LinesResult move_lines(const std::string& text, size_t sel_start, size_t sel_end, int direction);

// Adds one 4-space indent to every non-blank line touched by [sel_start,
// sel_end), or to the line holding the offset when the selection is empty.
// Changed is false when the block holds no text to indent. The selection is
// mapped onto the indented block and a cursor keeps its column, shifted by the
// indent its own line gained.
LinesResult indent_lines(const std::string& text, size_t sel_start, size_t sel_end);

// Removes one indent step (up to 4 leading spaces, or a single tab) from every
// line touched by [sel_start, sel_end), or from the line holding the offset
// when the selection is empty. Lines with nothing to remove are left alone;
// changed is false when no line moved left.
LinesResult outdent_lines(const std::string& text, size_t sel_start, size_t sel_end);

// Toggles Lua line comments ("-- ") on every line touched by the selection, or
// on the cursor line when the selection is empty. Blank lines are left alone;
// when all non-blank lines are already commented the marker is removed,
// otherwise it is added to the lines that do not have it yet. The selection
// is mapped onto the new text.
CommentResult toggle_comment(const std::string& text, size_t sel_start, size_t sel_end);

// Rewrites every line break in the document to LF (crlf=false) or CRLF
// (crlf=true). Lone CR, LF and CRLF all count as one break, so running it
// twice never doubles characters. The selection is mapped onto the new text
// and changed is false when the document already uses the requested ending.
LinesResult normalize_line_endings(const std::string& text, size_t sel_start,
                                   size_t sel_end, bool crlf);

// Makes sure the document ends with exactly one line break (present=true) or
// no trailing line break at all (present=false). Empty documents stay empty.
LinesResult final_newline(const std::string& text, size_t sel_start, size_t sel_end,
                          bool present);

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
