#include "common/brackets.hpp"

#include <cstdint>
#include <vector>

namespace cae::brackets {

namespace {

bool is_open(char c) { return c == '(' || c == '[' || c == '{'; }
bool is_close(char c) { return c == ')' || c == ']' || c == '}'; }

bool matches(char open, char close) {
    return (open == '(' && close == ')') || (open == '[' && close == ']') ||
           (open == '{' && close == '}');
}

// Length of a Lua long-bracket opener at `at` ("[", zero or more "=", "[") or
// 0 when `at` does not start one.
size_t long_bracket_open(const std::string& text, size_t at) {
    if (at >= text.size() || text[at] != '[') return 0;
    size_t i = at + 1;
    while (i < text.size() && text[i] == '=') ++i;
    if (i < text.size() && text[i] == '[') return i - at + 1;
    return 0;
}

// Offset just past the matching closer of the long bracket starting at `at`
// with `open_len` opener bytes ([=[ has 3). Unterminated brackets run to the
// end of the text.
size_t skip_long_bracket(const std::string& text, size_t at, size_t open_len) {
    const size_t equals = open_len - 2;
    size_t i = at + open_len;
    while (i < text.size()) {
        if (text[i] == ']') {
            size_t j = i + 1;
            size_t seen = 0;
            while (j < text.size() && text[j] == '=' && seen < equals) {
                ++j;
                ++seen;
            }
            if (seen == equals && j < text.size() && text[j] == ']') return j + 1;
        }
        ++i;
    }
    return text.size();
}

// Offset just past the closing quote of the short string opening at `at`.
// Backslash escapes are skipped; a single-line string ends at the newline.
size_t skip_quoted(const std::string& text, size_t at) {
    const char quote = text[at];
    size_t i = at + 1;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\') {
            i += 2;
            continue;
        }
        if (c == quote) return i + 1;
        if (c == '\n') return i;
        ++i;
    }
    return text.size();
}

// Marks the byte of every bracket that is real code, clearing brackets that
// sit inside strings or comments.
std::vector<uint8_t> code_brackets(const std::string& text) {
    std::vector<uint8_t> mask(text.size(), 0);
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '-' && i + 1 < text.size() && text[i + 1] == '-') {
            const size_t open_len = long_bracket_open(text, i + 2);
            if (open_len > 0) {
                i = skip_long_bracket(text, i + 2, open_len);
                continue;
            }
            i += 2;
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (c == '\'' || c == '"') {
            i = skip_quoted(text, i);
            continue;
        }
        if (c == '[') {
            const size_t open_len = long_bracket_open(text, i);
            if (open_len > 0) {
                i = skip_long_bracket(text, i, open_len);
                continue;
            }
        }
        if (is_open(c) || is_close(c)) mask[i] = 1;
        ++i;
    }
    return mask;
}

Match fail(const std::string& error) {
    Match result;
    result.ok = false;
    result.error = error;
    return result;
}

Match fail_unmatched(char bracket) {
    return fail(std::string("unmatched '") + bracket + "'");
}

Match fail_mismatched(char found, char expected) {
    return fail(std::string("mismatched '") + found + "' against '" + expected + "'");
}

} // namespace

size_t bracket_at(const std::string& text, size_t cursor) {
    if (cursor < text.size() && (is_open(text[cursor]) || is_close(text[cursor]))) {
        return cursor;
    }
    if (cursor > 0 && cursor <= text.size()) {
        const size_t before = cursor - 1;
        if (is_open(text[before]) || is_close(text[before])) return before;
    }
    return std::string::npos;
}

Match match(const std::string& text, size_t cursor) {
    const size_t from = bracket_at(text, cursor);
    if (from == std::string::npos) return fail("no bracket at cursor");
    const std::vector<uint8_t> code = code_brackets(text);
    if (!code[from]) return fail("bracket is inside a string or comment");

    const char start = text[from];
    std::vector<char> stack;
    if (is_open(start)) {
        for (size_t i = from; i < text.size(); ++i) {
            if (!code[i]) continue;
            const char c = text[i];
            if (is_open(c)) {
                stack.push_back(c);
                continue;
            }
            if (!is_close(c)) continue;
            if (stack.empty() || !matches(stack.back(), c)) {
                return fail_mismatched(c, stack.empty() ? start : stack.back());
            }
            stack.pop_back();
            if (stack.empty()) {
                Match result;
                result.ok = true;
                result.open = start;
                result.close = c;
                result.from = from;
                result.to = i;
                result.forward = true;
                return result;
            }
        }
        return fail_unmatched(start);
    }

    for (size_t i = from + 1; i-- > 0;) {
        if (!code[i]) continue;
        const char c = text[i];
        if (is_close(c)) {
            stack.push_back(c);
            continue;
        }
        if (!is_open(c)) continue;
        if (stack.empty() || !matches(c, stack.back())) {
            return fail_mismatched(c, stack.empty() ? start : stack.back());
        }
        stack.pop_back();
        if (stack.empty()) {
            Match result;
            result.ok = true;
            result.open = c;
            result.close = start;
            result.from = from;
            result.to = i;
            result.forward = false;
            return result;
        }
    }
    return fail_unmatched(start);
}

Highlight highlight(const std::string& text, size_t cursor) {
    Highlight out;
    const size_t at = bracket_at(text, cursor);
    if (at == std::string::npos) return out;
    const Match found = match(text, cursor);
    if (found.error.rfind("bracket is inside", 0) == 0) return out;
    out.found = true;
    out.from = at;
    out.matched = found.ok;
    out.to = found.ok ? found.to : at;
    out.forward = found.ok ? found.forward : is_open(text[at]);
    return out;
}

} // namespace cae::brackets
