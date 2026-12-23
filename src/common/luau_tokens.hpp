#pragma once

#include <cstddef>

namespace cae::luau_tokens {

enum class Kind { Default, Comment, String, Number, Identifier, Punctuation, Bracket };

struct Token {
    const char* begin = nullptr;
    const char* end = nullptr;
    Kind kind = Kind::Default;
    int depth = 0; // pair level for Kind::Bracket (0 = outermost)
};

// Reads one token from [begin, end). Always consumes at least one byte.
// `depth` carries the bracket nesting across calls on the same line; the
// caller resets it to 0 at the start of each line. Openers and their matching
// closer get the same depth, so they can share a color.
Token next(const char* begin, const char* end, int& depth);

} // namespace cae::luau_tokens
