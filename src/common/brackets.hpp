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

} // namespace cae::brackets
