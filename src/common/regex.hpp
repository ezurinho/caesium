#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::rx {

// One non-empty regular expression match inside a text.
struct Match {
    size_t start = 0;      // byte offset in the searched text
    size_t length = 0;     // byte length of the match
    std::string expanded;  // replacement with $1..$9 and $$ expanded
};

struct Result {
    bool ok = false;       // the pattern compiled
    std::string error;     // short message when it did not
    std::vector<Match> matches;
};

// True when `pattern` compiles as an ECMAScript regular expression. An empty
// pattern is valid. `error` gets a short message when it does not compile.
bool valid(const std::string& pattern, std::string& error);

// Every non-empty match of `pattern` in `text`, in order, with `replacement`
// expanded for each one ($1..$9, $$, $&). Case folding is ASCII when
// match_case is false. An empty pattern gives ok=true and no matches; a bad
// pattern gives ok=false and a short error.
Result find(const std::string& text, const std::string& pattern,
            const std::string& replacement, bool match_case);

} // namespace cae::rx
