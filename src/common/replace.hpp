#pragma once

#include <cstddef>
#include <string>

namespace cae::replace {

// Outcome of a replace operation. `ok` is true only when at least one
// replacement was made and the new text is in `text`. `offset` and `length`
// point at the first inserted text in the new text.
struct Result {
    std::string text;
    size_t count = 0;
    size_t offset = std::string::npos;
    size_t length = 0;
    bool ok = false;
};

// Non-overlapping matches of needle in text. Case folding is ASCII-only so
// offsets keep the byte layout of UTF-8 input. Empty needle has no matches.
size_t count_matches(const std::string& text, const std::string& needle, bool match_case);

// Replaces every non-overlapping match. An empty needle is refused (ok=false).
Result replace_all(const std::string& text, const std::string& needle,
                   const std::string& replacement, bool match_case);

// Replaces the first match at or after `cursor`; wraps to the start when no
// match follows. An empty needle or no match anywhere gives ok=false and the
// input text untouched.
Result replace_next(const std::string& text, size_t cursor, const std::string& needle,
                    const std::string& replacement, bool match_case);

} // namespace cae::replace
