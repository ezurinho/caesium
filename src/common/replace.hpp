#pragma once

#include <cstddef>
#include <string>
#include <vector>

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
// With whole_word, a match must not touch a letter, digit or underscore on
// either side.
size_t count_matches(const std::string& text, const std::string& needle, bool match_case,
                     bool whole_word = false);

// Replaces every non-overlapping match. An empty needle is refused (ok=false).
Result replace_all(const std::string& text, const std::string& needle,
                   const std::string& replacement, bool match_case,
                   bool whole_word = false);

// Replaces the first match at or after `cursor`; wraps to the start when no
// match follows. An empty needle or no match anywhere gives ok=false and the
// input text untouched.
Result replace_next(const std::string& text, size_t cursor, const std::string& needle,
                    const std::string& replacement, bool match_case,
                    bool whole_word = false);

// Dry-run summary of replace all: how many matches, on how many distinct
// lines, and up to `max_rows` examples (1-based line number, matched text and
// replacement). Nothing is modified. Empty needle gives an empty preview.
struct PreviewRow {
    size_t line = 0;
    std::string before;
    std::string after;
};

struct Preview {
    size_t count = 0;
    size_t lines = 0;
    std::vector<PreviewRow> rows;
};

Preview preview(const std::string& text, const std::string& needle,
                const std::string& replacement, bool match_case, size_t max_rows = 4,
                bool whole_word = false);

} // namespace cae::replace
