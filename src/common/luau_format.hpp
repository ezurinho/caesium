#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::luau_format {

// Formatting settings. Indent width is clamped to 2..8 steps of spaces.
struct Options {
    int indent_width = 4;
    bool trim_trailing = true;
};

// One before/after row for the format preview modal. `line` is 1-based.
struct Row {
    int line = 0;
    std::string before;
    std::string after;
};

struct Result {
    bool ok = false;
    bool changed = false;
    std::string text;
    // Selection mapped onto the formatted text. An empty selection formats the
    // whole document and comes back as (0, 0).
    size_t sel_start = 0;
    size_t sel_end = 0;
    size_t formatted_lines = 0;
    size_t changed_lines = 0;
};

struct Preview {
    bool ok = false;
    bool changed = false;
    size_t formatted_lines = 0;
    size_t lines_changed = 0;
    std::vector<Row> rows;
};

// Formats a whole Luau document (empty selection) or the complete lines touched
// by [sel_start, sel_end). It reindents block keywords (function, if, for,
// while, do, repeat, end, until, else, elseif, then), indents multiline
// brackets, avoids single-line `if ... else ...` expressions, and skips strings,
// comments and long-bracket literals. Existing line endings and trailing
// newline are preserved; lines inside a multiline string or comment are left
// untouched. Never throws.
Result format(const std::string& text, size_t sel_start, size_t sel_end,
              Options options = {});

// Same as format() plus up to `max_rows` changed-line rows for the preview.
Preview preview(const std::string& text, size_t sel_start, size_t sel_end,
                Options options = {}, size_t max_rows = 8);

} // namespace cae::luau_format
