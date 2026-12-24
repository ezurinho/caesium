#pragma once

#include <cstddef>
#include <string>

namespace cae::brackets {

struct Match {
    bool ok = false;
    char open = 0;        // opening bracket of the pair that matched
    char close = 0;       // closing bracket of the pair that matched
    size_t from = 0;      // offset of the bracket the jump started from
    size_t to = 0;        // offset of the matching bracket
    bool forward = false; // true when jumping from an opener to its closer
    std::string error;    // human-readable reason when ok is false
};

// Returns the offset of the bracket the cursor sits on (the character at
// `cursor`) or directly after (the character at cursor - 1). Returns
// std::string::npos when neither character is ( ) [ ] { or }.
size_t bracket_at(const std::string& text, size_t cursor);

// Finds the matching bracket for the one at or directly before `cursor`.
// Brackets inside Lua strings ('...', "...", [[...]], [=[...]=]) and comments
// (-- line, --[[ block ]], --[=[ block ]=]) are ignored, so a quoted ")" never
// closes a real "(". Nesting of all three bracket kinds is tracked; hitting a
// closer that does not match the innermost opener fails with a "mismatched"
// error, and an unbalanced bracket fails with "unmatched". The scan never
// modifies the text: `from` and `to` are byte offsets into it.
Match match(const std::string& text, size_t cursor);

// The bracket pair to highlight under the cursor: the bracket at or directly
// before `cursor` and its partner. `found` is false when the cursor is not on
// a bracket or the bracket sits inside a string or comment. When the bracket
// has no partner, `matched` is false and `to` equals `from` so the caller can
// mark the lone bracket.
struct Highlight {
    bool found = false;
    bool matched = false;
    size_t from = 0;
    size_t to = 0;
    bool forward = false;
};

Highlight highlight(const std::string& text, size_t cursor);

} // namespace cae::brackets
