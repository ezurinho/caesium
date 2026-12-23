#include "common/luau_tokens.hpp"

#include <cctype>

namespace cae::luau_tokens {

namespace {

bool is_ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// Length of a long bracket opener at `p` ("[", zero or more "=", "[") or 0.
size_t long_open(const char* p, const char* end) {
    if (p >= end || *p != '[') return 0;
    const char* q = p + 1;
    while (q < end && *q == '=') ++q;
    if (q < end && *q == '[') return static_cast<size_t>(q - p) + 1;
    return 0;
}

// Offset just past the closer of the long bracket starting at `p` with
// `open_len` bytes. Runs to `end` when the closer is not on this line.
const char* long_close(const char* p, const char* end, size_t open_len) {
    const size_t equals = open_len - 2;
    const char* q = p + open_len;
    while (q < end) {
        if (*q == ']') {
            const char* r = q + 1;
            size_t seen = 0;
            while (r < end && *r == '=' && seen < equals) {
                ++r;
                ++seen;
            }
            if (seen == equals && r < end && *r == ']') return r + 1;
        }
        ++q;
    }
    return end;
}

const char* quoted_end(const char* p, const char* end) {
    const char quote = *p;
    const char* q = p + 1;
    while (q < end) {
        if (*q == '\\') {
            q += 2;
            continue;
        }
        if (*q == quote) return q + 1;
        ++q;
    }
    return end;
}

const char* number_end(const char* p, const char* end) {
    const char* q = p;
    if (q + 1 < end && q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) {
        q += 2;
        while (q < end && (std::isxdigit(static_cast<unsigned char>(*q)) || *q == '_')) ++q;
        return q;
    }
    while (q < end && (is_digit(*q) || *q == '_')) ++q;
    if (q < end && *q == '.') {
        ++q;
        while (q < end && (is_digit(*q) || *q == '_')) ++q;
    }
    if (q < end && (*q == 'e' || *q == 'E')) {
        const char* save = q;
        ++q;
        if (q < end && (*q == '+' || *q == '-')) ++q;
        if (q < end && is_digit(*q)) {
            while (q < end && is_digit(*q)) ++q;
        } else {
            q = save;
        }
    }
    return q;
}

} // namespace

Token next(const char* begin, const char* end, int& depth) {
    Token tok;
    tok.begin = begin;
    tok.end = begin + 1;
    if (begin >= end) {
        tok.end = end;
        return tok;
    }
    const char c = *begin;
    if (std::isspace(static_cast<unsigned char>(c))) {
        const char* q = begin + 1;
        while (q < end && std::isspace(static_cast<unsigned char>(*q))) ++q;
        tok.end = q;
        tok.kind = Kind::Default;
        return tok;
    }
    if (c == '-' && begin + 1 < end && begin[1] == '-') {
        tok.end = end;
        tok.kind = Kind::Comment;
        return tok;
    }
    if (c == '"' || c == '\'') {
        tok.end = quoted_end(begin, end);
        tok.kind = Kind::String;
        return tok;
    }
    if (const size_t open = long_open(begin, end); open > 0) {
        tok.end = long_close(begin, end, open);
        tok.kind = Kind::String;
        return tok;
    }
    if (is_digit(c) || (c == '.' && begin + 1 < end && is_digit(begin[1]))) {
        tok.end = number_end(begin, end);
        tok.kind = Kind::Number;
        return tok;
    }
    if (is_ident_start(c)) {
        const char* q = begin + 1;
        while (q < end && is_ident_char(*q)) ++q;
        tok.end = q;
        tok.kind = Kind::Identifier;
        return tok;
    }
    if (c == '(' || c == '[' || c == '{') {
        tok.kind = Kind::Bracket;
        tok.depth = depth;
        ++depth;
        return tok;
    }
    if (c == ')' || c == ']' || c == '}') {
        depth = depth > 0 ? depth - 1 : 0;
        tok.kind = Kind::Bracket;
        tok.depth = depth;
        return tok;
    }
    tok.kind = Kind::Punctuation;
    return tok;
}

} // namespace cae::luau_tokens
