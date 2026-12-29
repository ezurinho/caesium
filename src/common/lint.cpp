#include "common/lint.hpp"

#include "common/symbols.hpp"
#include "common/roblox_api.hpp"
#include "common/api_hover.hpp"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace cae {

namespace {

bool is_ident_char(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

// True when `text` at `at` starts a long bracket with `eq` equals signs:
// `[` `=`{eq} `[` when opening, `]` `=`{eq} `]` when closing.
bool long_bracket_at(std::string_view text, size_t at, size_t eq, char edge) {
    if (at >= text.size() || text[at] != edge) return false;
    if (at + eq + 1 >= text.size()) return false;
    for (size_t k = 0; k < eq; ++k) {
        if (text[at + 1 + k] != '=') return false;
    }
    return text[at + 1 + eq] == edge;
}

void blank(std::string& out, size_t from, size_t to) {
    for (size_t p = from; p < to && p < out.size(); ++p) {
        if (out[p] != '\n') out[p] = ' ';
    }
}

// Replaces the body of every comment with spaces and every string literal
// with `marker` at its first byte plus spaces, so the scanners below only see
// code. Newlines stay, so line numbers hold. A space marker hides strings
// completely; the 0x01 marker leaves one token where a string value was.
std::string mask_source(std::string_view source, char marker) {
    std::string out(source);
    const size_t n = out.size();
    size_t i = 0;
    while (i < n) {
        const char c = out[i];
        const bool comment = c == '-' && i + 1 < n && out[i + 1] == '-';
        if (comment) {
            // Check for a long comment `--[=[` after the dashes: `[`, then
            // `=` signs, then `[`. The close has the same number of `=` signs.
            size_t eq = 0;
            size_t p = i + 2;
            if (p < n && out[p] == '[') {
                ++p;
                while (p < n && out[p] == '=') { ++eq; ++p; }
                if (p < n && out[p] == '[') {
                    const size_t start = i;
                    i = p + 1;
                    while (i < n && !long_bracket_at(out, i, eq, ']')) ++i;
                    i = i < n ? i + eq + 2 : n;
                    blank(out, start, i);
                    continue;
                }
            }
            const size_t start = i;
            while (i < n && out[i] != '\n') ++i;
            blank(out, start, i);
            continue;
        }
        if (c == '[' && i + 1 < n && (out[i + 1] == '[' || out[i + 1] == '=')) {
            size_t eq = 0;
            size_t p = i + 1;
            while (p < n && out[p] == '=') { ++eq; ++p; }
            if (p < n && out[p] == '[') {
                const size_t start = i;
                i = p + 1;
                while (i < n && !long_bracket_at(out, i, eq, ']')) ++i;
                i = i < n ? i + eq + 2 : n;
                blank(out, start, i);
                if (marker != ' ') out[start] = marker;
                continue;
            }
        }
        if (c == '"' || c == '\'' || c == '`') {
            const size_t start = i;
            ++i;
            // Backtick strings (Luau interpolated strings) may span lines.
            while (i < n && (c == '`' || out[i] != '\n')) {
                if (out[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (out[i] == c) { ++i; break; }
                ++i;
            }
            blank(out, start, i);
            if (marker != ' ') out[start] = marker;
            continue;
        }
        ++i;
    }
    return out;
}

std::string strip_comments_and_strings(std::string_view source) {
    return mask_source(source, ' ');
}

// Strings become one placeholder token so the token checks can count values
// without reading string text.
std::string mask_strings(std::string_view source) {
    return mask_source(source, '\x01');
}

struct Deprecated {
    const char* name;
    const char* replacement;
};

constexpr Deprecated kDeprecated[] = {
    {"wait", "task.wait"},
    {"spawn", "task.spawn"},
    {"delay", "task.delay"},
};

struct DeprecatedCall {
    size_t offset = 0;  // offset of the name in the source
    const Deprecated* item = nullptr;
};

// Bare global calls in the stripped code, in source order. A name is skipped
// when it is part of a longer identifier (`my_wait(`), a member (`task.wait(`,
// `obj:wait(`) or a definition (`function wait(`).
std::vector<DeprecatedCall> find_deprecated(const std::string& code) {
    std::vector<DeprecatedCall> calls;
    for (const Deprecated& item : kDeprecated) {
        const std::string needle = std::string(item.name) + "(";
        size_t at = 0;
        while ((at = code.find(needle, at)) != std::string::npos) {
            const size_t begin = at;
            at += needle.size();
            if (begin > 0) {
                const char before = code[begin - 1];
                if (is_ident_char(before) || before == '.' || before == ':') continue;
            }
            if (begin >= 9 && code.compare(begin - 9, 9, "function ") == 0) continue;
            calls.push_back({begin, &item});
        }
    }
    std::sort(calls.begin(), calls.end(), [](const DeprecatedCall& a, const DeprecatedCall& b) {
        return a.offset < b.offset;
    });
    return calls;
}

int line_of(std::string_view code, size_t offset) {
    int line = 1;
    for (size_t i = 0; i < offset && i < code.size(); ++i) {
        if (code[i] == '\n') ++line;
    }
    return line;
}

// Byte column (0-based) of an offset inside its line.
int column_of(std::string_view code, size_t offset) {
    size_t start = offset;
    while (start > 0 && code[start - 1] != '\n') --start;
    return static_cast<int>(offset - start);
}

struct Token {
    size_t start = 0;
    std::string text;
    bool member = false; // right after `.` or `:`: a field, never a local
};

// Words in the stripped code: the keyword checks and the unused-local count
// both walk this list, so comments and strings never count as a use.
std::vector<Token> tokens_of(const std::string& code) {
    std::vector<Token> out;
    const size_t n = code.size();
    size_t i = 0;
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(code[i]);
        if (std::isalpha(c) || c == '_') {
            const size_t begin = i;
            while (i < n && (std::isalnum(static_cast<unsigned char>(code[i])) || code[i] == '_')) ++i;
            size_t p = begin;
            while (p > 0 && (code[p - 1] == ' ' || code[p - 1] == '\t')) --p;
            const bool member = p > 0 && (code[p - 1] == '.' || code[p - 1] == ':');
            out.push_back({begin, code.substr(begin, i - begin), member});
            continue;
        }
        ++i;
    }
    return out;
}

// First identifier inside `piece` (type annotations and attributes ride after
// the name and never become a second declaration).
std::string first_ident(const std::string& piece, size_t* at = nullptr) {
    size_t i = 0;
    while (i < piece.size() && !(std::isalpha(static_cast<unsigned char>(piece[i])) || piece[i] == '_')) ++i;
    const size_t begin = i;
    while (i < piece.size() && (std::isalnum(static_cast<unsigned char>(piece[i])) || piece[i] == '_')) ++i;
    if (at) *at = begin;
    return piece.substr(begin, i - begin);
}

// Walks one `local` statement: `local a = 1`, `local a, b = f()`,
// `local x: number = 2`, `local x <const> = 3`. Returns the declared names
// with their offset in `code`, in order.
struct Declared {
    std::string name;
    size_t offset = 0;
};

std::vector<Declared> local_decl_names(const std::string& code, size_t from) {
    std::vector<Declared> names;
    size_t k = from;
    int depth = 0;
    while (k < code.size()) {
        const char ch = code[k];
        if (ch == '(' || ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == ')' || ch == '}' || ch == ']') {
            if (depth > 0) --depth;
        } else if (depth == 0 && (ch == '=' || ch == '\n' || ch == ';')) {
            break;
        }
        ++k;
    }
    const std::string segment = code.substr(from, k - from);
    size_t piece_start = 0;
    int piece_depth = 0;
    auto take_piece = [&](size_t begin, size_t end) {
        const std::string piece = segment.substr(begin, end - begin);
        size_t rel = 0;
        const std::string name = first_ident(piece, &rel);
        if (!name.empty()) names.push_back({name, from + begin + rel});
    };
    for (size_t i = 0; i <= segment.size(); ++i) {
        const char ch = i < segment.size() ? segment[i] : ',';
        if (ch == '(' || ch == '{' || ch == '[' || ch == '<') ++piece_depth;
        else if (ch == ')' || ch == '}' || ch == ']' || ch == '>') { if (piece_depth > 0) --piece_depth; }
        else if (ch == ',' && piece_depth == 0) {
            take_piece(piece_start, i);
            piece_start = i + 1;
        }
    }
    return names;
}

// True when the local declared at `name_offset` is initialized with a
// `require(...)` call, so an unused one is an unused import.
bool require_initializer(const std::string& code, size_t name_offset) {
    size_t i = name_offset;
    while (i < code.size() && (std::isalnum(static_cast<unsigned char>(code[i])) || code[i] == '_')) ++i;
    int depth = 0;
    bool found = false;
    for (; i < code.size(); ++i) {
        const char ch = code[i];
        if (ch == '(' || ch == '{' || ch == '[') {
            ++depth;
        } else if (ch == ')' || ch == '}' || ch == ']') {
            if (depth > 0) --depth;
        } else if (depth == 0 && ch == '=') {
            if (i + 1 < code.size() && code[i + 1] == '=') return false;
            ++i;
            found = true;
            break;
        } else if (depth == 0 && (ch == '\n' || ch == ';')) {
            return false;
        }
    }
    if (!found) return false;
    while (i < code.size() && (code[i] == ' ' || code[i] == '\t')) ++i;
    if (code.compare(i, 7, "require") != 0) return false;
    if (i + 7 < code.size()) {
        const unsigned char after = static_cast<unsigned char>(code[i + 7]);
        if (std::isalnum(after) || after == '_') return false;
    }
    return true;
}

void add_unused_locals(const std::string& code, const std::vector<Token>& tokens, LintResult& result) {
    std::unordered_map<std::string, int> uses;
    for (const Token& token : tokens) {
        if (!token.member) uses[token.text] += 1;
    }
    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        const Token& keyword = tokens[i];
        if (keyword.member || keyword.text != "local") continue;
        const Token& next = tokens[i + 1];
        if (next.text == "function") {
            if (i + 2 >= tokens.size()) continue;
            const Token& name = tokens[i + 2];
            if (name.member || name.text.empty() || name.text[0] == '_') continue;
            if (uses[name.text] > 1) continue;
            result.unused += 1;
            if (result.findings.size() < kLintMaxFindings) {
                result.findings.push_back({line_of(code, name.start),
                    "function '" + name.text + "' is never used; prefix with '_' to silence",
                    LintKind::UnusedLocal, column_of(code, name.start),
                    static_cast<int>(name.text.size()), name.text});
            }
            continue;
        }
        for (const Declared& decl : local_decl_names(code, next.start)) {
            if (decl.name.empty() || decl.name[0] == '_') continue;
            if (uses[decl.name] > 1) continue;
            const bool is_import = require_initializer(code, decl.offset);
            result.unused += 1;
            if (is_import) result.import_unused += 1;
            if (result.findings.size() < kLintMaxFindings) {
                const std::string message =
                    is_import ? "import '" + decl.name + "' is never used; remove it or prefix with '_'"
                              : "variable '" + decl.name + "' is never used; prefix with '_' to silence";
                result.findings.push_back({line_of(code, decl.offset), message,
                    is_import ? LintKind::ImportUnused : LintKind::UnusedLocal,
                    column_of(code, decl.offset), static_cast<int>(decl.name.size()), decl.name});
            }
        }
    }
}

std::string trimmed_line(const std::string& code, size_t begin, size_t end) {
    while (begin < end && (code[begin] == ' ' || code[begin] == '\t' || code[begin] == '\r')) ++begin;
    while (end > begin && (code[end - 1] == ' ' || code[end - 1] == '\t' || code[end - 1] == '\r')) --end;
    return code.substr(begin, end - begin);
}

bool starts_keyword(const std::string& text, const char* keyword) {
    const size_t n = std::strlen(keyword);
    if (text.size() < n || text.compare(0, n, keyword) != 0) return false;
    if (text.size() == n) return true;
    const unsigned char c = static_cast<unsigned char>(text[n]);
    return !(std::isalnum(c) || c == '_');
}

bool ends_with_word(const std::string& text, const char* word) {
    const size_t n = std::strlen(word);
    if (text.size() < n || text.compare(text.size() - n, n, word) != 0) return false;
    if (text.size() == n) return true;
    return text[text.size() - n - 1] == ' ';
}

// A `return` line that clearly continues on the next line: an empty return,
// an operator or comma at the end, or a function body that starts here. The
// check skips those so a wrapped expression is never marked unreachable.
bool continues_next_line(const std::string& rest) {
    if (rest.empty()) return true;
    if (rest.find("function") != std::string::npos) return true;
    const char last = rest.back();
    if (std::strchr(",+-*/=.[{(<>:", last) != nullptr) return true;
    if (rest.size() >= 2 && rest[rest.size() - 2] == '.' && last == '.') return true;
    if (ends_with_word(rest, "and") || ends_with_word(rest, "or") || ends_with_word(rest, "not")) return true;
    return false;
}

void add_unreachable(const std::string& code, LintResult& result) {
    std::vector<std::string> lines;
    std::vector<size_t> starts;
    size_t start = 0;
    while (start <= code.size()) {
        const size_t newline = code.find('\n', start);
        const size_t end = newline == std::string::npos ? code.size() : newline;
        lines.push_back(trimmed_line(code, start, end));
        starts.push_back(start);
        if (newline == std::string::npos) break;
        start = newline + 1;
    }
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& line = lines[i];
        bool is_return = false;
        bool is_break = false;
        std::string rest;
        if (starts_keyword(line, "return")) {
            rest = line.substr(6);
            while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) rest.erase(rest.begin());
            if (!continues_next_line(rest)) is_return = true;
        } else if (starts_keyword(line, "break")) {
            is_break = true;
        }
        if (!is_return && !is_break) continue;
        size_t j = i + 1;
        while (j < lines.size() && lines[j].empty()) ++j;
        if (j >= lines.size()) break;
        const std::string& next = lines[j];
        if (starts_keyword(next, "end") || starts_keyword(next, "else") ||
            starts_keyword(next, "elseif") || starts_keyword(next, "until")) {
            continue;
        }
        if (next[0] == ')' || next[0] == '}' || next[0] == ']') continue;
        result.unreachable += 1;
        if (result.findings.size() < kLintMaxFindings) {
            int col = 0;
            size_t p = starts[j];
            while (p < code.size() && (code[p] == ' ' || code[p] == '\t' || code[p] == '\r')) {
                ++p;
                ++col;
            }
            result.findings.push_back({static_cast<int>(j) + 1,
                std::string("code after ") + (is_return ? "return" : "break") + " never runs",
                LintKind::Unreachable, col, static_cast<int>(next.size()), std::string()});
        }
    }
}

// A plain assignment to a built-in global (`math = {}`) overwrites the library
// for the rest of the script. Members (`t.math = 1`), locals and function
// definitions stay quiet.
void add_builtin_writes(const std::string& code, const std::vector<Token>& tokens, LintResult& result) {
    static const char* const kBuiltins[] = {"math", "string", "table", "task", "os",
                                            "debug", "utf8", "coroutine", "bit32", "buffer"};
    for (size_t i = 0; i < tokens.size(); ++i) {
        const Token& token = tokens[i];
        if (token.member) continue;
        bool builtin = false;
        for (const char* name : kBuiltins) {
            if (token.text == name) {
                builtin = true;
                break;
            }
        }
        if (!builtin) continue;
        if (i > 0) {
            const std::string& prev = tokens[i - 1].text;
            if (prev == "local" || prev == "function") continue;
        }
        size_t p = token.start + token.text.size();
        while (p < code.size() && (code[p] == ' ' || code[p] == '\t')) ++p;
        if (p >= code.size() || code[p] != '=') continue;
        if (p + 1 < code.size() && code[p + 1] == '=') continue;
        result.builtin_write += 1;
        if (result.findings.size() < kLintMaxFindings) {
            result.findings.push_back({line_of(code, token.start),
                "built-in global '" + token.text + "' is overwritten here; consider using a local or changing the name",
                LintKind::BuiltinWrite, column_of(code, token.start),
                static_cast<int>(token.text.size()), token.text});
        }
    }
}


bool is_string_token(const symbols::Token& token) {
    return token.text.size() == 1 && token.text[0] == '\x01';
}

void add_finding(LintResult& result, int line, std::string text, LintKind kind, int column, int length,
                 std::string token, std::string suggestion = {}) {
    if (result.findings.size() >= kLintMaxFindings) return;
    result.findings.push_back(
        {line, std::move(text), kind, column, length, std::move(token), std::move(suggestion)});
}

std::string lower_text(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string upper_first(std::string s) {
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

// Edit distance with adjacent swaps, so `Playres` is one step from `Players`.
int typo_distance(const std::string& a, const std::string& b) {
    const int na = static_cast<int>(a.size());
    const int nb = static_cast<int>(b.size());
    std::vector<int> prev2(static_cast<size_t>(nb + 1), 0);
    std::vector<int> prev(static_cast<size_t>(nb + 1), 0);
    std::vector<int> cur(static_cast<size_t>(nb + 1), 0);
    for (int j = 0; j <= nb; ++j) prev[static_cast<size_t>(j)] = j;
    for (int i = 1; i <= na; ++i) {
        cur[0] = i;
        for (int j = 1; j <= nb; ++j) {
            const int cost = a[static_cast<size_t>(i - 1)] == b[static_cast<size_t>(j - 1)] ? 0 : 1;
            int best = prev[static_cast<size_t>(j)] + 1;
            if (cur[static_cast<size_t>(j - 1)] + 1 < best) best = cur[static_cast<size_t>(j - 1)] + 1;
            if (prev[static_cast<size_t>(j - 1)] + cost < best) best = prev[static_cast<size_t>(j - 1)] + cost;
            if (i > 1 && j > 1 &&
                a[static_cast<size_t>(i - 1)] == b[static_cast<size_t>(j - 2)] &&
                a[static_cast<size_t>(i - 2)] == b[static_cast<size_t>(j - 1)] &&
                prev2[static_cast<size_t>(j - 2)] + 1 < best) {
                best = prev2[static_cast<size_t>(j - 2)] + 1;
            }
            cur[static_cast<size_t>(j)] = best;
        }
        prev2.swap(prev);
        prev.swap(cur);
    }
    return prev[static_cast<size_t>(nb)];
}

// Closest name from a list: a case-insensitive exact match first, then a
// small typo distance. Empty when nothing is close.
std::string suggest_from(const std::string& name, const std::vector<std::string>& candidates) {
    if (name.empty() || candidates.empty()) return {};
    const std::string lower = lower_text(name);
    for (const std::string& candidate : candidates) {
        if (lower_text(candidate) == lower) return candidate;
    }
    const int limit = name.size() >= 5 ? 2 : 1;
    int best = limit + 1;
    bool best_same_first = false;
    std::string match;
    for (const std::string& candidate : candidates) {
        const int d = typo_distance(name, candidate);
        if (d > limit) continue;
        const bool same_first = !name.empty() && !candidate.empty() &&
                                std::tolower(static_cast<unsigned char>(name[0])) ==
                                    std::tolower(static_cast<unsigned char>(candidate[0]));
        if (d < best || (d == best && same_first && !best_same_first)) {
            best = d;
            best_same_first = same_first;
            match = candidate;
        }
    }
    return match;
}

std::string suggest_member(const std::vector<roblox_api::Member>& members, const std::string& name,
                           char kind = 0) {
    if (name.empty() || members.empty()) return {};
    const std::string lower = lower_text(name);
    for (const roblox_api::Member& member : members) {
        if (member.deprecated || (kind != 0 && member.kind != kind)) continue;
        if (lower_text(member.name) == lower) return member.name;
    }
    const int limit = name.size() >= 5 ? 2 : 1;
    int best = limit + 1;
    bool best_same_first = false;
    std::string match;
    for (const roblox_api::Member& member : members) {
        if (member.deprecated || (kind != 0 && member.kind != kind)) continue;
        const int d = typo_distance(name, member.name);
        if (d > limit) continue;
        const bool same_first = !name.empty() && !member.name.empty() &&
                                std::tolower(static_cast<unsigned char>(name[0])) ==
                                    std::tolower(static_cast<unsigned char>(member.name[0]));
        if (d < best || (d == best && same_first && !best_same_first)) {
            best = d;
            best_same_first = same_first;
            match = member.name;
        }
    }
    return match;
}

std::string count_label(int count, const char* one, const char* many) {
    return std::to_string(count) + " " + (count == 1 ? one : many);
}

struct FnScope {
    int id = 0;
    std::string name;
    int line = 0;
    int parent = -1;
};

struct TokenInfo {
    std::vector<int> fn_level;
    std::vector<int> fn_id;
    std::vector<bool> expr_else;
    std::vector<FnScope> fns;
};

// Function nesting level per token, which function owns each token and which
// `else` tokens close an if expression instead of an if statement. The block
// stack follows the same depth rules as symbols::tokenize.
TokenInfo analyze_tokens(const std::vector<symbols::Token>& tokens) {
    TokenInfo info;
    info.fn_level.assign(tokens.size(), 0);
    info.fn_id.assign(tokens.size(), -1);
    info.expr_else.assign(tokens.size(), false);
    std::vector<char> blocks;
    std::vector<int> fn_stack;
    int fn = 0;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const symbols::Token& t = tokens[i];
        info.fn_level[i] = fn;
        info.fn_id[i] = fn_stack.empty() ? -1 : fn_stack.back();
        const int next_depth = i + 1 < tokens.size() ? tokens[i + 1].depth : t.depth;
        if (t.text == "function") {
            FnScope scope;
            scope.id = static_cast<int>(info.fns.size());
            scope.line = t.line;
            scope.parent = fn_stack.empty() ? -1 : fn_stack.back();
            size_t k = i + 1;
            if (i > 0 && tokens[i - 1].text == "local") {
                if (k < tokens.size() && tokens[k].ident) scope.name = tokens[k].text;
            } else if (k < tokens.size() && tokens[k].ident) {
                scope.name = tokens[k].text;
                while (k + 2 < tokens.size() &&
                       (tokens[k + 1].text == "." || tokens[k + 1].text == ":") &&
                       tokens[k + 2].ident) {
                    scope.name = tokens[k + 2].text;
                    k += 2;
                }
            }
            info.fns.push_back(scope);
            fn_stack.push_back(scope.id);
            blocks.push_back('f');
            ++fn;
        } else if (t.text == "if") {
            blocks.push_back(next_depth > t.depth ? 'i' : 'e');
        } else if (t.text == "for" || t.text == "while") {
            blocks.push_back('l');
        } else if (t.text == "do") {
            if (next_depth > t.depth) blocks.push_back('d');
        } else if (t.text == "repeat") {
            blocks.push_back('r');
        } else if (t.text == "else") {
            if (!blocks.empty() && blocks.back() == 'e') {
                blocks.pop_back();
                info.expr_else[i] = true;
            }
        } else if (t.text == "end") {
            if (!blocks.empty()) {
                if (blocks.back() == 'f') {
                    --fn;
                    if (!fn_stack.empty()) fn_stack.pop_back();
                }
                blocks.pop_back();
            }
        } else if (t.text == "until") {
            if (!blocks.empty()) blocks.pop_back();
        }
    }
    return info;
}

struct Decl {
    std::string name;
    int token = -1;
    int depth = 0;
    int fn = 0;
    int group = 0;
    int line = 0;
};

void skip_type_annotation(const std::vector<symbols::Token>& tokens, int& i) {
    const int n = static_cast<int>(tokens.size());
    int nest = 0;
    while (i < n) {
        const std::string& s = tokens[i].text;
        if (s == "(" || s == "{" || s == "[" || s == "<") {
            ++nest;
        } else if (s == ")" || s == "}" || s == "]" || s == ">") {
            if (nest == 0) break;
            --nest;
        } else if (nest == 0 && (s == "," || s == "=" || s == "in")) {
            break;
        } else if (nest == 0 && i > 0 && tokens[i].line > tokens[i - 1].line) {
            break;
        }
        ++i;
    }
}

void parse_params(const std::vector<symbols::Token>& tokens, int open, int group,
                  const std::vector<int>& fn_levels, std::vector<Decl>& decls) {
    const int n = static_cast<int>(tokens.size());
    if (open < 0 || open >= n || tokens[open].text != "(") return;
    int i = open + 1;
    while (i < n) {
        const symbols::Token& t = tokens[i];
        if (t.text == ")") break;
        if (t.text == ",") { ++i; continue; }
        if (t.text == "...") {
            ++i;
            if (i < n && tokens[i].text == ":") { ++i; skip_type_annotation(tokens, i); }
            continue;
        }
        if (t.ident) {
            decls.push_back({t.text, i, t.depth, fn_levels[i], group, t.line});
            ++i;
            if (i < n && tokens[i].text == ":") { ++i; skip_type_annotation(tokens, i); }
            continue;
        }
        ++i;
    }
}

void parse_local_decl(const std::vector<symbols::Token>& tokens, int local_idx, int& next_group,
                      const std::vector<int>& fn_levels, std::vector<Decl>& decls) {
    const int n = static_cast<int>(tokens.size());
    int i = local_idx + 1;
    if (i >= n) return;
    const int group = next_group++;
    if (tokens[i].text == "function") {
        if (i + 1 < n && tokens[i + 1].ident) {
            const symbols::Token& name = tokens[i + 1];
            decls.push_back({name.text, i + 1, tokens[local_idx].depth, fn_levels[local_idx], group, name.line});
        }
        if (i + 2 < n && tokens[i + 2].text == "(") parse_params(tokens, i + 2, next_group++, fn_levels, decls);
        return;
    }
    while (i < n) {
        if (!tokens[i].ident) break;
        const symbols::Token& name = tokens[i];
        decls.push_back({name.text, i, tokens[local_idx].depth, fn_levels[local_idx], group, name.line});
        ++i;
        if (i < n && tokens[i].text == "<") {
            while (i < n && tokens[i].text != ">") ++i;
            if (i < n) ++i;
        }
        if (i < n && tokens[i].text == ":") { ++i; skip_type_annotation(tokens, i); }
        if (i < n && tokens[i].text == ",") { ++i; continue; }
        break;
    }
}

void parse_function_decl(const std::vector<symbols::Token>& tokens, int fn_idx, int& next_group,
                         const std::vector<int>& fn_levels, std::vector<Decl>& decls) {
    const int n = static_cast<int>(tokens.size());
    int i = fn_idx + 1;
    if (i >= n) return;
    if (tokens[i].ident) {
        ++i;
        while (i + 1 < n && (tokens[i].text == "." || tokens[i].text == ":") && tokens[i + 1].ident) i += 2;
        if (i < n && tokens[i].text == "(") parse_params(tokens, i, next_group++, fn_levels, decls);
        return;
    }
    if (tokens[i].text == "(") parse_params(tokens, i, next_group++, fn_levels, decls);
}

void parse_for_decl(const std::vector<symbols::Token>& tokens, int for_idx, int group,
                    const std::vector<int>& fn_levels, std::vector<Decl>& decls) {
    const int n = static_cast<int>(tokens.size());
    int i = for_idx + 1;
    while (i < n) {
        if (!tokens[i].ident) break;
        const symbols::Token& name = tokens[i];
        decls.push_back({name.text, i, name.depth, fn_levels[i], group, name.line});
        ++i;
        if (i < n && tokens[i].text == ":") { ++i; skip_type_annotation(tokens, i); }
        if (i < n && tokens[i].text == ",") { ++i; continue; }
        break;
    }
}

std::vector<Decl> collect_declarations(const std::vector<symbols::Token>& tokens,
                                       const std::vector<int>& fn_levels) {
    std::vector<Decl> decls;
    int next_group = 0;
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.member) continue;
        if (t.text == "local") {
            parse_local_decl(tokens, i, next_group, fn_levels, decls);
        } else if (t.text == "function") {
            if (i > 0 && tokens[i - 1].text == "local") continue;
            parse_function_decl(tokens, i, next_group, fn_levels, decls);
        } else if (t.text == "for") {
            parse_for_decl(tokens, i, next_group++, fn_levels, decls);
        }
    }
    return decls;
}

void add_shadow_and_duplicates(const std::vector<symbols::Token>& tokens, const TokenInfo& info,
                               LintResult& result) {
    const std::vector<Decl> decls = collect_declarations(tokens, info.fn_level);
    std::vector<int> active;
    size_t next_decl = 0;
    for (size_t ti = 0; ti < tokens.size(); ++ti) {
        const symbols::Token& t = tokens[ti];
        if (t.text == "end" || t.text == "until" || t.text == "elseif" ||
            (t.text == "else" && !info.expr_else[ti])) {
            active.erase(std::remove_if(active.begin(), active.end(),
                                        [&](int d) { return decls[static_cast<size_t>(d)].depth >= t.depth; }),
                         active.end());
        }
        while (next_decl < decls.size() && decls[next_decl].token == static_cast<int>(ti)) {
            const Decl& d = decls[next_decl];
            if (!d.name.empty() && d.name[0] != '_') {
                bool duplicate = false;
                int shadow_line = 0;
                for (int a : active) {
                    const Decl& prev = decls[static_cast<size_t>(a)];
                    if (prev.name != d.name) continue;
                    if (prev.group == d.group) {
                        duplicate = true;
                        break;
                    }
                    if (prev.fn == d.fn && shadow_line == 0) shadow_line = prev.line;
                }
                const symbols::Token& name = tokens[ti];
                if (duplicate) {
                    result.duplicate_local += 1;
                    add_finding(result, name.line,
                                "duplicate name '" + d.name + "' in the same declaration",
                                LintKind::DuplicateLocal, name.column,
                                static_cast<int>(name.text.size()), d.name);
                } else if (shadow_line > 0) {
                    result.shadow += 1;
                    add_finding(result, name.line,
                                "variable '" + d.name + "' shadows a previous declaration at line " +
                                    std::to_string(shadow_line),
                                LintKind::LocalShadow, name.column,
                                static_cast<int>(name.text.size()), d.name);
                }
            }
            active.push_back(static_cast<int>(next_decl));
            ++next_decl;
        }
    }
}

std::string shorten_condition(const std::string& text) {
    if (text.size() <= 40) return text;
    return text.substr(0, 37) + "...";
}

void add_duplicate_conditions(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "if" || t.member) continue;
        if (i + 1 >= n || tokens[i + 1].depth <= t.depth) continue;
        const int body_depth = t.depth + 1;
        auto collect = [&](int from, int& end_idx) {
            std::string out;
            int nested_if = 0;
            int j = from;
            for (; j < n; ++j) {
                const symbols::Token& c = tokens[j];
                if (c.depth < body_depth) break;
                if (c.depth == body_depth) {
                    if (c.text == "if") ++nested_if;
                    if (c.text == "then") {
                        if (nested_if > 0) {
                            --nested_if;
                        } else {
                            break;
                        }
                    }
                }
                if (!out.empty()) out += ' ';
                out += c.text;
            }
            end_idx = j;
            return out;
        };
        int then_idx = i;
        const std::string first_cond = collect(i + 1, then_idx);
        if (first_cond.empty() || then_idx >= n || tokens[then_idx].text != "then") continue;
        std::vector<std::pair<std::string, int>> seen;
        seen.push_back({first_cond, t.line});
        int j = then_idx + 1;
        while (j < n) {
            const symbols::Token& c = tokens[j];
            if (c.depth < body_depth) break;
            if (c.depth == body_depth && (c.text == "end" || c.text == "else")) break;
            if (c.depth == body_depth && c.text == "elseif") {
                int next_then = j;
                const std::string cond = collect(j + 1, next_then);
                if (next_then < n && tokens[next_then].text == "then" && !cond.empty()) {
                    int first_line = 0;
                    for (const auto& item : seen) {
                        if (item.first == cond) {
                            first_line = item.second;
                            break;
                        }
                    }
                    if (first_line > 0) {
                        const symbols::Token& first = tokens[j + 1];
                        const symbols::Token& last = tokens[next_then - 1];
                        int column = first.column;
                        int length = static_cast<int>(first.text.size());
                        if (first.line == last.line) length = static_cast<int>(last.end - first.start);
                        result.duplicate_condition += 1;
                        add_finding(result, first.line,
                                    "condition '" + shorten_condition(cond) + "' was already checked at line " +
                                        std::to_string(first_line),
                                    LintKind::DuplicateCondition, column, length, std::string());
                    }
                    seen.push_back({cond, tokens[j].line});
                }
                j = next_then + 1;
                continue;
            }
            ++j;
        }
    }
}

void add_misleading_and_or(const std::vector<symbols::Token>& tokens, LintResult& result) {
    for (size_t i = 0; i + 2 < tokens.size(); ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "and" || t.member) continue;
        const symbols::Token& mid = tokens[i + 1];
        if (mid.text != "false" && mid.text != "nil") continue;
        if (tokens[i + 2].text != "or") continue;
        result.misleading_and_or += 1;
        add_finding(result, mid.line,
                    "'and' followed by false or nil always picks the value after 'or'; use an if expression",
                    LintKind::MisleadingAndOr, mid.column, static_cast<int>(mid.text.size()), mid.text);
    }
}

bool parse_int_literal(const std::vector<symbols::Token>& tokens, size_t& i, long long& value) {
    bool negative = false;
    size_t j = i;
    if (j < tokens.size() && tokens[j].text == "-") {
        negative = true;
        ++j;
    }
    if (j >= tokens.size()) return false;
    const std::string& text = tokens[j].text;
    if (text.empty()) return false;
    long long v = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        if (v > 100000000000000000LL) return false;
        v = v * 10 + (c - '0');
    }
    value = negative ? -v : v;
    i = j + 1;
    return true;
}

void add_for_ranges(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const size_t n = tokens.size();
    for (size_t i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "for" || t.member) continue;
        size_t j = i + 1;
        if (j >= n || !tokens[j].ident) continue;
        ++j;
        if (j < n && tokens[j].text == ":") {
            ++j;
            int nest = 0;
            while (j < n) {
                const std::string& s = tokens[j].text;
                if (s == "(" || s == "{" || s == "[" || s == "<") ++nest;
                else if (s == ")" || s == "}" || s == "]" || s == ">") { if (nest == 0) break; --nest; }
                else if (nest == 0 && (s == "=" || s == "," || s == "in")) break;
                ++j;
            }
        }
        if (j >= n || tokens[j].text != "=") continue;
        ++j;
        long long start = 0, stop = 0, step = 1;
        if (!parse_int_literal(tokens, j, start)) continue;
        if (j >= n || tokens[j].text != ",") continue;
        ++j;
        if (!parse_int_literal(tokens, j, stop)) continue;
        bool has_step = false;
        if (j < n && tokens[j].text == ",") {
            ++j;
            if (!parse_int_literal(tokens, j, step)) continue;
            has_step = true;
        }
        if (j >= n || tokens[j].text != "do") continue;
        std::string message;
        if (has_step && step == 0) {
            message = "for loop step is 0; the loop never advances";
        } else if (start == stop) {
            message = "this for loop runs only once: start equals stop";
        } else if (step > 0 && start > stop) {
            message = "this for loop never runs: start is greater than stop with step " + std::to_string(step);
        } else if (step < 0 && start < stop) {
            message = "this for loop never runs: start is less than stop with step " + std::to_string(step);
        }
        if (message.empty()) continue;
        result.for_range += 1;
        add_finding(result, t.line, message, LintKind::ForRange, t.column, 3, "for");
    }
}

bool continues_after(const std::string& s) {
    static const char* const kList[] = {",", "=", "+", "-", "*", "/", "%", "^", "..", "and", "or", "not",
                                        "(", "{", "[", "<", ">", "==", "~=", "<=", ">=", "::", ":", "#", "?",
                                        "|", "&", "//", "<<", ">>", "->", "+=", "-=", "*=", "/=", "%=", "^=",
                                        "..=", "//="};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

bool continues_before(const std::string& s) {
    static const char* const kList[] = {",", "and", "or", "+", "-", "*", "/", "%", "^", "..", "==", "~=",
                                        "<=", ">=", "<", ">", "|", "&", "//", "<<", ">>", "?", "::"};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

bool is_value_stop_keyword(const std::string& s) {
    static const char* const kList[] = {"local", "return", "break", "goto", "for", "while", "repeat",
                                        "end", "else", "elseif", "until", "then", "do", "if", "function"};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

struct NameList {
    int count = 0;
    int first = -1;
    int last = -1;
    int eq = -1;
};

NameList parse_local_names(const std::vector<symbols::Token>& tokens, int local_idx) {
    NameList out;
    const int n = static_cast<int>(tokens.size());
    int i = local_idx + 1;
    while (i < n) {
        if (!tokens[i].ident) break;
        if (out.first < 0) out.first = i;
        out.last = i;
        ++out.count;
        ++i;
        if (i < n && tokens[i].text == "<") {
            while (i < n && tokens[i].text != ">") ++i;
            if (i < n) ++i;
        }
        if (i < n && tokens[i].text == ":") {
            ++i;
            skip_type_annotation(tokens, i);
        }
        if (i < n && tokens[i].text == ",") { ++i; continue; }
        break;
    }
    if (i < n && tokens[i].text == "=") out.eq = i;
    return out;
}

NameList parse_assign_names(const std::vector<symbols::Token>& tokens, int start) {
    NameList out;
    const int n = static_cast<int>(tokens.size());
    int i = start;
    while (i < n) {
        if (!tokens[i].ident) return {};
        if (out.first < 0) out.first = i;
        out.last = i;
        ++out.count;
        ++i;
        if (i < n && tokens[i].text == ",") { ++i; continue; }
        break;
    }
    if (i < n && tokens[i].text == "=") out.eq = i;
    else return {};
    return out;
}

struct ValueList {
    int count = 0;
    int first = -1;
    int last = -1;
};

ValueList parse_values(const std::vector<symbols::Token>& tokens, int eq_idx, int base_depth) {
    ValueList out;
    const int n = static_cast<int>(tokens.size());
    int nest = 0;
    int prev = eq_idx;
    bool value_start = true;
    for (int i = eq_idx + 1; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.depth < base_depth) break;
        if (t.depth == base_depth && nest == 0) {
            if (t.text == ";") break;
            if (value_start) {
                if (is_value_stop_keyword(t.text) && t.text != "if" && t.text != "function") break;
            } else {
                if (is_value_stop_keyword(t.text)) break;
                if (t.line > tokens[prev].line && !continues_after(tokens[prev].text) &&
                    !continues_before(t.text)) {
                    break;
                }
            }
        }
        if (out.first < 0) out.first = i;
        out.last = i;
        if (value_start) {
            ++out.count;
            value_start = false;
        }
        if (t.depth == base_depth && nest == 0 && t.text == ",") value_start = true;
        if (t.text == "(" || t.text == "[" || t.text == "{") ++nest;
        else if (t.text == ")" || t.text == "]" || t.text == "}") { if (nest > 0) --nest; }
        prev = i;
    }
    return out;
}

bool last_value_is_call(const std::vector<symbols::Token>& tokens, const ValueList& values) {
    if (values.last < 0) return false;
    const int last = values.last;
    const std::string& text = tokens[last].text;
    if (text == ")" || text == "...") return true;
    if (text == "}") {
        int depth = 0;
        for (int j = last; j >= values.first; --j) {
            if (tokens[j].text == "}") {
                ++depth;
            } else if (tokens[j].text == "{") {
                --depth;
                if (depth == 0) {
                    if (j > values.first) {
                        const symbols::Token& before = tokens[j - 1];
                        if (before.ident || before.text == ")" || before.text == "]" || before.text == "}") return true;
                    }
                    return false;
                }
            }
        }
        return false;
    }
    if (is_string_token(tokens[last])) {
        if (last > values.first) {
            const symbols::Token& before = tokens[last - 1];
            if (before.ident || before.text == ")" || before.text == "]" || before.text == "}") return true;
        }
        return false;
    }
    return false;
}

bool at_statement_start(const std::vector<symbols::Token>& tokens, int i) {
    if (i <= 0) return true;
    const symbols::Token& prev = tokens[i - 1];
    if (prev.text == ";" || prev.text == "then" || prev.text == "do" || prev.text == "else" || prev.text == "repeat") {
        return true;
    }
    if (tokens[i].line > prev.line && !continues_after(prev.text) && !continues_before(tokens[i].text)) return true;
    return false;
}

void add_unbalanced_assignments(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    std::vector<int> nesting(tokens.size(), 0);
    int nest = 0;
    for (int i = 0; i < n; ++i) {
        nesting[i] = nest;
        const std::string& s = tokens[i].text;
        if (s == "(" || s == "[" || s == "{") ++nest;
        else if (s == ")" || s == "]" || s == "}") { if (nest > 0) --nest; }
    }
    auto check = [&](const NameList& names, int base_depth) {
        if (names.eq < 0 || names.count <= 0 || names.first < 0) return;
        const ValueList values = parse_values(tokens, names.eq, base_depth);
        if (values.count <= 0 || values.last < 0 || values.count == names.count) return;
        if (last_value_is_call(tokens, values)) return;
        const int first = names.first;
        const int last = values.last;
        int column = tokens[first].column;
        int length = static_cast<int>(tokens[first].text.size());
        if (tokens[first].line == tokens[last].line) {
            length = static_cast<int>(tokens[last].end - tokens[first].start);
        }
        std::string message = count_label(names.count, "name", "names") + " but " +
                              count_label(values.count, "value", "values");
        message += names.count > values.count ? "; extra names get nil" : "; extra values are dropped";
        result.unbalanced += 1;
        add_finding(result, tokens[first].line, message, LintKind::Unbalanced, column, length, std::string());
    };
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.member) continue;
        if (t.text == "local") {
            if (i + 1 < n && tokens[i + 1].text == "function") continue;
            check(parse_local_names(tokens, i), t.depth);
        } else if (t.ident && nesting[i] == 0 && at_statement_start(tokens, i)) {
            const NameList names = parse_assign_names(tokens, i);
            if (names.eq >= 0) check(names, t.depth);
        }
    }
}

bool is_comparison_op(const std::string& s) {
    return s == "==" || s == "~=" || s == "<" || s == ">" || s == "<=" || s == ">=";
}

bool is_comparison_stop(const std::string& s) {
    static const char* const kList[] = {"and", "or", "then", "do", ",", ";", "=", "end", "else", "elseif",
                                        "until", "local", "return", "if", "for", "while", "function",
                                        "repeat", "break", "goto", "in"};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

void add_comparison_precedence(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "not" || t.member) continue;
        if (i + 1 >= n || tokens[i + 1].text == "(") continue;
        if (i > 0 && tokens[i - 1].text == "not") continue;
        int nest = 0;
        std::string op;
        for (int j = i + 1; j < n; ++j) {
            const symbols::Token& c = tokens[j];
            if (c.text == "(" || c.text == "[" || c.text == "{") { ++nest; continue; }
            if (c.text == ")" || c.text == "]" || c.text == "}") { if (nest == 0) break; --nest; continue; }
            if (nest > 0) continue;
            if (is_comparison_op(c.text)) { op = c.text; break; }
            if (is_comparison_stop(c.text)) break;
        }
        if (op.empty()) continue;
        result.comparison_precedence += 1;
        add_finding(result, t.line,
                    "not X " + op + " Y parses as (not X) " + op + " Y; wrap the comparison in parentheses",
                    LintKind::ComparisonPrecedence, t.column, 3, "not");
    }
    std::vector<bool> chained(tokens.size(), false);
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if ((t.text != "==" && t.text != "~=") || t.member) continue;
        if (chained[static_cast<size_t>(i)]) continue;
        int nest = 0;
        bool saw_operand = false;
        int second = -1;
        for (int j = i + 1; j < n; ++j) {
            const symbols::Token& c = tokens[j];
            if (c.text == "(" || c.text == "[" || c.text == "{") { ++nest; saw_operand = true; continue; }
            if (c.text == ")" || c.text == "]" || c.text == "}") { if (nest == 0) break; --nest; saw_operand = true; continue; }
            if (nest > 0) { saw_operand = true; continue; }
            if ((c.text == "==" || c.text == "~=") && saw_operand) { second = j; break; }
            if (is_comparison_stop(c.text) || is_comparison_op(c.text)) break;
            saw_operand = true;
        }
        if (second < 0) continue;
        chained[static_cast<size_t>(second)] = true;
        const symbols::Token& op = tokens[second];
        result.comparison_precedence += 1;
        add_finding(result, op.line, "comparison chained without parentheses; add parentheses to say what you mean",
                    LintKind::ComparisonPrecedence, op.column, static_cast<int>(op.text.size()), op.text);
    }
}

// True when the `_` token at `idx` is a declaration name, a parameter, a for
// loop name or an assignment target, so it writes a value instead of reading
// the placeholder.
bool underscore_is_write(const std::vector<symbols::Token>& tokens, int idx) {
    const int n = static_cast<int>(tokens.size());
    const symbols::Token& t = tokens[static_cast<size_t>(idx)];
    if (t.member) return true;
    if (idx + 1 < n) {
        const std::string& next = tokens[static_cast<size_t>(idx + 1)].text;
        if (next == "=" || next == "+=" || next == "-=" || next == "*=" || next == "/=" ||
            next == "%=" || next == "^=" || next == "..=" || next == "//=") {
            return true;
        }
    }
    int nest = 0;
    for (int j = idx - 1; j >= 0; --j) {
        const symbols::Token& p = tokens[static_cast<size_t>(j)];
        if (p.text == ")" || p.text == "]" || p.text == "}") {
            ++nest;
            continue;
        }
        if (p.text == "(" || p.text == "[" || p.text == "{") {
            if (nest > 0) {
                --nest;
                continue;
            }
            if (p.text == "(") {
                int k = j - 1;
                if (k >= 0 && (tokens[static_cast<size_t>(k)].text == "function" ||
                               tokens[static_cast<size_t>(k)].ident)) {
                    while (k >= 0 && (tokens[static_cast<size_t>(k)].ident ||
                                      tokens[static_cast<size_t>(k)].text == "." ||
                                      tokens[static_cast<size_t>(k)].text == ":")) {
                        --k;
                    }
                    if (k >= 0 && tokens[static_cast<size_t>(k)].text == "function") return true;
                }
            }
            return false;
        }
        if (nest > 0) continue;
        if (p.text == ",") continue;
        if (p.text == "local" || p.text == "for" || p.text == "function") return true;
        if (p.text == "=" || p.text == "in" || p.text == "do" || p.text == "then" ||
            p.text == "return" || p.text == ";" || p.text == "and" || p.text == "or" ||
            p.text == "not" || p.text == ".." || p.text == "+" || p.text == "-" ||
            p.text == "*" || p.text == "/" || p.text == "%" || p.text == "^" ||
            p.text == "#" || p.text == "if" || p.text == "elseif" || p.text == "while" ||
            p.text == "until" || p.text == "repeat" || p.text == "else" || p.text == "end" ||
            p.text == "break" || p.text == "goto" || is_comparison_op(p.text)) {
            return false;
        }
        if (p.line < t.line && !continues_after(p.text)) return false;
    }
    return false;
}

void add_placeholder_reads(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[static_cast<size_t>(i)];
        if (t.text != "_" || t.member) continue;
        if (underscore_is_write(tokens, i)) continue;
        result.placeholder_read += 1;
        add_finding(result, t.line, "reading '_' uses the placeholder value; use a real name",
                    LintKind::PlaceholderRead, t.column, 1, "_");
    }
}

struct DeprecatedGlobal {
    const char* name;
    const char* replacement;
};

constexpr DeprecatedGlobal kDeprecatedGlobals[] = {
    {"ypcall", "pcall"},
    {"elapsedTime", "os.clock"},
    {"printidentity", ""},
    {"DebuggerManager", ""},
    {"stats", ""},
    {"version", ""},
    {"Game", "game"},
    {"wait", "task.wait"},
    {"spawn", "task.spawn"},
    {"delay", "task.delay"},
};

// Deprecated Roblox globals: ypcall, elapsedTime, printidentity,
// DebuggerManager, stats, version, Game, and wait/spawn/delay when the name is
// used as a value instead of called (calls are the Deprecated check). Names
// declared as locals anywhere in the script stay quiet.
void add_deprecated_globals(const std::vector<symbols::Token>& tokens, const TokenInfo& info,
                            LintResult& result) {
    std::unordered_map<std::string, bool> locals;
    for (const Decl& d : collect_declarations(tokens, info.fn_level)) locals[d.name] = true;
    for (size_t i = 0; i < tokens.size(); ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member) continue;
        const DeprecatedGlobal* hit = nullptr;
        for (const DeprecatedGlobal& item : kDeprecatedGlobals) {
            if (t.text == item.name) {
                hit = &item;
                break;
            }
        }
        if (!hit) continue;
        if (locals.count(t.text)) continue;
        if (underscore_is_write(tokens, static_cast<int>(i))) continue;
        const bool is_task = t.text == "wait" || t.text == "spawn" || t.text == "delay";
        if (is_task && i + 1 < tokens.size() && tokens[i + 1].text == "(") continue;
        result.deprecated_global += 1;
        std::string message = "global '" + t.text + "' is deprecated";
        if (hit->replacement[0] != '\0') {
            message += "; use '" + std::string(hit->replacement) + "' instead";
        }
        add_finding(result, t.line, message, LintKind::DeprecatedGlobal, t.column,
                    static_cast<int>(t.text.size()), t.text);
    }
}

bool is_builtin_global(const std::string& name) {
    static const char* const kList[] = {
        "math", "string", "table", "task", "os", "debug", "utf8", "coroutine", "bit32", "buffer",
        "print", "warn", "error", "assert", "pcall", "xpcall", "type", "typeof", "tostring",
        "tonumber", "pairs", "ipairs", "next", "select", "require", "rawget", "rawset", "rawequal",
        "rawlen", "setmetatable", "getmetatable", "unpack", "newproxy", "loadstring", "getfenv",
        "setfenv", "tick", "time", "wait", "spawn", "delay", "elapsedTime", "settings", "stats",
        "version", "ypcall", "printidentity", "DebuggerManager", "Game", "game", "workspace",
        "script", "plugin", "Instance", "Vector3", "Vector2", "Vector3int16", "Vector2int16",
        "Color3", "CFrame", "UDim", "UDim2", "Enum", "BrickColor", "TweenInfo", "NumberRange",
        "NumberSequence", "ColorSequence", "ColorSequenceKeypoint", "NumberSequenceKeypoint", "Ray",
        "Region3", "Region3int16", "Rect", "Random", "PhysicalProperties", "Font", "Axes", "Faces",
        "DateTime", "OverlapParams", "RaycastParams", "RaycastResult", "PathWaypoint",
        "DockWidgetPluginGuiInfo", "SharedTable", "Secret", "Content", "CatalogSearchParams",
        "FloatCurve", "RotationCurve", "Path2DControlPoint", "shared", "_G", "_VERSION",
        "getgenv", "getrenv", "getsenv", "getreg", "getgc", "getloadedmodules", "getscripts",
        "getinstances", "getnilinstances", "getconnections", "getcallingscript", "getrawmetatable",
        "setrawmetatable", "setreadonly", "isreadonly", "hookfunction", "hookmetamethod",
        "newcclosure", "checkcaller", "iscclosure", "islclosure", "clonefunction", "getupvalues",
        "getconstants", "getproto", "setupvalue", "setconstant", "getnamecallmethod",
        "setnamecallmethod", "fireclickdetector", "firetouchinterest", "fireproximityprompt",
        "setclipboard", "toclipboard", "identifyexecutor", "getexecutorname", "request",
        "http_request", "syn", "readfile", "writefile", "appendfile", "isfile", "isfolder",
        "listfiles", "makefolder", "delfile", "delfolder", "loadfile", "dofile", "getcustomasset",
        "setfpscap", "queue_on_teleport", "queueonteleport", "decompile", "getscriptbytecode",
        "getscripthash", "gethui", "protectgui", "protect_gui", "unprotectgui", "iswindowvisible",
        "setwindowvisible", "getthreadidentity", "getidentity", "setidentity", "setthreadidentity",
        "getthreadcontext", "setthreadcontext", "getsecurity", "setsecurity", "getfpscap",
        "getping", "getserverip", "getplaceid", "getgameid", "getjobid", "getuserid", "getname",
        "getdisplayname", "getavatar", "isnetworkowner", "getnetworkowner", "getnetworkping",
        "getmemoryusage", "getcpuusage", "getgpuusage", "getallthreads", "getthreads",
        "PluginManager", "UserSettings", "gcinfo", "self",
    };
    for (const char* item : kList) {
        if (name == item) return true;
    }
    return false;
}

// A global that is assigned but only used inside one function, or never read
// before it is written inside a function: both can be a local instead.
void add_global_used_as_local(const std::vector<symbols::Token>& tokens, const TokenInfo& info,
                              LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    std::unordered_map<std::string, bool> locals;
    for (const Decl& d : collect_declarations(tokens, info.fn_level)) locals[d.name] = true;
    std::unordered_map<std::string, bool> candidates;
    std::vector<std::string> order;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member) continue;
        if (t.text.empty() || t.text[0] == '_') continue;
        if (locals.count(t.text) || is_builtin_global(t.text)) continue;
        bool write = false;
        if (i + 1 < n) {
            const std::string& next = tokens[i + 1].text;
            if ((next == "=" || next == "+=" || next == "-=" || next == "*=" || next == "/=" ||
                 next == "%=" || next == "^=" || next == "..=" || next == "//=") &&
                at_statement_start(tokens, i)) {
                write = true;
            }
        }
        if (!write && i > 0 && tokens[i - 1].text == "function" && !tokens[i - 1].member &&
            at_statement_start(tokens, i - 1) && i + 1 < n && tokens[i + 1].text == "(") {
            write = true;
        }
        if (!write) continue;
        if (!candidates.count(t.text)) {
            candidates[t.text] = true;
            order.push_back(t.text);
        }
    }
    for (const std::string& name : order) {
        struct Ref {
            int idx;
            bool write;
        };
        std::vector<Ref> refs;
        for (int i = 0; i < n; ++i) {
            const symbols::Token& t = tokens[i];
            if (t.text != name || t.member) continue;
            if (underscore_is_write(tokens, i)) {
                if (i > 0 && (tokens[i - 1].text == "local" || tokens[i - 1].text == "for")) continue;
                refs.push_back({i, true});
            } else {
                refs.push_back({i, false});
            }
        }
        if (refs.empty()) continue;
        // The name in `function name()` belongs to the enclosing scope, not to
        // the function body.
        auto ref_fn = [&](int idx) {
            int id = info.fn_id[static_cast<size_t>(idx)];
            if (id >= 0 && idx > 0 && tokens[idx - 1].text == "function" &&
                !tokens[idx - 1].member) {
                id = info.fns[static_cast<size_t>(id)].parent;
            }
            return id;
        };
        bool all_in_one_fn = true;
        int fn = -1;
        for (const Ref& r : refs) {
            const int id = ref_fn(r.idx);
            if (id < 0) {
                all_in_one_fn = false;
                break;
            }
            if (fn < 0) {
                fn = id;
            } else if (fn != id) {
                all_in_one_fn = false;
                break;
            }
        }
        const symbols::Token& first = tokens[static_cast<size_t>(refs.front().idx)];
        if (all_in_one_fn && fn >= 0 && fn < static_cast<int>(info.fns.size())) {
            const FnScope& scope = info.fns[static_cast<size_t>(fn)];
            std::string message = "global '" + name + "' is only used in the enclosing function ";
            if (!scope.name.empty()) {
                message += "'" + scope.name + "'";
            } else {
                message += "defined at line " + std::to_string(scope.line);
            }
            message += "; consider changing it to local";
            result.global_local += 1;
            add_finding(result, first.line, message, LintKind::GlobalUsedAsLocal, first.column,
                        static_cast<int>(first.text.size()), name);
            continue;
        }
        if (refs.front().write && ref_fn(refs.front().idx) >= 0) {
            result.global_local += 1;
            add_finding(result, first.line,
                        "global '" + name +
                            "' is never read before being written; consider changing it to local",
                        LintKind::GlobalUsedAsLocal, first.column,
                        static_cast<int>(first.text.size()), name);
        }
    }
}

std::string unquote_string(const std::string& raw) {
    if (raw.size() < 2) return {};
    const char quote = raw.front();
    if (quote != '"' && quote != '\'') return {};
    std::string out;
    for (size_t i = 1; i + 1 < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2 < raw.size()) {
            ++i;
            out += raw[i];
        } else {
            out += raw[i];
        }
    }
    return out;
}

// Length of the string literal that starts at `start` in the original source.
size_t string_literal_length(std::string_view source, size_t start) {
    if (start >= source.size()) return 0;
    const char quote = source[start];
    if (quote != '"' && quote != '\'') return 0;
    size_t end = start + 1;
    while (end < source.size() && source[end] != '\n') {
        if (source[end] == '\\' && end + 1 < source.size()) {
            end += 2;
            continue;
        }
        if (source[end] == quote) return end + 1 - start;
        ++end;
    }
    return 0;
}

bool is_primitive_type_name(const std::string& name) {
    static const char* const kList[] = {"nil", "boolean", "userdata", "number", "string", "table",
                                        "function", "thread", "buffer", "vector"};
    for (const char* item : kList) {
        if (name == item) return true;
    }
    return false;
}

const std::vector<std::string>& roblox_type_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out = {
            "Vector3", "Vector2", "Vector3int16", "Vector2int16", "CFrame", "Color3", "BrickColor",
            "UDim", "UDim2", "Enum", "EnumItem", "TweenInfo", "NumberRange", "NumberSequence",
            "ColorSequence", "ColorSequenceKeypoint", "NumberSequenceKeypoint", "Ray", "Region3",
            "Region3int16", "Rect", "Random", "PhysicalProperties", "Font", "Axes", "Faces", "Instance",
            "RBXScriptSignal", "RBXScriptConnection", "DateTime", "OverlapParams", "RaycastParams",
            "RaycastResult", "PathWaypoint", "DockWidgetPluginGuiInfo", "SharedTable", "Secret",
            "Content", "CatalogSearchParams", "FloatCurve", "RotationCurve", "Path2DControlPoint",
            "SecurityCapabilities", "OpenCloudModel", "AudioPlayer", "AudioEmitter", "AudioListener",
            "AudioDeviceOutput", "AudioDeviceInput", "AudioFader", "AudioEqualizer", "AudioReverb",
            "AudioPitchShifter", "AudioChorus", "AudioFlanger", "AudioEcho", "AudioDistortion",
            "AudioLimiter", "AudioCompressor", "AudioFilter", "AudioAnalyzer", "AudioSearchParams",
            "AudioMetadata", "AudioTextToSpeech", "AudioSpeechToText",
        };
        for (const std::string& name : roblox_api::classes()) out.push_back(name);
        for (const std::string& name : roblox_api::enums()) out.push_back(name);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }();
    return names;
}

bool is_roblox_type_name(const std::string& name) {
    const auto& names = roblox_type_names();
    return std::binary_search(names.begin(), names.end(), name);
}

const std::vector<std::string>& primitive_type_names() {
    static const std::vector<std::string> names = {"nil", "boolean", "userdata", "number", "string",
                                                   "table", "function", "thread", "buffer", "vector"};
    return names;
}

// String literals that name a type or a class: type(x) == "number",
// typeof(x) == "Vector3", Instance.new("Part"), obj:IsA("BasePart") and
// game:GetService("Players"). A typo in any of them is reported.
void add_unknown_types(const std::vector<symbols::Token>& tokens, std::string_view source,
                       LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    auto string_value = [&](int idx) -> std::string {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        if (!is_string_token(t)) return {};
        const size_t len = string_literal_length(source, t.start);
        if (len == 0) return {};
        return unquote_string(std::string(source.substr(t.start, len)));
    };
    auto flag = [&](int idx, const std::string& message, const std::string& token,
                    const std::string& suggestion = {}) {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        const size_t len = string_literal_length(source, t.start);
        result.unknown_type += 1;
        std::string text = message;
        if (!suggestion.empty()) text += "; did you mean '" + suggestion + "'?";
        add_finding(result, t.line, text, LintKind::UnknownType, t.column,
                    static_cast<int>(len == 0 ? 1 : len), token, suggestion);
    };
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[static_cast<size_t>(i)];
        if (!is_string_token(t)) continue;
        const std::string value = string_value(i);
        if (value.empty()) continue;
        int call_name = -1;
        if (i >= 2 && (tokens[i - 1].text == "==" || tokens[i - 1].text == "~=") &&
            tokens[i - 2].text == ")") {
            int depth = 0;
            for (int j = i - 2; j >= 0; --j) {
                if (tokens[j].text == ")") {
                    ++depth;
                } else if (tokens[j].text == "(") {
                    --depth;
                    if (depth == 0) {
                        if (j > 0 &&
                            (tokens[j - 1].text == "type" || tokens[j - 1].text == "typeof") &&
                            !tokens[j - 1].member) {
                            call_name = j - 1;
                        }
                        break;
                    }
                }
            }
        } else if (i + 3 < n && (tokens[i + 1].text == "==" || tokens[i + 1].text == "~=") &&
                   (tokens[i + 2].text == "type" || tokens[i + 2].text == "typeof") &&
                   !tokens[i + 2].member && tokens[i + 3].text == "(") {
            call_name = i + 2;
        }
        if (call_name >= 0) {
            const bool is_typeof = tokens[call_name].text == "typeof";
            if (is_typeof) {
                if (!is_primitive_type_name(value) && !is_roblox_type_name(value)) {
                    flag(i, "unknown type '" + value + "'", value,
                         suggest_from(value, roblox_type_names()));
                }
            } else if (!is_primitive_type_name(value)) {
                flag(i, "unknown type '" + value + "' (expected a primitive type)", value,
                     suggest_from(value, primitive_type_names()));
            }
            continue;
        }
        if (i >= 2 && tokens[i - 1].text == "(" && tokens[i - 2].ident) {
            const std::string& fn = tokens[i - 2].text;
            const bool member_call =
                i >= 3 && (tokens[i - 3].text == "." || tokens[i - 3].text == ":");
            if (fn == "new" && member_call && i >= 4 && tokens[i - 4].text == "Instance") {
                if (!roblox_api::is_class(value)) {
                    flag(i, "unknown class '" + value + "'", value,
                         suggest_from(value, roblox_api::creatable_classes()));
                } else if (!roblox_api::is_creatable(value)) {
                    flag(i, "class '" + value + "' cannot be created with Instance.new", value);
                }
            } else if (fn == "IsA" && member_call) {
                if (!roblox_api::is_class(value)) {
                    flag(i, "unknown class '" + value + "'", value,
                         suggest_from(value, roblox_api::classes()));
                }
            } else if (fn == "GetService" && member_call) {
                if (!roblox_api::is_class(value)) {
                    flag(i, "unknown service '" + value + "'", value,
                         suggest_from(value, roblox_api::services()));
                } else if (!roblox_api::is_service(value)) {
                    flag(i, "'" + value + "' is not a service", value);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Roblox API lints (0.126.0): unknown members, unknown enum items, methods
// called with '.' and deprecated members, checked against the API dump.

struct ApiType {
    std::string cls;
    bool lower_bound = false;
    bool valid() const { return !cls.empty(); }
};

struct ApiBinding {
    std::string name;
    std::string cls;
    bool lower_bound = false;
    int depth = 0;
};

bool is_assign_op(const std::string& s) {
    return s == "=" || s == "+=" || s == "-=" || s == "*=" || s == "/=" || s == "%=" ||
           s == "^=" || s == "..=" || s == "//=";
}

// Walks a script once, tracks the Roblox class of locals and parameters, and
// checks member access, enum items and deprecated members against the dump.
// Reads stay quiet unless the name is a near miss, because `inst.Foo` may be
// a child; `:` calls and property writes are strict, because children are not
// callable and Instances reject unknown keys on write.
struct ApiScan {
    const std::vector<symbols::Token>& tokens;
    std::string_view source;
    LintResult& result;
    std::vector<ApiBinding> bindings;
    int n = 0;
    bool quiet = false; // hover mode: resolve receivers without lint findings

    ApiScan(const std::vector<symbols::Token>& t, std::string_view s, LintResult& r)
        : tokens(t), source(s), result(r), n(static_cast<int>(t.size())) {}

    std::string string_at(int idx) const {
        if (idx < 0 || idx >= n) return {};
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        if (!is_string_token(t)) return {};
        const size_t len = string_literal_length(source, t.start);
        if (len == 0) return {};
        return unquote_string(std::string(source.substr(t.start, len)));
    }

    int matching_close(int open) const {
        int depth = 0;
        for (int j = open; j < n; ++j) {
            const std::string& s = tokens[static_cast<size_t>(j)].text;
            if (s == "(" || s == "{" || s == "[") {
                ++depth;
            } else if (s == ")" || s == "}" || s == "]") {
                --depth;
                if (depth == 0) return j;
            }
        }
        return -1;
    }

    int matching_open(int close) const {
        int depth = 0;
        for (int j = close; j >= 0; --j) {
            const std::string& s = tokens[static_cast<size_t>(j)].text;
            if (s == ")" || s == "}" || s == "]") {
                ++depth;
            } else if (s == "(" || s == "{" || s == "[") {
                --depth;
                if (depth == 0) return j;
            }
        }
        return -1;
    }

    const ApiBinding* find_binding(const std::string& name) const {
        for (auto it = bindings.rbegin(); it != bindings.rend(); ++it) {
            if (it->name == name) return &*it;
        }
        return nullptr;
    }

    void pop_bindings(int depth) {
        while (!bindings.empty() && bindings.back().depth > depth) bindings.pop_back();
    }

    void set_binding(const std::string& name, const std::string& cls, bool lower_bound, int depth) {
        for (auto it = bindings.rbegin(); it != bindings.rend(); ++it) {
            if (it->depth < depth) break;
            if (it->name == name && it->depth == depth) {
                it->cls = cls;
                it->lower_bound = lower_bound;
                return;
            }
        }
        bindings.push_back({name, cls, lower_bound, depth});
    }

    void clear_binding(const std::string& name) {
        for (auto it = bindings.rbegin(); it != bindings.rend(); ++it) {
            if (it->name == name) {
                it->cls.clear();
                it->lower_bound = false;
                return;
            }
        }
    }

    const std::vector<roblox_api::Member>& members_for(const ApiType& type) const {
        return type.lower_bound ? roblox_api::all_members_with_subclasses(type.cls)
                                : roblox_api::all_members_of(type.cls);
    }

    const roblox_api::Member* find_member(const ApiType& type, const std::string& name) const {
        if (!type.valid()) return nullptr;
        for (const roblox_api::Member& member : members_for(type)) {
            if (member.name == name) return &member;
        }
        return nullptr;
    }

    ApiType type_from_name(const std::string& name, bool lower_bound) const {
        if (name.empty() || !roblox_api::is_class(name)) return {};
        return {name, lower_bound};
    }

    std::string first_string_arg(int open) const {
        if (open < 0 || open + 1 >= n) return {};
        return string_at(open + 1);
    }

    ApiType return_type_of(const roblox_api::Member& member) const {
        const size_t arrow = member.detail.find("-> ");
        if (arrow == std::string::npos) return {};
        std::string ret = member.detail.substr(arrow + 3);
        while (!ret.empty() && (ret.back() == ' ' || ret.back() == '?')) ret.pop_back();
        return type_from_name(ret, true);
    }

    // Class of the expression that ends at token `j`, or empty when unknown.
    ApiType type_of_end(int j, int depth) const {
        if (j < 0 || j >= n || depth > 16) return {};
        const symbols::Token& t = tokens[static_cast<size_t>(j)];
        if (t.ident) {
            if (t.member) {
                if (j < 2) return {};
                const std::string& op = tokens[static_cast<size_t>(j - 1)].text;
                if (op != "." && op != ":") return {};
                const ApiType recv = type_of_end(j - 2, depth + 1);
                if (!recv.valid()) return {};
                const bool called = j + 1 < n && tokens[static_cast<size_t>(j + 1)].text == "(";
                if (op == ":" && called && t.text == "Clone") return recv;
                const roblox_api::Member* member = find_member(recv, t.text);
                if (!member) return {};
                if (member->kind == 'P') return type_from_name(member->detail, true);
                if (member->kind == 'F' && called) {
                    if (t.text == "GetService" || t.text == "FindFirstChildOfClass") {
                        const std::string arg = first_string_arg(j + 1);
                        if (roblox_api::is_class(arg)) return {arg, false};
                        return {};
                    }
                    if (t.text == "FindFirstChildWhichIsA") {
                        const std::string arg = first_string_arg(j + 1);
                        if (roblox_api::is_class(arg)) return {arg, true};
                        return {};
                    }
                    if (t.text == "FindFirstChild" || t.text == "WaitForChild" ||
                        t.text == "FindFirstDescendant" || t.text == "FindFirstAncestor" ||
                        t.text == "FindFirstAncestorOfClass" || t.text == "FindFirstAncestorWhichIsA") {
                        return {};
                    }
                    return return_type_of(*member);
                }
                return {};
            }
            if (t.text == "game" && !find_binding("game")) return {"DataModel", false};
            if ((t.text == "workspace" || t.text == "Workspace") && !find_binding(t.text)) {
                return {"Workspace", false};
            }
            if (const ApiBinding* binding = find_binding(t.text)) {
                if (!binding->cls.empty()) return {binding->cls, binding->lower_bound};
            }
            return {};
        }
        if (t.text == ")") {
            const int open = matching_open(j);
            if (open < 0) return {};
            if (open >= 2 && tokens[static_cast<size_t>(open - 1)].ident &&
                (tokens[static_cast<size_t>(open - 2)].text == "." ||
                 tokens[static_cast<size_t>(open - 2)].text == ":")) {
                const std::string& method = tokens[static_cast<size_t>(open - 1)].text;
                if (method == "new" && open >= 3 &&
                    tokens[static_cast<size_t>(open - 3)].text == "Instance" &&
                    tokens[static_cast<size_t>(open - 2)].text == ".") {
                    const std::string arg = first_string_arg(open);
                    if (roblox_api::is_class(arg)) return {arg, false};
                    return {};
                }
                const ApiType recv = type_of_end(open - 3, depth + 1);
                if (!recv.valid()) return {};
                if (method == "Clone") return recv;
                if (method == "GetService" || method == "FindFirstChildOfClass") {
                    const std::string arg = first_string_arg(open);
                    if (roblox_api::is_class(arg)) return {arg, false};
                    return {};
                }
                if (method == "FindFirstChildWhichIsA") {
                    const std::string arg = first_string_arg(open);
                    if (roblox_api::is_class(arg)) return {arg, true};
                    return {};
                }
                if (method == "FindFirstChild" || method == "WaitForChild" ||
                    method == "FindFirstDescendant" || method == "FindFirstAncestor") {
                    return {};
                }
                const roblox_api::Member* member = find_member(recv, method);
                if (member && member->kind == 'F') return return_type_of(*member);
            }
            return {};
        }
        return {};
    }

    // Last token of the expression that starts at `start` (a simple chain of
    // names, member accesses and calls).
    int expr_end_from(int start) const {
        if (start < 0 || start >= n) return -1;
        int end = start;
        if (tokens[static_cast<size_t>(end)].text == "(" || tokens[static_cast<size_t>(end)].text == "{") {
            const int close = matching_close(end);
            return close >= 0 ? close : end;
        }
        if (!tokens[static_cast<size_t>(end)].ident) return end;
        while (end + 1 < n) {
            const std::string& next = tokens[static_cast<size_t>(end + 1)].text;
            if (next == "(") {
                const int close = matching_close(end + 1);
                if (close < 0) break;
                end = close;
                continue;
            }
            if ((next == "." || next == ":") && end + 2 < n &&
                tokens[static_cast<size_t>(end + 2)].ident) {
                end += 2;
                continue;
            }
            break;
        }
        return end;
    }

    void skip_type(int& k, int close) const {
        int nest = 0;
        while (k < close) {
            const std::string& s = tokens[static_cast<size_t>(k)].text;
            if (s == "<" || s == "(" || s == "{" || s == "[") {
                ++nest;
                ++k;
                continue;
            }
            if (s == ">" || s == ")" || s == "}" || s == "]") {
                if (nest == 0) break;
                --nest;
                ++k;
                continue;
            }
            if (nest == 0 && (s == "," || s == "=")) break;
            ++k;
        }
    }

    void handle_local(int& i) {
        const int local_depth = tokens[static_cast<size_t>(i)].depth;
        int j = i + 1;
        if (j >= n) return;
        if (tokens[static_cast<size_t>(j)].text == "function") {
            if (j + 1 < n && tokens[static_cast<size_t>(j + 1)].ident) {
                set_binding(tokens[static_cast<size_t>(j + 1)].text, {}, false, local_depth);
            }
            i = j - 1;
            return;
        }
        struct NameInfo {
            std::string name;
            std::string type;
        };
        std::vector<NameInfo> names;
        while (j < n) {
            if (!tokens[static_cast<size_t>(j)].ident) break;
            NameInfo info;
            info.name = tokens[static_cast<size_t>(j)].text;
            ++j;
            if (j < n && tokens[static_cast<size_t>(j)].text == "<") {
                int nest = 1;
                ++j;
                while (j < n && nest > 0) {
                    if (tokens[static_cast<size_t>(j)].text == "<") ++nest;
                    else if (tokens[static_cast<size_t>(j)].text == ">") --nest;
                    ++j;
                }
            }
            if (j < n && tokens[static_cast<size_t>(j)].text == ":") {
                ++j;
                if (j < n && tokens[static_cast<size_t>(j)].ident) {
                    info.type = tokens[static_cast<size_t>(j)].text;
                    ++j;
                }
                skip_type(j, n);
            }
            names.push_back(std::move(info));
            if (j < n && tokens[static_cast<size_t>(j)].text == ",") {
                ++j;
                continue;
            }
            break;
        }
        const int eq = (j < n && tokens[static_cast<size_t>(j)].text == "=") ? j : -1;
        for (const NameInfo& info : names) {
            std::string cls;
            bool lower = false;
            if (!info.type.empty()) {
                if (roblox_api::is_class(info.type)) {
                    cls = info.type;
                    lower = true;
                }
            } else if (names.size() == 1 && eq >= 0) {
                const int end = expr_end_from(eq + 1);
                if (end >= 0) {
                    const ApiType type = type_of_end(end, 0);
                    cls = type.cls;
                    lower = type.lower_bound;
                }
            }
            set_binding(info.name, cls, lower, local_depth);
        }
        i = j - 1;
    }

    void handle_for(int i) {
        int j = i + 1;
        const int depth = tokens[static_cast<size_t>(i)].depth + 1;
        while (j < n) {
            if (tokens[static_cast<size_t>(j)].ident) {
                set_binding(tokens[static_cast<size_t>(j)].text, {}, false, depth);
                ++j;
                continue;
            }
            if (tokens[static_cast<size_t>(j)].text == ",") {
                ++j;
                continue;
            }
            break;
        }
    }

    void handle_function(int i) {
        int j = i + 1;
        while (j < n) {
            const std::string& s = tokens[static_cast<size_t>(j)].text;
            if (s == "(") break;
            if (tokens[static_cast<size_t>(j)].ident || s == "." || s == ":") {
                ++j;
                continue;
            }
            if (s == "<") {
                int nest = 1;
                ++j;
                while (j < n && nest > 0) {
                    if (tokens[static_cast<size_t>(j)].text == "<") ++nest;
                    else if (tokens[static_cast<size_t>(j)].text == ">") --nest;
                    ++j;
                }
                continue;
            }
            return;
        }
        if (j >= n) return;
        const int open = j;
        const int close = matching_close(open);
        if (close < 0) return;
        int k = open + 1;
        while (k < close) {
            if (tokens[static_cast<size_t>(k)].text == ",") {
                ++k;
                continue;
            }
            if (tokens[static_cast<size_t>(k)].text == "...") {
                ++k;
                if (k < close && tokens[static_cast<size_t>(k)].text == ":") {
                    ++k;
                    skip_type(k, close);
                }
                continue;
            }
            if (tokens[static_cast<size_t>(k)].ident) {
                const std::string name = tokens[static_cast<size_t>(k)].text;
                const int depth = tokens[static_cast<size_t>(k)].depth;
                std::string cls;
                bool lower = false;
                ++k;
                if (k < close && tokens[static_cast<size_t>(k)].text == ":") {
                    ++k;
                    if (k < close && tokens[static_cast<size_t>(k)].ident) {
                        const std::string type = tokens[static_cast<size_t>(k)].text;
                        if (roblox_api::is_class(type)) {
                            cls = type;
                            lower = true;
                        }
                        ++k;
                    }
                    skip_type(k, close);
                }
                set_binding(name, cls, lower, depth);
                continue;
            }
            ++k;
        }
    }

    bool is_assignment_at(int i) const {
        if (i < 0 || i >= n) return false;
        if (i > 0) {
            const std::string& prev = tokens[static_cast<size_t>(i - 1)].text;
            if (prev == "local" || prev == "." || prev == ":" || prev == "function" || prev == "for") {
                return false;
            }
        }
        if (i + 1 < n && is_assign_op(tokens[static_cast<size_t>(i + 1)].text)) return true;
        int j = i;
        while (j + 2 < n && tokens[static_cast<size_t>(j + 1)].text == "," &&
               tokens[static_cast<size_t>(j + 2)].ident) {
            j += 2;
        }
        return j > i && j + 1 < n && tokens[static_cast<size_t>(j + 1)].text == "=";
    }

    void clear_assigned(int i) {
        clear_binding(tokens[static_cast<size_t>(i)].text);
        int j = i;
        while (j + 2 < n && tokens[static_cast<size_t>(j + 1)].text == "," &&
               tokens[static_cast<size_t>(j + 2)].ident) {
            j += 2;
            clear_binding(tokens[static_cast<size_t>(j)].text);
        }
    }

    void check_member(int i) {
        const symbols::Token& t = tokens[static_cast<size_t>(i)];
        const std::string& op = tokens[static_cast<size_t>(i - 1)].text;
        const std::string& name = t.text;
        const ApiType recv = type_of_end(i - 2, 0);
        if (!recv.valid()) return;
        const bool called = i + 1 < n && tokens[static_cast<size_t>(i + 1)].text == "(";
        const bool write = op == "." && i + 1 < n && is_assign_op(tokens[static_cast<size_t>(i + 1)].text);
        const auto& members = members_for(recv);
        const roblox_api::Member* exact = nullptr;
        for (const roblox_api::Member& member : members) {
            if (member.name == name) {
                exact = &member;
                break;
            }
        }
        if (exact) {
            if (exact->deprecated) {
                result.deprecated_api += 1;
                add_finding(result, t.line, "member '" + name + "' on " + recv.cls + " is deprecated",
                            LintKind::DeprecatedApi, t.column, static_cast<int>(name.size()), name);
                return;
            }
            if (write && exact->read_only) {
                result.read_only_write += 1;
                add_finding(result, t.line,
                            "property '" + name + "' on " + recv.cls + " is read-only",
                            LintKind::ReadOnlyWrite, t.column, static_cast<int>(name.size()), name);
                return;
            }
            if (op == ":" && called && exact->kind != 'F') {
                const char* kind_name = exact->kind == 'E' ? "an event" : "a property";
                result.unknown_member += 1;
                add_finding(result, t.line,
                            "'" + name + "' on " + recv.cls + " is " + kind_name + ", not a method",
                            LintKind::UnknownMember, t.column, static_cast<int>(name.size()), name);
                return;
            }
            if (op == "." && called && exact->kind == 'F') {
                const bool explicit_self = i >= 2 && tokens[static_cast<size_t>(i - 2)].ident &&
                                           !tokens[static_cast<size_t>(i - 2)].member && i + 2 < n &&
                                           tokens[static_cast<size_t>(i + 2)].text ==
                                               tokens[static_cast<size_t>(i - 2)].text;
                if (!explicit_self) {
                    result.dot_method_call += 1;
                    add_finding(result, t.line,
                                "method '" + name + "' is called with '.'; use ':' instead",
                                LintKind::DotMethodCall, tokens[static_cast<size_t>(i - 1)].column, 1,
                                name, ":");
                }
                return;
            }
            if (op == ":" && called && name == "GetPropertyChangedSignal" && i + 2 < n &&
                is_string_token(tokens[static_cast<size_t>(i + 2)])) {
                const symbols::Token& arg_tok = tokens[static_cast<size_t>(i + 2)];
                const std::string prop = string_at(i + 2);
                if (!prop.empty()) {
                    bool found = false;
                    for (const roblox_api::Member& member : members) {
                        if (member.kind == 'P' && member.name == prop) {
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        const std::string suggestion = suggest_member(members, prop, 'P');
                        std::string message = "unknown property '" + prop + "' on " + recv.cls;
                        if (!suggestion.empty()) message += "; did you mean '" + suggestion + "'?";
                        const size_t len = string_literal_length(source, arg_tok.start);
                        result.unknown_member += 1;
                        add_finding(result, arg_tok.line, message, LintKind::UnknownMember,
                                    arg_tok.column, static_cast<int>(len == 0 ? 1 : len), prop,
                                    suggestion);
                    }
                }
                return;
            }
            return;
        }
        if (!write && !name.empty() && std::islower(static_cast<unsigned char>(name[0]))) {
            const std::string upper = upper_first(name);
            for (const roblox_api::Member& member : members) {
                if (member.name == upper) return;
            }
        }
        const std::string suggestion = suggest_member(members, name);
        const bool strict = write || called;
        if (!strict && suggestion.empty()) return;
        std::string message = "unknown member '" + name + "' on " + recv.cls;
        if (!suggestion.empty()) message += "; did you mean '" + suggestion + "'?";
        result.unknown_member += 1;
        add_finding(result, t.line, message, LintKind::UnknownMember, t.column,
                    static_cast<int>(name.size()), name, suggestion);
    }

    void check_enum(int i) {
        if (i + 2 >= n || tokens[static_cast<size_t>(i + 1)].text != "." ||
            !tokens[static_cast<size_t>(i + 2)].ident) {
            return;
        }
        const symbols::Token& enum_tok = tokens[static_cast<size_t>(i + 2)];
        const std::string& enum_name = enum_tok.text;
        if (!roblox_api::is_enum(enum_name)) {
            const std::string suggestion = suggest_from(enum_name, roblox_api::enums());
            std::string message = "unknown enum '" + enum_name + "'";
            if (!suggestion.empty()) message += "; did you mean '" + suggestion + "'?";
            result.unknown_enum += 1;
            add_finding(result, enum_tok.line, message, LintKind::UnknownEnum, enum_tok.column,
                        static_cast<int>(enum_name.size()), enum_name, suggestion);
            return;
        }
        if (i + 4 < n && tokens[static_cast<size_t>(i + 3)].text == "." &&
            tokens[static_cast<size_t>(i + 4)].ident) {
            const symbols::Token& item_tok = tokens[static_cast<size_t>(i + 4)];
            const std::string& item = item_tok.text;
            const bool method = item == "GetEnumItems" || item == "FromName" || item == "FromValue";
            const bool called = i + 5 < n && tokens[static_cast<size_t>(i + 5)].text == "(";
            if (!method && !called) {
                const auto& items = roblox_api::enum_items(enum_name);
                bool found = false;
                for (const std::string& known : items) {
                    if (known == item) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    const std::string suggestion = suggest_from(item, items);
                    std::string message = "unknown item '" + item + "' on Enum." + enum_name;
                    if (!suggestion.empty()) message += "; did you mean '" + suggestion + "'?";
                    result.unknown_enum += 1;
                    add_finding(result, item_tok.line, message, LintKind::UnknownEnum, item_tok.column,
                                static_cast<int>(item.size()), item, suggestion);
                } else if (roblox_api::is_deprecated_enum_item(enum_name, item)) {
                    result.deprecated_api += 1;
                    add_finding(result, item_tok.line,
                                "item '" + item + "' on Enum." + enum_name + " is deprecated",
                                LintKind::DeprecatedApi, item_tok.column,
                                static_cast<int>(item.size()), item);
                }
            }
            return;
        }
        if (i + 6 < n && tokens[static_cast<size_t>(i + 3)].text == ":" &&
            tokens[static_cast<size_t>(i + 4)].text == "FromName" &&
            tokens[static_cast<size_t>(i + 5)].text == "(" &&
            is_string_token(tokens[static_cast<size_t>(i + 6)])) {
            const symbols::Token& arg_tok = tokens[static_cast<size_t>(i + 6)];
            const std::string item = string_at(i + 6);
            if (item.empty()) return;
            const auto& items = roblox_api::enum_items(enum_name);
            bool found = false;
            for (const std::string& known : items) {
                if (known == item) {
                    found = true;
                    break;
                }
            }
            if (found) {
                if (roblox_api::is_deprecated_enum_item(enum_name, item)) {
                    const size_t len = string_literal_length(source, arg_tok.start);
                    result.deprecated_api += 1;
                    add_finding(result, arg_tok.line,
                                "item '" + item + "' on Enum." + enum_name + " is deprecated",
                                LintKind::DeprecatedApi, arg_tok.column,
                                static_cast<int>(len == 0 ? 1 : len), item);
                }
                return;
            }
            const std::string suggestion = suggest_from(item, items);
            std::string message = "unknown item '" + item + "' on Enum." + enum_name;
            if (!suggestion.empty()) message += "; did you mean '" + suggestion + "'?";
            const size_t len = string_literal_length(source, arg_tok.start);
            result.unknown_enum += 1;
            add_finding(result, arg_tok.line, message, LintKind::UnknownEnum, arg_tok.column,
                        static_cast<int>(len == 0 ? 1 : len), item, suggestion);
        }
    }

    // Walks the tokens before `stop` to keep the local bindings current. When
    // `quiet` is set the API checks stay off, so hover can reuse the same
    // receiver resolution without producing findings.
    void advance(int stop) {
        int i = 0;
        while (i < n && i < stop) {
            pop_bindings(tokens[static_cast<size_t>(i)].depth);
            const symbols::Token& t = tokens[static_cast<size_t>(i)];
            if (t.text == "local") {
                handle_local(i);
                ++i;
                continue;
            }
            if (t.text == "function") {
                handle_function(i);
                ++i;
                continue;
            }
            if (t.text == "for") {
                handle_for(i);
                ++i;
                continue;
            }
            if (t.ident && !t.member) {
                if (is_assignment_at(i)) {
                    clear_assigned(i);
                    ++i;
                    continue;
                }
                if (!quiet && t.text == "Enum" && !find_binding("Enum")) check_enum(i);
            }
            if (!quiet && t.ident && t.member && i >= 2) {
                const std::string& op = tokens[static_cast<size_t>(i - 1)].text;
                if (op == "." || op == ":") check_member(i);
            }
            ++i;
        }
    }

    void run() { advance(n); }
};

void add_api_lints(const std::vector<symbols::Token>& tokens, std::string_view source,
                   LintResult& result) {
    ApiScan scan(tokens, source, result);
    scan.run();
}

// Table literals with a duplicate field or an index that a list entry already
// fills: the later entry is ignored at runtime.
void add_table_literals(const std::vector<symbols::Token>& tokens, std::string_view source,
                        LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    auto string_value = [&](int idx) -> std::string {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        if (!is_string_token(t)) return {};
        const size_t len = string_literal_length(source, t.start);
        if (len == 0) return {};
        return unquote_string(std::string(source.substr(t.start, len)));
    };
    for (int i = 0; i < n; ++i) {
        if (tokens[i].text != "{") continue;
        int depth = 0;
        int close = -1;
        for (int j = i; j < n; ++j) {
            const std::string& s = tokens[j].text;
            if (s == "{" || s == "(" || s == "[") {
                ++depth;
            } else if (s == "}" || s == ")" || s == "]") {
                --depth;
                if (depth == 0) {
                    close = j;
                    break;
                }
            }
        }
        if (close < 0) continue;
        struct Item {
            int first;
            int last;
        };
        std::vector<Item> items;
        int item_start = i + 1;
        depth = 0;
        for (int j = i + 1; j <= close; ++j) {
            const std::string& s = tokens[j].text;
            if (j == close || (depth == 0 && (s == "," || s == ";"))) {
                if (j > item_start) items.push_back({item_start, j});
                item_start = j + 1;
                continue;
            }
            if (s == "{" || s == "(" || s == "[") ++depth;
            else if (s == "}" || s == ")" || s == "]") --depth;
        }
        if (items.empty()) continue;
        int list_count = 0;
        for (const Item& item : items) {
            const int a = item.first;
            const bool named = tokens[a].ident && a + 1 < item.last && tokens[a + 1].text == "=";
            const bool indexed = tokens[a].text == "[" && a + 3 < item.last &&
                                 tokens[a + 2].text == "]" && tokens[a + 3].text == "=";
            if (!named && !indexed) ++list_count;
        }
        std::unordered_map<std::string, int> names;
        std::unordered_map<long long, int> indices;
        for (const Item& item : items) {
            const int a = item.first;
            if (tokens[a].ident && a + 1 < item.last && tokens[a + 1].text == "=") {
                const std::string& key = tokens[a].text;
                auto it = names.find(key);
                if (it != names.end()) {
                    result.table_literal += 1;
                    add_finding(result, tokens[a].line,
                                "table field '" + key + "' is a duplicate; previously defined at line " +
                                    std::to_string(it->second),
                                LintKind::TableLiteral, tokens[a].column,
                                static_cast<int>(tokens[a].text.size()), key);
                } else {
                    names[key] = tokens[a].line;
                }
                continue;
            }
            if (tokens[a].text == "[" && a + 3 < item.last && tokens[a + 2].text == "]" &&
                tokens[a + 3].text == "=") {
                const int key_idx = a + 1;
                if (is_string_token(tokens[key_idx])) {
                    const std::string key = string_value(key_idx);
                    if (key.empty()) continue;
                    auto it = names.find(key);
                    if (it != names.end()) {
                        result.table_literal += 1;
                        add_finding(result, tokens[key_idx].line,
                                    "table field '" + key +
                                        "' is a duplicate; previously defined at line " +
                                        std::to_string(it->second),
                                    LintKind::TableLiteral, tokens[key_idx].column,
                                    static_cast<int>(tokens[key_idx].text.size()), key);
                    } else {
                        names[key] = tokens[key_idx].line;
                    }
                } else if (!tokens[key_idx].ident && tokens[key_idx].text != "-" &&
                           tokens[key_idx].text != "(" && tokens[key_idx].text != "{") {
                    long long value = 0;
                    bool ok = true;
                    for (char c : tokens[key_idx].text) {
                        if (c < '0' || c > '9') {
                            ok = false;
                            break;
                        }
                        value = value * 10 + (c - '0');
                        if (value > 1000000000LL) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) continue;
                    if (value >= 1 && value <= list_count) {
                        result.table_literal += 1;
                        add_finding(result, tokens[key_idx].line,
                                    "table index " + std::to_string(value) +
                                        " is a duplicate; previously defined as a list entry",
                                    LintKind::TableLiteral, tokens[key_idx].column,
                                    static_cast<int>(tokens[key_idx].text.size()),
                                    tokens[key_idx].text);
                    } else if (value >= 0) {
                        auto it = indices.find(value);
                        if (it != indices.end()) {
                            result.table_literal += 1;
                            add_finding(result, tokens[key_idx].line,
                                        "table index " + std::to_string(value) +
                                            " is a duplicate; previously defined at line " +
                                            std::to_string(it->second),
                                        LintKind::TableLiteral, tokens[key_idx].column,
                                        static_cast<int>(tokens[key_idx].text.size()),
                                        tokens[key_idx].text);
                        } else {
                            indices[value] = tokens[key_idx].line;
                        }
                    }
                }
            }
        }
    }
}

// A local declared without a value and then read without ever being assigned:
// the read sees nil. A call, `...`, table or string call on the right can
// return several values, so those declarations stay quiet.
void add_uninitialized_locals(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    std::unordered_map<std::string, bool> assigned;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member) continue;
        if (i + 1 >= n) continue;
        const std::string& next = tokens[i + 1].text;
        const bool assign = next == "=" || next == "+=" || next == "-=" || next == "*=" ||
                            next == "/=" || next == "%=" || next == "^=" || next == "..=" ||
                            next == "//=";
        if (assign && at_statement_start(tokens, i)) assigned[t.text] = true;
    }
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "local" || t.member) continue;
        if (i + 1 >= n || tokens[i + 1].text == "function") continue;
        struct LocalName {
            std::string name;
            int idx;
        };
        std::vector<LocalName> names;
        int j = i + 1;
        while (j < n) {
            if (!tokens[j].ident) break;
            names.push_back({tokens[j].text, j});
            ++j;
            if (j < n && tokens[j].text == "<") {
                while (j < n && tokens[j].text != ">") ++j;
                if (j < n) ++j;
            }
            if (j < n && tokens[j].text == ":") {
                ++j;
                skip_type_annotation(tokens, j);
            }
            if (j < n && tokens[j].text == ",") {
                ++j;
                continue;
            }
            break;
        }
        if (names.empty()) continue;
        int eq = -1;
        if (j < n && tokens[j].text == "=") eq = j;
        int value_count = 0;
        bool open_ended = false;
        if (eq >= 0) {
            int depth = 0;
            bool value_start = true;
            int prev = eq;
            int last = -1;
            for (int k = eq + 1; k < n; ++k) {
                const symbols::Token& c = tokens[k];
                if (c.depth < t.depth) break;
                if (c.depth == t.depth && depth == 0) {
                    if (c.text == ";") break;
                    if (!value_start && is_value_stop_keyword(c.text)) break;
                    if (!value_start && c.line > tokens[prev].line &&
                        !continues_after(tokens[prev].text) && !continues_before(c.text)) {
                        break;
                    }
                }
                if (value_start) {
                    ++value_count;
                    value_start = false;
                }
                if (c.depth == t.depth && depth == 0 && c.text == ",") value_start = true;
                if (c.text == "(" || c.text == "[" || c.text == "{") ++depth;
                else if (c.text == ")" || c.text == "]" || c.text == "}") {
                    if (depth > 0) --depth;
                }
                last = k;
                prev = k;
            }
            if (last >= 0) {
                const std::string& lt = tokens[last].text;
                if (lt == ")" || lt == "..." || lt == "}") {
                    open_ended = true;
                } else if (is_string_token(tokens[last]) && last > eq + 1 &&
                           (tokens[last - 1].ident || tokens[last - 1].text == ")" ||
                            tokens[last - 1].text == "]")) {
                    open_ended = true;
                }
            }
        }
        for (size_t k = 0; k < names.size(); ++k) {
            const LocalName& ln = names[k];
            if (ln.name.empty() || ln.name[0] == '_') continue;
            if (open_ended) continue;
            if (static_cast<int>(k) < value_count) continue;
            if (assigned.count(ln.name)) continue;
            for (int r = 0; r < n; ++r) {
                const symbols::Token& u = tokens[r];
                if (u.text != ln.name || u.member) continue;
                if (r == ln.idx) continue;
                if (underscore_is_write(tokens, r)) continue;
                result.uninitialized += 1;
                add_finding(result, u.line,
                            "variable '" + ln.name + "' defined at line " +
                                std::to_string(t.line) +
                                " is never initialized or assigned; initialize with 'nil' to silence",
                            LintKind::UninitializedLocal, u.column,
                            static_cast<int>(u.text.size()), ln.name);
                break;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 0.119.0 lints: the rest of the Luau list that needs no type checker.

bool is_number_token(const symbols::Token& t) {
    if (t.ident || is_string_token(t) || t.text.empty()) return false;
    const char c = t.text[0];
    return (c >= '0' && c <= '9') || (c == '.' && t.text.size() > 1);
}

bool is_compound_assign(const std::string& s) {
    return s == "+=" || s == "-=" || s == "*=" || s == "/=" || s == "%=" || s == "^=" ||
           s == "..=" || s == "//=";
}

bool is_luau_keyword(const std::string& s) {
    static const char* const kWords[] = {
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto",
        "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until",
        "while", "continue", "export"};
    for (const char* w : kWords) {
        if (s == w) return true;
    }
    return false;
}

bool is_table_field_key(const std::vector<symbols::Token>& tokens, int i) {
    if (i <= 0 || i + 1 >= static_cast<int>(tokens.size())) return false;
    if (tokens[i + 1].text != "=") return false;
    const std::string& prev = tokens[i - 1].text;
    return prev == "{" || prev == "," || prev == ";";
}

// Skips a type expression starting at `i` and returns the index of the first
// token after it. Stops at statement boundaries, operators and closers.
int skip_type_expr(const std::vector<symbols::Token>& tokens, int i) {
    const int n = static_cast<int>(tokens.size());
    int nest = 0;
    int angle = 0;
    while (i < n) {
        const symbols::Token& t = tokens[i];
        const std::string& s = t.text;
        if (s == "(" || s == "{" || s == "[") {
            ++nest;
            ++i;
            continue;
        }
        if (s == ")" || s == "}" || s == "]") {
            if (nest == 0) break;
            --nest;
            ++i;
            continue;
        }
        if (s == "<") {
            ++angle;
            ++i;
            continue;
        }
        if (s == ">") {
            if (angle == 0) break;
            --angle;
            ++i;
            continue;
        }
        if (nest == 0 && angle == 0) {
            if (s == "," || s == ";" || s == "=" || s == "in" || s == "then" || s == "do" ||
                s == "and" || s == "or" || s == "==" || s == "~=" || s == "<=" || s == ">=" ||
                s == "+" || s == "-" || s == "*" || s == "/" || s == "//" || s == "%" ||
                s == "^" || s == ".." || s == "end" || s == "else" || s == "elseif" ||
                s == "until" || s == "return" || s == "local" || s == "if" || s == "for" ||
                s == "while" || s == "repeat" || s == "function" || s == "break" ||
                s == "continue") {
                break;
            }
            if (i > 0 && t.line > tokens[i - 1].line) {
                if (s != "|" && s != "&" && s != "->" && s != "?" && s != "." && s != ":") break;
            }
        }
        ++i;
    }
    return i;
}

// Marks every token that is part of a type annotation or a type alias, so
// UnknownGlobal never treats a type name as a global read.
std::vector<bool> mark_type_tokens(const std::vector<symbols::Token>& tokens) {
    const int n = static_cast<int>(tokens.size());
    std::vector<bool> type(static_cast<size_t>(n), false);
    auto mark_range = [&](int from, int to) {
        for (int k = from; k < to && k < n; ++k) type[static_cast<size_t>(k)] = true;
    };
    auto skip_generics = [&](int& i) {
        if (i >= n || tokens[i].text != "<") return;
        const int start = i;
        int angle = 0;
        while (i < n) {
            if (tokens[i].text == "<") {
                ++angle;
            } else if (tokens[i].text == ">") {
                --angle;
                ++i;
                if (angle <= 0) break;
                continue;
            } else if (tokens[i].text == ">>") {
                angle -= 2;
                ++i;
                if (angle <= 0) break;
                continue;
            }
            ++i;
        }
        mark_range(start, i);
    };
    auto skip_params = [&](int open) {
        if (open >= n || tokens[open].text != "(") return;
        int i = open + 1;
        while (i < n && tokens[i].text != ")") {
            if (tokens[i].text == ",") {
                ++i;
                continue;
            }
            if (tokens[i].text == "...") {
                ++i;
                if (i < n && tokens[i].text == ":") {
                    ++i;
                    const int end = skip_type_expr(tokens, i);
                    mark_range(i, end);
                    i = end;
                }
                continue;
            }
            if (tokens[i].ident) {
                ++i;
                if (i < n && tokens[i].text == ":") {
                    ++i;
                    const int end = skip_type_expr(tokens, i);
                    mark_range(i, end);
                    i = end;
                }
                continue;
            }
            ++i;
        }
    };
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.member) continue;
        if (t.text == "export") {
            type[static_cast<size_t>(i)] = true;
            continue;
        }
        if (t.text == "type" && i + 2 < n && tokens[i + 1].ident && !tokens[i + 1].member &&
            (tokens[i + 2].text == "=" || tokens[i + 2].text == "<")) {
            int j = i;
            int nest = 0;
            while (j < n) {
                const std::string& s = tokens[j].text;
                if (s == "{" || s == "(" || s == "[") {
                    ++nest;
                } else if (s == "}" || s == ")" || s == "]") {
                    if (nest > 0) --nest;
                }
                if (nest == 0 && j > i && tokens[j].line > tokens[j - 1].line) {
                    if (s != "|" && s != "&" && s != "->" && s != "?" && s != "." && s != ":") break;
                }
                ++j;
            }
            mark_range(i, j);
            i = j - 1;
            continue;
        }
        if (t.text == "local") {
            int j = i + 1;
            if (j < n && tokens[j].text == "function") {
                ++j;
                if (j < n && tokens[j].ident) ++j;
                skip_generics(j);
                if (j < n && tokens[j].text == "(") {
                    skip_params(j);
                    int k = j;
                    while (k < n && tokens[k].text != ")") ++k;
                    j = k + 1;
                }
                if (j < n && tokens[j].text == ":") {
                    ++j;
                    const int end = skip_type_expr(tokens, j);
                    mark_range(j, end);
                    j = end;
                }
                i = j - 1;
                continue;
            }
            while (j < n && tokens[j].ident) {
                ++j;
                if (j < n && tokens[j].text == "<") skip_generics(j);
                if (j < n && tokens[j].text == ":") {
                    ++j;
                    const int end = skip_type_expr(tokens, j);
                    mark_range(j, end);
                    j = end;
                }
                if (j < n && tokens[j].text == ",") {
                    ++j;
                    continue;
                }
                break;
            }
            i = j - 1;
            continue;
        }
        if (t.text == "function") {
            int j = i + 1;
            if (j < n && tokens[j].ident) {
                ++j;
                while (j + 1 < n && (tokens[j].text == "." || tokens[j].text == ":") &&
                       tokens[j + 1].ident) {
                    j += 2;
                }
            }
            skip_generics(j);
            if (j < n && tokens[j].text == "(") {
                skip_params(j);
                int k = j;
                while (k < n && tokens[k].text != ")") ++k;
                j = k + 1;
            }
            if (j < n && tokens[j].text == ":") {
                ++j;
                const int end = skip_type_expr(tokens, j);
                mark_range(j, end);
                j = end;
            }
            i = j - 1;
            continue;
        }
        if (t.text == "for") {
            int j = i + 1;
            while (j < n && tokens[j].ident) {
                ++j;
                if (j < n && tokens[j].text == ":") {
                    ++j;
                    const int end = skip_type_expr(tokens, j);
                    mark_range(j, end);
                    j = end;
                }
                if (j < n && tokens[j].text == ",") {
                    ++j;
                    continue;
                }
                break;
            }
            i = j - 1;
            continue;
        }
        if (t.text == "::") {
            const int end = skip_type_expr(tokens, i + 1);
            mark_range(i + 1, end);
            i = end - 1;
            continue;
        }
    }
    return type;
}

// UnknownGlobal (1): a global read that is not a builtin and is never assigned
// or defined in the script. Scripts that inject globals with setfenv or
// getfenv stay quiet.
void add_unknown_globals(const std::vector<symbols::Token>& tokens, const TokenInfo& info,
                         LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    std::unordered_map<std::string, bool> locals;
    for (const Decl& d : collect_declarations(tokens, info.fn_level)) locals[d.name] = true;
    locals["self"] = true;
    locals["_"] = true;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.member && t.ident && (t.text == "setfenv" || t.text == "getfenv")) return;
    }
    const std::vector<bool> type_tokens = mark_type_tokens(tokens);
    std::unordered_map<std::string, bool> assigned;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member || type_tokens[static_cast<size_t>(i)]) continue;
        if (is_luau_keyword(t.text)) continue;
        if (i > 0 && tokens[i - 1].text == "function" && !tokens[i - 1].member &&
            at_statement_start(tokens, i - 1)) {
            if (i + 1 < n && (tokens[i + 1].text == "." || tokens[i + 1].text == ":")) continue;
            assigned[t.text] = true;
            continue;
        }
        if (i + 1 < n) {
            const std::string& next = tokens[i + 1].text;
            if ((next == "=" || is_compound_assign(next)) && at_statement_start(tokens, i)) {
                assigned[t.text] = true;
            }
        }
    }
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member || type_tokens[static_cast<size_t>(i)]) continue;
        if (!at_statement_start(tokens, i)) continue;
        std::vector<std::string> names;
        int j = i;
        while (j < n && tokens[j].ident && !tokens[j].member) {
            names.push_back(tokens[j].text);
            int k = j + 1;
            int depth = 0;
            while (k < n) {
                const std::string& s = tokens[k].text;
                if (s == "(" || s == "{" || s == "[") {
                    ++depth;
                } else if (s == ")" || s == "}" || s == "]") {
                    if (depth == 0) break;
                    --depth;
                } else if (depth == 0 && (s == "," || s == "=" || is_compound_assign(s))) {
                    break;
                }
                ++k;
            }
            if (k < n && tokens[k].text == ",") {
                j = k + 1;
                continue;
            }
            if (k < n && (tokens[k].text == "=" || is_compound_assign(tokens[k].text))) {
                for (const std::string& name : names) assigned[name] = true;
            }
            break;
        }
    }
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident || t.member || type_tokens[static_cast<size_t>(i)]) continue;
        if (is_luau_keyword(t.text)) continue;
        if (locals.count(t.text) || assigned.count(t.text) || is_builtin_global(t.text)) continue;
        if (is_table_field_key(tokens, i)) continue;
        result.unknown_global += 1;
        add_finding(result, t.line, "unknown global '" + t.text + "'; consider assigning to it first",
                    LintKind::UnknownGlobal, t.column, static_cast<int>(t.text.size()), t.text);
    }
}

bool same_line_statement_end(const symbols::Token& t) {
    if (t.ident) return t.text != "type" && t.text != "export";
    if (is_number_token(t) || is_string_token(t)) return true;
    const std::string& s = t.text;
    return s == ")" || s == "]" || s == "}" || s == "end" || s == "break" || s == "continue" ||
           s == "..." || s == "true" || s == "false" || s == "nil";
}

bool same_line_statement_start(const std::vector<symbols::Token>& tokens, int i) {
    const int n = static_cast<int>(tokens.size());
    const symbols::Token& t = tokens[i];
    if (t.ident) {
        if (t.text == "type" && i + 1 < n && tokens[i + 1].ident) return true;
        if (t.text == "export" && i + 1 < n && tokens[i + 1].text == "type") return true;
        if (i + 1 >= n) return false;
        const symbols::Token& next = tokens[i + 1];
        if (next.text == "(" || next.text == "=" || next.text == "." || next.text == ":" ||
            next.text == "," || next.text == "[" || next.text == "{" ||
            is_string_token(next) || is_compound_assign(next.text)) {
            return true;
        }
        return false;
    }
    const std::string& s = t.text;
    return s == "local" || s == "if" || s == "for" || s == "while" || s == "repeat" ||
           s == "return" || s == "break" || s == "continue" || s == "function";
}

bool is_function_header_close(const std::vector<symbols::Token>& tokens, int i) {
    if (tokens[i].text != ")") return false;
    int depth = 0;
    for (int j = i; j >= 0; --j) {
        if (tokens[j].text == ")") {
            ++depth;
        } else if (tokens[j].text == "(") {
            --depth;
            if (depth == 0) {
                int k = j - 1;
                if (k >= 0 && tokens[k].ident) {
                    while (k >= 2 && (tokens[k - 1].text == "." || tokens[k - 1].text == ":") &&
                           tokens[k - 2].ident) {
                        k -= 2;
                    }
                    return k >= 1 && tokens[k - 1].text == "function";
                }
                return k >= 0 && tokens[k].text == "function";
            }
        }
    }
    return false;
}

// SameLineStatement (5): a second statement on the same line without a
// semi-colon after the first one. One finding per line.
void add_same_line_statements(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    int last_flagged_line = -1;
    for (int i = 0; i + 1 < n; ++i) {
        const symbols::Token& prev = tokens[i];
        const symbols::Token& next = tokens[i + 1];
        if (next.line != prev.line) continue;
        if (prev.text == ")" && is_function_header_close(tokens, i)) continue;
        if (!same_line_statement_end(prev)) continue;
        if (!same_line_statement_start(tokens, i + 1)) continue;
        if (next.line == last_flagged_line) continue;
        last_flagged_line = next.line;
        result.same_line_statement += 1;
        add_finding(result, next.line,
                    "a new statement is on the same line; add a semi-colon on the previous statement to silence",
                    LintKind::SameLineStatement, next.column, static_cast<int>(next.text.size()),
                    next.text);
    }
}

bool multiline_continues_after(const std::string& s) {
    static const char* const kList[] = {",", "=", "+", "-", "*", "/", "%", "^", "..", "and", "or",
                                        "not", "(", "{", "[", "==", "~=", "<=", ">=", "//", "<<",
                                        ">>", "+=", "-=", "*=", "/=", "%=", "^=", "..=", "//=", "#"};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

// MultiLineStatement (6): a statement that continues on a later line at or
// left of the column where the statement started. Table literals stay quiet,
// like the Luau linter.
void add_multiline_statements(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    if (n == 0) return;
    std::vector<int> table_depth(static_cast<size_t>(n), 0);
    int tables = 0;
    for (int i = 0; i < n; ++i) {
        table_depth[static_cast<size_t>(i)] = tables;
        const std::string& s = tokens[i].text;
        if (s == "{") {
            ++tables;
        } else if (s == "}" && tables > 0) {
            --tables;
        }
    }
    int stmt_col = tokens[0].column;
    bool flagged = false;
    int prev_code = 0;
    for (int i = 1; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.line == tokens[prev_code].line) {
            prev_code = i;
            continue;
        }
        const std::string& prev = tokens[prev_code].text;
        const std::string& cur = t.text;
        const bool closer = cur == ")" || cur == "}" || cur == "]" || cur == "{" || cur == "end" ||
                            cur == "until" || cur == "else" || cur == "elseif" || cur == "then" ||
                            cur == "do";
        const bool starts_with_op = cur == "and" || cur == "or" || cur == "," || cur == "." ||
                                    cur == ":" || cur == ")" || cur == "}" || cur == "]" ||
                                    cur == "then" || cur == "do" || cur == "else" ||
                                    cur == "elseif" || cur == "until" || cur == "==" ||
                                    cur == "~=" || cur == "<=" || cur == ">=" || cur == "+" ||
                                    cur == "-" || cur == "*" || cur == "/" || cur == "//" ||
                                    cur == "%" || cur == "^" || cur == ".." || cur == "|" ||
                                    cur == "&" || cur == "?" || cur == "::" || cur == "->";
        if (!multiline_continues_after(prev)) {
            if (!closer && !starts_with_op) {
                stmt_col = t.column;
                flagged = false;
            }
            prev_code = i;
            continue;
        }
        if (!flagged && !closer && !starts_with_op && table_depth[static_cast<size_t>(i)] == 0 &&
            t.column <= stmt_col) {
            flagged = true;
            result.multiline_statement += 1;
            add_finding(result, t.line, "statement spans multiple lines; use indentation to silence",
                        LintKind::MultiLineStatement, t.column, static_cast<int>(t.text.size()),
                        t.text);
        }
        prev_code = i;
    }
}

// Block structure per token: which block owns each token and the matching
// closer of every opener.
struct Blocks {
    std::vector<int> owner;
    std::vector<int> close_of;
    std::vector<int> open_of;
    std::vector<int> kind;
    std::vector<int> parent;
    std::vector<int> open_token;
    std::vector<int> close_token;
};

Blocks compute_blocks(const std::vector<symbols::Token>& tokens) {
    const int n = static_cast<int>(tokens.size());
    Blocks b;
    b.owner.assign(static_cast<size_t>(n), -1);
    b.close_of.assign(static_cast<size_t>(n), -1);
    b.open_of.assign(static_cast<size_t>(n), -1);
    struct Open {
        int id;
        int kind;
        int open;
        int parent;
    };
    std::vector<Open> stack;
    auto current = [&]() { return stack.empty() ? -1 : stack.back().id; };
    auto push_block = [&](int kind, int open_idx, int parent) {
        const int id = static_cast<int>(b.kind.size());
        b.kind.push_back(kind);
        b.parent.push_back(parent);
        b.open_token.push_back(open_idx);
        b.close_token.push_back(-1);
        stack.push_back({id, kind, open_idx, parent});
        return id;
    };
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        const int next_depth = i + 1 < n ? tokens[i + 1].depth : t.depth;
        if (t.text == "function") {
            b.owner[static_cast<size_t>(i)] = current();
            push_block('f', i, current());
            continue;
        }
        if (t.text == "if") {
            b.owner[static_cast<size_t>(i)] = current();
            if (next_depth > t.depth) push_block('i', i, current());
            continue;
        }
        if (t.text == "for" || t.text == "while") {
            b.owner[static_cast<size_t>(i)] = current();
            push_block('l', i, current());
            continue;
        }
        if (t.text == "do") {
            b.owner[static_cast<size_t>(i)] = current();
            if (next_depth > t.depth) push_block('d', i, current());
            continue;
        }
        if (t.text == "repeat") {
            b.owner[static_cast<size_t>(i)] = current();
            push_block('r', i, current());
            continue;
        }
        if (t.text == "elseif" || t.text == "else") {
            if (!stack.empty() && (stack.back().kind == 'i' || stack.back().kind == 'b')) {
                const int id = stack.back().id;
                b.close_token[static_cast<size_t>(id)] = i;
                b.close_of[static_cast<size_t>(b.open_token[static_cast<size_t>(id)])] = i;
                b.open_of[static_cast<size_t>(i)] = b.open_token[static_cast<size_t>(id)];
                stack.pop_back();
            }
            b.owner[static_cast<size_t>(i)] = current();
            push_block('b', i, current());
            continue;
        }
        if (t.text == "end" || t.text == "until") {
            if (!stack.empty()) {
                const Open top = stack.back();
                stack.pop_back();
                b.close_token[static_cast<size_t>(top.id)] = i;
                b.close_of[static_cast<size_t>(top.open)] = i;
                b.open_of[static_cast<size_t>(i)] = top.open;
                b.owner[static_cast<size_t>(i)] = current();
            } else {
                b.owner[static_cast<size_t>(i)] = current();
            }
            continue;
        }
        b.owner[static_cast<size_t>(i)] = current();
    }
    return b;
}

// DuplicateFunction (21): two functions with the same name in the same block.
void add_duplicate_functions(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    const Blocks blocks = compute_blocks(tokens);
    std::unordered_map<int, std::unordered_map<std::string, int>> seen;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (t.text != "function" || t.member) continue;
        const bool local_fn = i > 0 && tokens[i - 1].text == "local" && !tokens[i - 1].member;
        if (!local_fn && !at_statement_start(tokens, i)) continue;
        int name_idx = -1;
        std::string name;
        if (i + 1 < n && tokens[i + 1].ident) {
            name_idx = i + 1;
            name = tokens[i + 1].text;
            int k = i + 2;
            while (k + 1 < n && (tokens[k].text == "." || tokens[k].text == ":") &&
                   tokens[k + 1].ident) {
                name += "." + tokens[k + 1].text;
                k += 2;
            }
        }
        if (name.empty() || name_idx < 0) continue;
        const int block = blocks.owner[static_cast<size_t>(local_fn ? i - 1 : i)];
        auto& defs = seen[block];
        auto it = defs.find(name);
        if (it == defs.end()) {
            defs[name] = tokens[static_cast<size_t>(name_idx)].line;
            continue;
        }
        const symbols::Token& nt = tokens[static_cast<size_t>(name_idx)];
        result.duplicate_function += 1;
        add_finding(result, nt.line,
                    "duplicate function definition: '" + name + "' also defined on line " +
                        std::to_string(it->second),
                    LintKind::DuplicateFunction, nt.column, static_cast<int>(nt.text.size()), name);
    }
}

int edit_distance(const std::string& a, const std::string& b) {
    const int na = static_cast<int>(a.size());
    const int nb = static_cast<int>(b.size());
    std::vector<int> prev(static_cast<size_t>(nb + 1), 0);
    std::vector<int> cur(static_cast<size_t>(nb + 1), 0);
    for (int j = 0; j <= nb; ++j) prev[static_cast<size_t>(j)] = j;
    for (int i = 1; i <= na; ++i) {
        cur[0] = i;
        for (int j = 1; j <= nb; ++j) {
            const int cost = a[static_cast<size_t>(i - 1)] == b[static_cast<size_t>(j - 1)] ? 0 : 1;
            int best = prev[static_cast<size_t>(j)] + 1;
            if (cur[static_cast<size_t>(j - 1)] + 1 < best) best = cur[static_cast<size_t>(j - 1)] + 1;
            if (prev[static_cast<size_t>(j - 1)] + cost < best) best = prev[static_cast<size_t>(j - 1)] + cost;
            cur[static_cast<size_t>(j)] = best;
        }
        prev.swap(cur);
    }
    return prev[static_cast<size_t>(nb)];
}

const char* fuzzy_lint_name(const std::string& word, const char* const* names, size_t count) {
    int best = 4;
    const char* match = nullptr;
    for (size_t i = 0; i < count; ++i) {
        const int d = edit_distance(word, names[i]);
        if (d <= best) {
            best = d;
            match = names[i];
        }
    }
    return match;
}

// CommentDirective (26): checks `--!` comments: unknown directives, unknown
// nolint rule names, a second type mode, bad optimize levels and directives
// placed after code.
void add_comment_directives(std::string_view source, LintResult& result) {
    static const char* const kLintNames[] = {
        "UnknownGlobal", "DeprecatedGlobal", "GlobalUsedAsLocal", "LocalShadow",
        "SameLineStatement", "MultiLineStatement", "LocalUnused", "FunctionUnused",
        "ImportUnused", "BuiltinGlobalWrite", "PlaceholderRead", "UnreachableCode",
        "UnknownType", "ForRange", "UnbalancedAssignment", "ImplicitReturn", "DuplicateLocal",
        "FormatString", "TableLiteral", "UninitializedLocal", "DuplicateFunction",
        "DeprecatedApi", "TableOperations", "DuplicateCondition", "MisleadingAndOr",
        "CommentDirective", "IntegerParsing", "ComparisonPrecedence", "RedundantNativeAttribute",
        "UnknownMember", "UnknownEnum", "DotMethodCall", "ReadOnlyWrite"};
    static const char* const kDirectives[] = {"nolint", "nocheck", "nonstrict", "strict",
                                              "optimize", "native"};
    const size_t n = source.size();
    bool seen_code = false;
    bool seen_mode = false;
    size_t i = 0;
    int line = 1;
    size_t line_start = 0;
    auto advance = [&](size_t from, size_t to) {
        for (size_t k = from; k < to && k < n; ++k) {
            if (source[k] == '\n') {
                ++line;
                line_start = k + 1;
            }
        }
    };
    while (i < n) {
        const char c = source[i];
        if (c == '\n') {
            ++line;
            line_start = i + 1;
            ++i;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            ++i;
            continue;
        }
        if (c == '-' && i + 1 < n && source[i + 1] == '-') {
            size_t j = i + 2;
            if (j < n && source[j] == '[') {
                size_t eq = 0;
                size_t p = j + 1;
                while (p < n && source[p] == '=') {
                    ++eq;
                    ++p;
                }
                if (p < n && source[p] == '[') {
                    size_t end = p + 1;
                    while (end < n && !long_bracket_at(source, end, eq, ']')) ++end;
                    end = end < n ? end + eq + 2 : n;
                    advance(i, end);
                    i = end;
                    continue;
                }
            }
            const size_t start = i;
            size_t end = i + 2;
            while (end < n && source[end] != '\n') ++end;
            const bool hot = end > i + 2 && source[i + 2] == '!';
            if (hot) {
                std::string content(source.substr(i + 3, end - (i + 3)));
                if (!content.empty() && content.back() == '\r') content.pop_back();
                const int col = static_cast<int>(start - line_start);
                const int length = static_cast<int>(end - start);
                if (!content.empty() && content[0] != ' ' && content[0] != '\t') {
                    const size_t space = content.find_first_of(" \t");
                    const std::string first = content.substr(0, space);
                    if (!seen_code) {
                        const std::string rest =
                            space == std::string::npos ? std::string() : content.substr(space + 1);
                        const size_t rest_start = rest.find_first_not_of(" \t");
                        const std::string arg =
                            rest_start == std::string::npos ? std::string() : rest.substr(rest_start);
                        auto flag = [&](const std::string& message) {
                            result.comment_directive += 1;
                            add_finding(result, line, message, LintKind::CommentDirective, col,
                                        length, first);
                        };
                        if (first == "nolint") {
                            if (!arg.empty()) {
                                bool known = false;
                                for (const char* name : kLintNames) {
                                    if (arg == name) {
                                        known = true;
                                        break;
                                    }
                                }
                                if (!known) {
                                    const char* hint = fuzzy_lint_name(
                                        arg, kLintNames, sizeof(kLintNames) / sizeof(kLintNames[0]));
                                    if (hint) {
                                        flag("nolint directive refers to unknown lint rule '" + arg +
                                             "'; did you mean '" + hint + "'?");
                                    } else {
                                        flag("nolint directive refers to unknown lint rule '" + arg + "'");
                                    }
                                }
                            }
                        } else if (first == "nocheck" || first == "nonstrict" || first == "strict") {
                            if (space != std::string::npos) {
                                flag("comment directive with the type checking mode has extra symbols at the end of the line");
                            } else if (seen_mode) {
                                flag("comment directive with the type checking mode has already been used");
                            } else {
                                seen_mode = true;
                            }
                        } else if (first == "optimize") {
                            if (arg.empty()) {
                                flag("optimize directive requires an optimization level");
                            } else if (arg != "0" && arg != "1" && arg != "2") {
                                flag("optimize directive uses unknown optimization level '" + arg +
                                     "', 0..2 expected");
                            }
                        } else if (first == "native") {
                            if (space != std::string::npos) {
                                flag("native directive has extra symbols at the end of the line");
                            }
                        } else {
                            const char* hint = fuzzy_lint_name(
                                first, kDirectives, sizeof(kDirectives) / sizeof(kDirectives[0]));
                            if (hint) {
                                flag("unknown comment directive '" + first + "'; did you mean '" +
                                     hint + "'?");
                            } else {
                                flag("unknown comment directive '" + first + "'");
                            }
                        }
                    } else {
                        result.comment_directive += 1;
                        add_finding(result, line,
                                    "comment directive is ignored because it is placed after the first non-comment token",
                                    LintKind::CommentDirective, col, length, first);
                    }
                }
            }
            advance(i, end);
            i = end;
            continue;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && source[j] != '\n') {
                if (source[j] == '\\' && j + 1 < n) {
                    j += 2;
                    continue;
                }
                if (source[j] == c) {
                    ++j;
                    break;
                }
                ++j;
            }
            advance(i, j);
            i = j;
            continue;
        }
        if (c == '[') {
            size_t eq = 0;
            size_t p = i + 1;
            while (p < n && source[p] == '=') {
                ++eq;
                ++p;
            }
            if (p < n && source[p] == '[') {
                size_t end = p + 1;
                while (end < n && !long_bracket_at(source, end, eq, ']')) ++end;
                end = end < n ? end + eq + 2 : n;
                advance(i, end);
                i = end;
                continue;
            }
        }
        seen_code = true;
        ++i;
    }
}

// Decimal integer exactness: strips factors of two and checks the odd part
// fits in 53 bits.
struct BigInt {
    std::vector<uint32_t> limbs; // base 1e9, little endian
};

BigInt big_from_digits(const std::string& digits) {
    BigInt out;
    out.limbs.push_back(0);
    for (char c : digits) {
        uint64_t carry = static_cast<uint64_t>(c - '0');
        for (uint32_t& limb : out.limbs) {
            const uint64_t v = static_cast<uint64_t>(limb) * 10 + carry;
            limb = static_cast<uint32_t>(v % 1000000000ull);
            carry = v / 1000000000ull;
        }
        if (carry > 0) out.limbs.push_back(static_cast<uint32_t>(carry));
    }
    while (out.limbs.size() > 1 && out.limbs.back() == 0) out.limbs.pop_back();
    return out;
}

bool big_is_zero(const BigInt& v) {
    return v.limbs.size() == 1 && v.limbs[0] == 0;
}

bool big_ge_pow53(const BigInt& v) {
    // 2^53 = 9007199254740992 -> limbs [740992, 9007199]
    static const uint32_t kHigh = 9007199;
    static const uint32_t kLow = 740992;
    if (v.limbs.size() > 2) return true;
    if (v.limbs.size() < 2) return false;
    if (v.limbs[1] != kHigh) return v.limbs[1] > kHigh;
    return v.limbs[0] >= kLow;
}

bool big_is_even(const BigInt& v) {
    return !v.limbs.empty() && (v.limbs[0] % 2 == 0);
}

void big_halve(BigInt& v) {
    uint64_t carry = 0;
    for (size_t k = v.limbs.size(); k > 0; --k) {
        const uint64_t cur = carry * 1000000000ull + v.limbs[k - 1];
        v.limbs[k - 1] = static_cast<uint32_t>(cur / 2);
        carry = cur % 2;
    }
    while (v.limbs.size() > 1 && v.limbs.back() == 0) v.limbs.pop_back();
}

bool decimal_integer_is_exact(const std::string& digits) {
    BigInt v = big_from_digits(digits);
    if (big_is_zero(v)) return true;
    if (!big_ge_pow53(v)) return true;
    while (big_is_even(v)) big_halve(v);
    return !big_ge_pow53(v);
}

bool uint64_is_exact(uint64_t v) {
    if (v < (1ull << 53)) return true;
    while ((v & 1ull) == 0) v >>= 1;
    return v < (1ull << 53);
}

// IntegerParsing (27): hex and binary literals past 2^64, and integer literals
// that lose precision when parsed as a double.
void add_integer_parsing(const std::vector<symbols::Token>& tokens, LintResult& result) {
    for (const symbols::Token& t : tokens) {
        if (!is_number_token(t)) continue;
        const std::string& s = t.text;
        if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            uint64_t value = 0;
            bool overflow = false;
            int digits = 0;
            for (size_t k = 2; k < s.size(); ++k) {
                const char c = s[k];
                int d = -1;
                if (c >= '0' && c <= '9') d = c - '0';
                else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
                else {
                    overflow = false;
                    digits = -1;
                    break;
                }
                if (digits == 0 && d == 0) continue;
                ++digits;
                if (digits > 16) {
                    overflow = true;
                    break;
                }
                value = (value << 4) | static_cast<uint64_t>(d);
            }
            if (digits < 0) continue;
            if (overflow) {
                result.integer_parsing += 1;
                add_finding(result, t.line,
                            "hexadecimal number literal exceeded available precision and was truncated to 2^64",
                            LintKind::IntegerParsing, t.column, static_cast<int>(s.size()), s);
            } else if (!uint64_is_exact(value)) {
                result.integer_parsing += 1;
                add_finding(result, t.line,
                            "number literal exceeded available precision and was truncated to closest representable number",
                            LintKind::IntegerParsing, t.column, static_cast<int>(s.size()), s);
            }
            continue;
        }
        if (s.size() > 2 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
            uint64_t value = 0;
            bool overflow = false;
            int digits = 0;
            for (size_t k = 2; k < s.size(); ++k) {
                const char c = s[k];
                if (c != '0' && c != '1') {
                    digits = -1;
                    break;
                }
                if (digits == 0 && c == '0') continue;
                ++digits;
                if (digits > 64) {
                    overflow = true;
                    break;
                }
                value = (value << 1) | static_cast<uint64_t>(c - '0');
            }
            if (digits < 0) continue;
            if (overflow) {
                result.integer_parsing += 1;
                add_finding(result, t.line,
                            "binary number literal exceeded available precision and was truncated to 2^64",
                            LintKind::IntegerParsing, t.column, static_cast<int>(s.size()), s);
            } else if (!uint64_is_exact(value)) {
                result.integer_parsing += 1;
                add_finding(result, t.line,
                            "number literal exceeded available precision and was truncated to closest representable number",
                            LintKind::IntegerParsing, t.column, static_cast<int>(s.size()), s);
            }
            continue;
        }
        bool integer = !s.empty();
        for (char c : s) {
            if (c < '0' || c > '9') {
                integer = false;
                break;
            }
        }
        if (!integer) continue;
        if (!decimal_integer_is_exact(s)) {
            result.integer_parsing += 1;
            add_finding(result, t.line,
                        "number literal exceeded available precision and was truncated to closest representable number",
                        LintKind::IntegerParsing, t.column, static_cast<int>(s.size()), s);
        }
    }
}

// ImplicitReturn (16): a function with an explicit value return that can also
// fall off the end without returning anything.

struct StmtRange {
    int kind = 0; // 1 simple, 2 return, 3 break, 4 if, 5 loop, 6 do, 7 repeat, 8 function
    int open = -1;
    int close = -1;
    int end_line = 0;
};

int find_block_word(const std::vector<symbols::Token>& tokens, const Blocks& blocks, int block_id,
                    const char* word, int from, int to) {
    for (int i = from; i < to; ++i) {
        if (blocks.owner[static_cast<size_t>(i)] == block_id && tokens[i].text == word) return i;
    }
    return -1;
}

int block_body_start(const std::vector<symbols::Token>& tokens, const Blocks& blocks, int block_id) {
    const int open = blocks.open_token[static_cast<size_t>(block_id)];
    const int close = blocks.close_token[static_cast<size_t>(block_id)];
    if (open < 0 || close < 0) return -1;
    const char kind = static_cast<char>(blocks.kind[static_cast<size_t>(block_id)]);
    if (kind == 'f') {
        int j = open + 1;
        if (j < close && tokens[j].ident) {
            ++j;
            while (j + 1 < close && (tokens[j].text == "." || tokens[j].text == ":") &&
                   tokens[j + 1].ident) {
                j += 2;
            }
        }
        if (j < close && tokens[j].text == "<") {
            int angle = 0;
            while (j < close) {
                if (tokens[j].text == "<") {
                    ++angle;
                } else if (tokens[j].text == ">") {
                    --angle;
                    ++j;
                    if (angle <= 0) break;
                    continue;
                } else if (tokens[j].text == ">>") {
                    angle -= 2;
                    ++j;
                    if (angle <= 0) break;
                    continue;
                }
                ++j;
            }
        }
        if (j < close && tokens[j].text == "(") {
            int depth = 0;
            while (j < close) {
                if (tokens[j].text == "(") {
                    ++depth;
                } else if (tokens[j].text == ")") {
                    --depth;
                    ++j;
                    if (depth <= 0) break;
                    continue;
                }
                ++j;
            }
        }
        if (j < close && tokens[j].text == ":") {
            ++j;
            j = skip_type_expr(tokens, j);
        }
        return j;
    }
    if (kind == 'i' || kind == 'b') {
        if (tokens[open].text == "else") return open + 1;
        const int then_idx = find_block_word(tokens, blocks, block_id, "then", open + 1, close);
        return then_idx >= 0 ? then_idx + 1 : open + 1;
    }
    if (kind == 'l') {
        const int do_idx = find_block_word(tokens, blocks, block_id, "do", open + 1, close);
        return do_idx >= 0 ? do_idx + 1 : open + 1;
    }
    return open + 1;
}

bool stmt_continues(const std::vector<symbols::Token>& tokens, int prev, int next) {
    if (multiline_continues_after(tokens[static_cast<size_t>(prev)].text)) return true;
    const std::string& s = tokens[static_cast<size_t>(next)].text;
    return s == "and" || s == "or" || s == "," || s == "." || s == ":" || s == ")" || s == "}" ||
           s == "]" || s == "then" || s == "do" || s == "else" || s == "elseif" || s == "until" ||
           s == "==" || s == "~=" || s == "<=" || s == ">=" || s == "+" || s == "-" || s == "*" ||
           s == "/" || s == "//" || s == "%" || s == "^" || s == ".." || s == "|" || s == "&" ||
           s == "?" || s == "::" || s == "->";
}

int simple_statement_end(const std::vector<symbols::Token>& tokens, const Blocks& blocks, int start,
                         int limit) {
    int j = start;
    int nest = 0;
    auto update_nest = [&](const std::string& s) {
        if (s == "(" || s == "{" || s == "[") {
            ++nest;
        } else if (s == ")" || s == "}" || s == "]") {
            if (nest > 0) --nest;
        }
    };
    update_nest(tokens[static_cast<size_t>(j)].text);
    while (j + 1 < limit) {
        const symbols::Token& next = tokens[static_cast<size_t>(j + 1)];
        if (next.text == "function" && !next.member) {
            const int close = blocks.close_of[static_cast<size_t>(j + 1)];
            if (close > j + 1 && close < limit) {
                j = close;
                continue;
            }
        }
        if (next.text == ";") break;
        if (next.line == tokens[static_cast<size_t>(j)].line || nest > 0) {
            update_nest(next.text);
            ++j;
            continue;
        }
        if (stmt_continues(tokens, j, j + 1)) {
            update_nest(next.text);
            ++j;
            continue;
        }
        break;
    }
    return j;
}

int if_statement_end(const std::vector<symbols::Token>& tokens, const Blocks& blocks, int if_idx) {
    int end = blocks.close_of[static_cast<size_t>(if_idx)];
    int guard = 0;
    while (end >= 0 && guard++ < 64 &&
           (tokens[static_cast<size_t>(end)].text == "elseif" ||
            tokens[static_cast<size_t>(end)].text == "else")) {
        end = blocks.close_of[static_cast<size_t>(end)];
    }
    return end;
}

StmtRange last_statement(const std::vector<symbols::Token>& tokens, const Blocks& blocks,
                         int block_id) {
    StmtRange last;
    const int close = blocks.close_token[static_cast<size_t>(block_id)];
    if (close < 0) return last;
    int start = block_body_start(tokens, blocks, block_id);
    if (start < 0 || start >= close) return last;
    int j = start;
    while (j < close) {
        while (j < close && blocks.owner[static_cast<size_t>(j)] != block_id) ++j;
        if (j >= close) break;
        const symbols::Token& t = tokens[static_cast<size_t>(j)];
        StmtRange st;
        st.open = j;
        if (t.text == "if" || t.text == "for" || t.text == "while" || t.text == "do") {
            const int end = t.text == "if" ? if_statement_end(tokens, blocks, j)
                                           : blocks.close_of[static_cast<size_t>(j)];
            if (end < 0) break;
            st.kind = t.text == "if" ? 4 : (t.text == "do" ? 6 : 5);
            st.close = end;
            st.end_line = tokens[static_cast<size_t>(end)].line;
            j = end + 1;
        } else if (t.text == "repeat") {
            const int end = blocks.close_of[static_cast<size_t>(j)];
            if (end < 0) break;
            st.kind = 7;
            st.close = end;
            st.end_line = tokens[static_cast<size_t>(end)].line;
            j = end + 1;
            while (j < close && blocks.owner[static_cast<size_t>(j)] == block_id &&
                   (tokens[static_cast<size_t>(j)].line == tokens[static_cast<size_t>(end)].line ||
                    stmt_continues(tokens, j - 1, j))) {
                ++j;
            }
        } else if (t.text == "function" ||
                   (t.text == "local" && j + 1 < close && tokens[static_cast<size_t>(j + 1)].text == "function")) {
            const int fn_idx = t.text == "function" ? j : j + 1;
            const int end = blocks.close_of[static_cast<size_t>(fn_idx)];
            if (end < 0) break;
            st.kind = 8;
            st.close = end;
            st.end_line = tokens[static_cast<size_t>(end)].line;
            j = end + 1;
        } else {
            const int end = simple_statement_end(tokens, blocks, j, close);
            st.kind = t.text == "return" ? 2 : ((t.text == "break" || t.text == "continue") ? 3 : 1);
            st.close = end;
            st.end_line = tokens[static_cast<size_t>(end)].line;
            j = end + 1;
        }
        last = st;
        if (st.kind == 2 || st.kind == 3) break;
    }
    return last;
}

bool block_falls_through(const std::vector<symbols::Token>& tokens, const Blocks& blocks,
                         int block_id, int depth);

int block_opened_at(const Blocks& blocks, int token_index) {
    for (size_t id = 0; id < blocks.kind.size(); ++id) {
        if (blocks.open_token[id] == token_index) return static_cast<int>(id);
    }
    return -1;
}

bool loop_has_break(const std::vector<symbols::Token>& tokens, const Blocks& blocks, int from,
                    int to) {
    for (int k = from; k < to; ++k) {
        if (tokens[static_cast<size_t>(k)].text == "function" && !tokens[static_cast<size_t>(k)].member) {
            const int end = blocks.close_of[static_cast<size_t>(k)];
            if (end > k) {
                k = end;
                continue;
            }
        }
        if (tokens[static_cast<size_t>(k)].text == "break") return true;
    }
    return false;
}

bool statement_falls_through(const std::vector<symbols::Token>& tokens, const Blocks& blocks,
                             const StmtRange& st, int depth) {
    if (depth > 32) return true;
    if (st.kind == 2 || st.kind == 3) return false;
    if (st.kind == 1) {
        const symbols::Token& t = tokens[static_cast<size_t>(st.open)];
        if (t.ident && !t.member && (t.text == "error" || t.text == "assert")) {
            const int next = st.open + 1;
            if (next <= st.close) {
                const std::string& s = tokens[static_cast<size_t>(next)].text;
                if (t.text == "error" && (s == "(" || s == "{" || is_string_token(tokens[static_cast<size_t>(next)]))) {
                    return false;
                }
                if (t.text == "assert" && s == "(") {
                    if (next + 1 <= st.close && tokens[static_cast<size_t>(next + 1)].text == ")") return false;
                    if (next + 1 <= st.close && tokens[static_cast<size_t>(next + 1)].text == "false") return false;
                }
            }
        }
        return true;
    }
    if (st.kind == 4) {
        int block = block_opened_at(blocks, st.open);
        if (block < 0) return true;
        bool has_else = false;
        while (block >= 0) {
            const int close = blocks.close_token[static_cast<size_t>(block)];
            if (close < 0) break;
            if (block_falls_through(tokens, blocks, block, depth + 1)) return true;
            const std::string& closer = tokens[static_cast<size_t>(close)].text;
            if (closer == "elseif" || closer == "else") {
                if (closer == "else") has_else = true;
                block = block_opened_at(blocks, close);
            } else {
                break;
            }
        }
        return !has_else;
    }
    if (st.kind == 5) {
        if (tokens[static_cast<size_t>(st.open)].text == "while") {
            const int block = block_opened_at(blocks, st.open);
            if (block >= 0) {
                const int close = blocks.close_token[static_cast<size_t>(block)];
                const int do_idx = find_block_word(tokens, blocks, block, "do", st.open + 1, close);
                if (do_idx == st.open + 2 && tokens[static_cast<size_t>(st.open + 1)].text == "true" &&
                    !loop_has_break(tokens, blocks, do_idx + 1, close)) {
                    return false;
                }
            }
        }
        return true;
    }
    if (st.kind == 6) {
        const int block = block_opened_at(blocks, st.open);
        if (block < 0) return true;
        return block_falls_through(tokens, blocks, block, depth + 1);
    }
    if (st.kind == 7) {
        const int block = block_opened_at(blocks, st.open);
        if (block < 0) return true;
        if (!block_falls_through(tokens, blocks, block, depth + 1)) return false;
        const int until_idx = blocks.close_token[static_cast<size_t>(block)];
        if (until_idx >= 0 && until_idx + 1 < static_cast<int>(tokens.size()) &&
            tokens[static_cast<size_t>(until_idx + 1)].text == "false" &&
            !loop_has_break(tokens, blocks, blocks.open_token[static_cast<size_t>(block)] + 1, until_idx)) {
            return false;
        }
        return true;
    }
    return true;
}

bool block_falls_through(const std::vector<symbols::Token>& tokens, const Blocks& blocks,
                         int block_id, int depth) {
    if (depth > 32) return true;
    const StmtRange last = last_statement(tokens, blocks, block_id);
    if (last.kind == 0) return true;
    return statement_falls_through(tokens, blocks, last, depth);
}

void add_implicit_returns(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const Blocks blocks = compute_blocks(tokens);
    for (size_t id = 0; id < blocks.kind.size(); ++id) {
        if (blocks.kind[id] != 'f') continue;
        const int open = blocks.open_token[id];
        const int close = blocks.close_token[id];
        if (open < 0 || close < 0) continue;
        std::string name;
        if (open + 1 < close && tokens[static_cast<size_t>(open + 1)].ident) {
            name = tokens[static_cast<size_t>(open + 1)].text;
            int k = open + 2;
            while (k + 1 < close && (tokens[static_cast<size_t>(k)].text == "." ||
                                     tokens[static_cast<size_t>(k)].text == ":") &&
                   tokens[static_cast<size_t>(k + 1)].ident) {
                name += "." + tokens[static_cast<size_t>(k + 1)].text;
                k += 2;
            }
        }
        int return_line = 0;
        for (int k = open + 1; k < close; ++k) {
            if (tokens[static_cast<size_t>(k)].text == "function" && !tokens[static_cast<size_t>(k)].member) {
                const int end = blocks.close_of[static_cast<size_t>(k)];
                if (end > k) {
                    k = end;
                    continue;
                }
            }
            if (tokens[static_cast<size_t>(k)].text != "return") continue;
            const int next = k + 1;
            bool value = next < close;
            if (value) {
                const std::string& s = tokens[static_cast<size_t>(next)].text;
                if (s == "end" || s == "else" || s == "elseif" || s == "until" || s == ";") value = false;
            }
            if (value) {
                return_line = tokens[static_cast<size_t>(k)].line;
                break;
            }
        }
        if (return_line == 0) continue;
        const StmtRange last = last_statement(tokens, blocks, static_cast<int>(id));
        if (last.kind == 0) continue;
        if (!statement_falls_through(tokens, blocks, last, 0)) continue;
        std::string message = name.empty() ? "function can implicitly return no values"
                                           : "function '" + name + "' can implicitly return no values";
        message += " even though there's an explicit return at line " + std::to_string(return_line) +
                   "; add explicit return to silence";
        result.implicit_return += 1;
        add_finding(result, last.end_line, message, LintKind::ImplicitReturn, 0, 0, name);
    }
}

// TableOperations (23): table.insert/remove/move/create mistakes that can be
// seen from the call alone.

struct CallArg {
    int first = -1;
    int last = -1;
};

std::vector<CallArg> call_args(const std::vector<symbols::Token>& tokens, int open_paren) {
    std::vector<CallArg> args;
    const int n = static_cast<int>(tokens.size());
    int depth = 0;
    CallArg cur;
    for (int i = open_paren + 1; i < n; ++i) {
        const std::string& s = tokens[static_cast<size_t>(i)].text;
        if (s == "(" || s == "{" || s == "[") {
            ++depth;
        } else if (s == ")" || s == "}" || s == "]") {
            if (depth == 0) {
                if (s == ")") {
                    if (cur.first >= 0) {
                        cur.last = i - 1;
                        args.push_back(cur);
                    }
                    break;
                }
            } else {
                --depth;
            }
        } else if (s == "," && depth == 0) {
            if (cur.first >= 0) {
                cur.last = i - 1;
                args.push_back(cur);
            }
            cur = CallArg();
            continue;
        }
        if (cur.first < 0) cur.first = i;
    }
    return args;
}

bool arg_is_number(const std::vector<symbols::Token>& tokens, const CallArg& arg, double value) {
    if (arg.first < 0 || arg.first != arg.last) return false;
    const symbols::Token& t = tokens[static_cast<size_t>(arg.first)];
    if (!is_number_token(t)) return false;
    char* end = nullptr;
    const double v = std::strtod(t.text.c_str(), &end);
    return end && *end == '\0' && v == value;
}

bool arg_matches_table(const std::vector<symbols::Token>& tokens, int at, const CallArg& table) {
    const int tlen = table.last - table.first + 1;
    for (int k = 0; k < tlen; ++k) {
        if (tokens[static_cast<size_t>(at + k)].text != tokens[static_cast<size_t>(table.first + k)].text) {
            return false;
        }
    }
    return true;
}

bool arg_is_length_of(const std::vector<symbols::Token>& tokens, const CallArg& arg,
                      const CallArg& table) {
    if (arg.first < 0 || table.first < 0) return false;
    const int tlen = table.last - table.first + 1;
    if (arg.last - arg.first + 1 != tlen + 1) return false;
    if (tokens[static_cast<size_t>(arg.first)].text != "#") return false;
    return arg_matches_table(tokens, arg.first + 1, table);
}

bool arg_is_length_plus_one(const std::vector<symbols::Token>& tokens, const CallArg& arg,
                            const CallArg& table) {
    if (arg.first < 0 || table.first < 0) return false;
    const int tlen = table.last - table.first + 1;
    if (arg.last - arg.first + 1 != tlen + 3) return false;
    if (tokens[static_cast<size_t>(arg.first)].text != "#") return false;
    if (!arg_matches_table(tokens, arg.first + 1, table)) return false;
    return tokens[static_cast<size_t>(arg.first + tlen + 1)].text == "+" &&
           tokens[static_cast<size_t>(arg.first + tlen + 2)].text == "1";
}

bool arg_is_length_minus_one(const std::vector<symbols::Token>& tokens, const CallArg& arg,
                             const CallArg& table) {
    if (arg.first < 0 || table.first < 0) return false;
    const int tlen = table.last - table.first + 1;
    if (arg.last - arg.first + 1 != tlen + 3) return false;
    if (tokens[static_cast<size_t>(arg.first)].text != "#") return false;
    if (!arg_matches_table(tokens, arg.first + 1, table)) return false;
    return tokens[static_cast<size_t>(arg.first + tlen + 1)].text == "-" &&
           tokens[static_cast<size_t>(arg.first + tlen + 2)].text == "1";
}

bool arg_is_table_literal(const std::vector<symbols::Token>& tokens, const CallArg& arg) {
    if (arg.first < 0 || tokens[static_cast<size_t>(arg.first)].text != "{") return false;
    int depth = 0;
    for (int i = arg.first; i <= arg.last; ++i) {
        const std::string& s = tokens[static_cast<size_t>(i)].text;
        if (s == "{" || s == "(" || s == "[") {
            ++depth;
        } else if (s == "}" || s == ")" || s == "]") {
            --depth;
            if (depth == 0) {
                if (i == arg.last) return true;
                return i + 1 <= arg.last && tokens[static_cast<size_t>(i + 1)].text == "::";
            }
        }
    }
    return false;
}

void add_table_operations(const std::vector<symbols::Token>& tokens, LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i + 3 < n; ++i) {
        const symbols::Token& t = tokens[static_cast<size_t>(i)];
        if (t.text != "table" || t.member || !t.ident) continue;
        if (tokens[static_cast<size_t>(i + 1)].text != "." || !tokens[static_cast<size_t>(i + 2)].ident) continue;
        if (tokens[static_cast<size_t>(i + 3)].text != "(") continue;
        const std::string& fn = tokens[static_cast<size_t>(i + 2)].text;
        if (fn != "insert" && fn != "remove" && fn != "move" && fn != "create") continue;
        const std::vector<CallArg> args = call_args(tokens, i + 3);
        auto flag = [&](int idx, const std::string& message, const std::string& token) {
            const symbols::Token& at = tokens[static_cast<size_t>(idx)];
            result.table_operations += 1;
            add_finding(result, at.line, message, LintKind::TableOperations, at.column,
                        static_cast<int>(at.text.size()), token);
        };
        if (fn == "insert" && args.size() >= 3) {
            const CallArg& table = args[0];
            const CallArg& pos = args[1];
            if (arg_is_number(tokens, pos, 0.0)) {
                flag(pos.first,
                     "table.insert uses index 0 but arrays are 1-based; did you mean 1 instead?",
                     "insert-zero");
            } else if (arg_is_length_of(tokens, pos, table)) {
                flag(pos.first,
                     "table.insert will insert the value before the last element, which is likely a bug; consider removing the second argument or wrap it in parentheses to silence",
                     "insert");
            } else if (arg_is_length_plus_one(tokens, pos, table)) {
                flag(pos.first,
                     "table.insert will append the value to the table; consider removing the second argument for efficiency",
                     "insert-append");
            }
        }
        if (fn == "remove" && args.size() >= 2) {
            const CallArg& table = args[0];
            const CallArg& pos = args[1];
            if (arg_is_number(tokens, pos, 0.0)) {
                flag(pos.first,
                     "table.remove uses index 0 but arrays are 1-based; did you mean 1 instead?",
                     "remove-zero");
            } else if (arg_is_length_minus_one(tokens, pos, table)) {
                flag(pos.first,
                     "table.remove will remove the value before the last element, which is likely a bug; consider removing the second argument or wrap it in parentheses to silence",
                     "remove");
            }
        }
        if (fn == "move" && args.size() >= 4) {
            if (arg_is_number(tokens, args[1], 0.0)) {
                flag(args[1].first,
                     "table.move uses index 0 but arrays are 1-based; did you mean 1 instead?",
                     "move-zero");
            } else if (arg_is_number(tokens, args[3], 0.0)) {
                flag(args[3].first,
                     "table.move uses index 0 but arrays are 1-based; did you mean 1 instead?",
                     "move-zero-to");
            }
        }
        if (fn == "create" && args.size() == 2) {
            if (arg_is_table_literal(tokens, args[1])) {
                flag(args[1].first,
                     "table.create with a table literal will reuse the same object for all elements; consider using a for loop instead",
                     "create");
            }
        }
    }
}

// FormatString (18): literal format strings, pack formats, match patterns,
// gsub replacements and os.date formats checked against the Lua rules.

bool fs_is_alpha(char ch) {
    const unsigned char u = static_cast<unsigned char>(ch);
    return static_cast<unsigned char>((u | ' ') - 'a') < 26;
}

bool fs_is_digit(char ch) { return ch >= '0' && ch <= '9'; }

const char* check_string_format(const std::string& data) {
    const char* flags = "-+ #0";
    const char* options = "cdiouxXeEfgGqs*";
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '%') {
            i++;
            if (i < data.size() && data[i] == '%') continue;
            while (i < data.size() && std::strchr(flags, data[i])) i++;
            if (i < data.size() && fs_is_digit(data[i])) i++;
            if (i < data.size() && fs_is_digit(data[i])) i++;
            if (i < data.size() && data[i] == '.') {
                i++;
                if (i < data.size() && fs_is_digit(data[i])) i++;
                if (i < data.size() && fs_is_digit(data[i])) i++;
            }
            if (i == data.size()) return "unfinished format specifier";
            if (!std::strchr(options, data[i])) {
                return "invalid format specifier: must be a string format specifier or %";
            }
        }
    }
    return nullptr;
}

const char* check_string_pack(const std::string& data, bool fixed) {
    const char* options = "<>=!bBhHlLjJTiIfdnczsxX ";
    const char* unsized = "<>=!zX ";
    for (size_t i = 0; i < data.size(); ++i) {
        if (!std::strchr(options, data[i])) {
            return "unexpected character; must be a pack specifier or space";
        }
        if (data[i] == 'c' && (i + 1 == data.size() || !fs_is_digit(data[i + 1]))) {
            return "fixed-sized string format must specify the size";
        }
        if (data[i] == 'X' && (i + 1 == data.size() || std::strchr(unsized, data[i + 1]))) {
            return "X must be followed by a size specifier";
        }
        if (fixed && (data[i] == 'z' || data[i] == 's')) return "pack specifier must be fixed-size";
        if ((data[i] == '!' || data[i] == 'i' || data[i] == 'I' || data[i] == 'c' || data[i] == 's') &&
            i + 1 < data.size() && fs_is_digit(data[i + 1])) {
            const bool isc = data[i] == 'c';
            unsigned int v = 0;
            while (i + 1 < data.size() && fs_is_digit(data[i + 1]) && v <= (INT_MAX - 9) / 10) {
                v = v * 10 + static_cast<unsigned int>(data[i + 1] - '0');
                i++;
            }
            if (i + 1 < data.size() && fs_is_digit(data[i + 1])) return "size specifier is too large";
            if (!isc && (v == 0 || v > 16)) return "integer size must be in range [1,16]";
        }
    }
    return nullptr;
}

const char* check_string_match_set(const std::string& data, const char* magic, const char* classes) {
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '%') {
            i++;
            if (i == data.size()) return "unfinished character class";
            if (fs_is_digit(data[i])) {
                return "sets can not contain capture references";
            } else if (fs_is_alpha(data[i])) {
                if (!std::strchr(classes, static_cast<char>(static_cast<unsigned char>(data[i]) | ' '))) {
                    return "invalid character class, must refer to a defined class or its inverse";
                }
            } else {
                if (!std::strchr(magic, data[i])) return "expected a magic character after %";
            }
            if (i + 1 < data.size() && data[i + 1] == '-') {
                return "character range can't include character sets";
            }
        } else if (data[i] == '-') {
            if (i + 1 < data.size() && data[i + 1] == '%') {
                return "character range can't include character sets";
            }
        }
    }
    return nullptr;
}

const char* check_string_match(const std::string& data, int* out_captures = nullptr) {
    const char* magic = "^$()%.[]*+-?)";
    const char* classes = "acdglpsuwxz";
    std::vector<int> open_captures;
    int total_captures = 0;
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '%') {
            i++;
            if (i == data.size()) return "unfinished character class";
            if (fs_is_digit(data[i])) {
                if (data[i] == '0') return "invalid capture reference, must be 1-9";
                const int capture_index = data[i] - '0';
                if (capture_index > total_captures) {
                    return "invalid capture reference, must refer to a valid capture";
                }
                for (int open : open_captures) {
                    if (open == capture_index) {
                        return "invalid capture reference, must refer to a closed capture";
                    }
                }
            } else if (fs_is_alpha(data[i])) {
                if (data[i] == 'b') {
                    if (i + 2 >= data.size()) return "missing brace characters for balanced match";
                    i += 2;
                } else if (data[i] == 'f') {
                    if (i + 1 >= data.size() || data[i + 1] != '[') {
                        return "missing set after a frontier pattern";
                    }
                } else {
                    if (!std::strchr(classes, static_cast<char>(static_cast<unsigned char>(data[i]) | ' '))) {
                        return "invalid character class, must refer to a defined class or its inverse";
                    }
                }
            } else {
                if (!std::strchr(magic, data[i])) return "expected a magic character after %";
            }
        } else if (data[i] == '[') {
            size_t j = i + 1;
            if (j < data.size() && data[j] == '^') j++;
            if (j < data.size() && data[j] == ']') j++;
            while (j < data.size() && data[j] != ']') {
                if (j + 1 < data.size() && data[j] == '%') j++;
                j++;
            }
            if (j == data.size()) return "expected ] at the end of the string to close a set";
            if (const char* error = check_string_match_set(data.substr(i + 1, j - i - 1), magic, classes)) {
                return error;
            }
            i = j;
        } else if (data[i] == '(') {
            total_captures++;
            open_captures.push_back(total_captures);
        } else if (data[i] == ')') {
            if (open_captures.empty()) return "unexpected ) without a matching (";
            open_captures.pop_back();
        }
    }
    if (!open_captures.empty()) return "expected ) at the end of the string to close a capture";
    if (out_captures) *out_captures = total_captures;
    return nullptr;
}

const char* check_string_replace(const std::string& data, int captures) {
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '%') {
            i++;
            if (i == data.size()) return "unfinished replacement";
            if (data[i] != '%' && !fs_is_digit(data[i])) {
                return "unexpected replacement character; must be a digit or %";
            }
            if (fs_is_digit(data[i]) && captures >= 0 && data[i] - '0' > captures) {
                return "invalid capture index, must refer to pattern capture";
            }
        }
    }
    return nullptr;
}

const char* check_date_format(const std::string& data) {
    const char* options = "aAbBcdHIjmMpSUwWxXyYzZ";
    for (size_t i = 0; i < data.size(); ++i) {
        if (data[i] == '%') {
            i++;
            if (i == data.size()) return "unfinished replacement";
            if (data[i] != '%' && !std::strchr(options, data[i])) {
                return "unexpected replacement character; must be a date format specifier or %";
            }
        }
        if (data[i] == '\0') return "date format can not contain null characters";
    }
    return nullptr;
}

bool read_string_literal(std::string_view source, size_t start, std::string& out) {
    out.clear();
    if (start >= source.size()) return false;
    const char quote = source[start];
    if (quote == '"' || quote == '\'') {
        size_t i = start + 1;
        while (i < source.size() && source[i] != '\n') {
            const char c = source[i];
            if (c == quote) return true;
            if (c == '\\' && i + 1 < source.size()) {
                ++i;
                const char e = source[i];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'a': out += '\a'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'v': out += '\v'; break;
                    case '\\': out += '\\'; break;
                    case '"': out += '"'; break;
                    case '\'': out += '\''; break;
                    case 'x': {
                        int value = 0;
                        int digits = 0;
                        while (digits < 2 && i + 1 < source.size()) {
                            const char h = source[i + 1];
                            int d = -1;
                            if (h >= '0' && h <= '9') d = h - '0';
                            else if (h >= 'a' && h <= 'f') d = h - 'a' + 10;
                            else if (h >= 'A' && h <= 'F') d = h - 'A' + 10;
                            if (d < 0) break;
                            value = value * 16 + d;
                            ++i;
                            ++digits;
                        }
                        out += static_cast<char>(value);
                        break;
                    }
                    case 'z': {
                        while (i + 1 < source.size() &&
                               (source[i + 1] == ' ' || source[i + 1] == '\t' ||
                                source[i + 1] == '\n' || source[i + 1] == '\r')) {
                            ++i;
                        }
                        break;
                    }
                    case 'u': {
                        if (i + 1 < source.size() && source[i + 1] == '{') {
                            ++i;
                            while (i + 1 < source.size() && source[i + 1] != '}') ++i;
                            if (i + 1 < source.size()) ++i;
                        }
                        out += '?';
                        break;
                    }
                    default:
                        if (e >= '0' && e <= '9') {
                            int value = e - '0';
                            int digits = 1;
                            while (digits < 3 && i + 1 < source.size() && source[i + 1] >= '0' &&
                                   source[i + 1] <= '9') {
                                value = value * 10 + (source[i + 1] - '0');
                                ++i;
                                ++digits;
                            }
                            out += static_cast<char>(value);
                        } else {
                            out += e;
                        }
                        break;
                }
                ++i;
                continue;
            }
            out += c;
            ++i;
        }
        return false;
    }
    if (quote == '[') {
        size_t eq = 0;
        size_t p = start + 1;
        while (p < source.size() && source[p] == '=') {
            ++eq;
            ++p;
        }
        if (p >= source.size() || source[p] != '[') return false;
        size_t i = p + 1;
        if (i < source.size() && source[i] == '\n') {
            ++i;
        } else if (i + 1 < source.size() && source[i] == '\r' && source[i + 1] == '\n') {
            i += 2;
        }
        while (i < source.size()) {
            if (source[i] == ']') {
                size_t j = i + 1;
                size_t lv = 0;
                while (j < source.size() && source[j] == '=') {
                    ++lv;
                    ++j;
                }
                if (lv == eq && j < source.size() && source[j] == ']') return true;
            }
            out += source[i];
            ++i;
        }
        return false;
    }
    return false;
}

size_t string_token_length(std::string_view source, size_t start) {
    if (start >= source.size()) return 1;
    const char q = source[start];
    if (q == '"' || q == '\'') {
        size_t end = start + 1;
        while (end < source.size() && source[end] != '\n') {
            if (source[end] == '\\' && end + 1 < source.size()) {
                end += 2;
                continue;
            }
            if (source[end] == q) return end + 1 - start;
            ++end;
        }
        return end > start ? end - start : 1;
    }
    if (q == '[') {
        size_t eq = 0;
        size_t p = start + 1;
        while (p < source.size() && source[p] == '=') {
            ++eq;
            ++p;
        }
        if (p >= source.size() || source[p] != '[') return 1;
        size_t end = p + 1;
        while (end < source.size()) {
            if (source[end] == ']') {
                size_t j = end + 1;
                size_t lv = 0;
                while (j < source.size() && source[j] == '=') {
                    ++lv;
                    ++j;
                }
                if (lv == eq && j < source.size() && source[j] == ']') return j + 1 - start;
            }
            ++end;
        }
        return end - start;
    }
    return 1;
}

void add_format_strings(const std::vector<symbols::Token>& tokens, std::string_view source,
                        LintResult& result) {
    const int n = static_cast<int>(tokens.size());
    auto literal = [&](int idx, std::string& out) -> bool {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        if (!is_string_token(t)) return false;
        return read_string_literal(source, t.start, out);
    };
    auto flag = [&](int idx, const std::string& message, const std::string& token) {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        const int len = is_string_token(t)
                            ? static_cast<int>(string_token_length(source, t.start))
                            : static_cast<int>(t.text.size());
        result.format_string += 1;
        add_finding(result, t.line, message, LintKind::FormatString, t.column, len, token);
    };
    auto check_call = [&](const std::string& name, int self_idx, int args_open, bool method) {
        const std::vector<CallArg> args = call_args(tokens, args_open);
        std::string text;
        auto arg_literal = [&](size_t k, std::string& out) -> bool {
            if (k >= args.size()) return false;
            if (args[k].first != args[k].last) return false;
            return literal(args[k].first, out);
        };
        if (name == "format") {
            if (self_idx >= 0 && literal(self_idx, text)) {
                if (const char* err = check_string_format(text)) {
                    flag(self_idx, std::string("invalid format string: ") + err, "format");
                }
            } else if (!method && arg_literal(0, text)) {
                if (const char* err = check_string_format(text)) {
                    flag(args[0].first, std::string("invalid format string: ") + err, "format");
                }
            }
        } else if (name == "pack" || name == "packsize" || name == "unpack") {
            const bool fixed = name == "packsize";
            if (self_idx >= 0 && literal(self_idx, text)) {
                if (const char* err = check_string_pack(text, fixed)) {
                    flag(self_idx, std::string("invalid pack format: ") + err, name);
                }
            } else if (!method && arg_literal(0, text)) {
                if (const char* err = check_string_pack(text, fixed)) {
                    flag(args[0].first, std::string("invalid pack format: ") + err, name);
                }
            }
        } else if (name == "match" || name == "gmatch") {
            const size_t pat_index = method ? 0 : 1;
            if (arg_literal(pat_index, text)) {
                if (const char* err = check_string_match(text)) {
                    flag(args[pat_index].first, std::string("invalid match pattern: ") + err, name);
                }
            }
        } else if (name == "find") {
            const size_t pat_index = method ? 0 : 1;
            const size_t rest = args.size() - (method ? 0 : 1);
            bool check = false;
            if (args.size() > pat_index) {
                if (rest <= 2) {
                    check = true;
                } else if (rest >= 3) {
                    const size_t plain_index = method ? 2 : 3;
                    if (plain_index < args.size() && args[plain_index].first == args[plain_index].last &&
                        tokens[static_cast<size_t>(args[plain_index].first)].text == "false") {
                        check = true;
                    }
                }
            }
            if (check && arg_literal(pat_index, text)) {
                if (const char* err = check_string_match(text)) {
                    flag(args[pat_index].first, std::string("invalid match pattern: ") + err, "find");
                }
            }
        } else if (name == "gsub") {
            const size_t pat_index = method ? 0 : 1;
            const size_t rep_index = method ? 1 : 2;
            int captures = -1;
            if (arg_literal(pat_index, text)) {
                if (const char* err = check_string_match(text, &captures)) {
                    flag(args[pat_index].first, std::string("invalid match pattern: ") + err, "gsub");
                }
            }
            if (arg_literal(rep_index, text)) {
                if (const char* err = check_string_replace(text, captures)) {
                    flag(args[rep_index].first, std::string("invalid match replacement: ") + err, "gsub");
                }
            }
        }
    };
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[static_cast<size_t>(i)];
        if (t.text == "string" && t.ident && !t.member && i + 3 < n &&
            tokens[static_cast<size_t>(i + 1)].text == "." && tokens[static_cast<size_t>(i + 2)].ident &&
            tokens[static_cast<size_t>(i + 3)].text == "(") {
            check_call(tokens[static_cast<size_t>(i + 2)].text, -1, i + 3, false);
            continue;
        }
        if (t.text == "os" && t.ident && !t.member && i + 3 < n &&
            tokens[static_cast<size_t>(i + 1)].text == "." &&
            tokens[static_cast<size_t>(i + 2)].text == "date" &&
            tokens[static_cast<size_t>(i + 3)].text == "(") {
            const std::vector<CallArg> args = call_args(tokens, i + 3);
            if (!args.empty() && args[0].first == args[0].last) {
                std::string text;
                if (literal(args[0].first, text)) {
                    if (const char* err = check_date_format(text)) {
                        flag(args[0].first, std::string("invalid date format: ") + err, "date");
                    }
                }
            }
            continue;
        }
        if (t.text == "(" && i + 5 < n && is_string_token(tokens[static_cast<size_t>(i + 1)]) &&
            tokens[static_cast<size_t>(i + 2)].text == ")" &&
            tokens[static_cast<size_t>(i + 3)].text == ":" &&
            tokens[static_cast<size_t>(i + 4)].ident &&
            tokens[static_cast<size_t>(i + 5)].text == "(") {
            check_call(tokens[static_cast<size_t>(i + 4)].text, i + 1, i + 5, true);
            continue;
        }
        if (is_string_token(t) && i + 3 < n && tokens[static_cast<size_t>(i + 1)].text == ":" &&
            tokens[static_cast<size_t>(i + 2)].ident &&
            tokens[static_cast<size_t>(i + 3)].text == "(") {
            check_call(tokens[static_cast<size_t>(i + 2)].text, i, i + 3, true);
            continue;
        }
    }
}

} // namespace

namespace {

const char* api_member_kind_word(char kind) {
    if (kind == 'F') return "function";
    if (kind == 'E') return "event";
    return "property";
}

std::string api_member_hover(const std::string& owner, const roblox_api::Member& member,
                             bool dot_call) {
    std::string out =
        std::string(api_member_kind_word(member.kind)) + " '" + member.name + "' on " + owner;
    if (!member.detail.empty() && !(member.kind == 'E' && member.detail == "event")) {
        out += " \xc2\xb7 " + member.detail;
    }
    std::string notes;
    auto note = [&](const std::string& text) {
        if (!notes.empty()) notes += " \xc2\xb7 ";
        notes += text;
    };
    if (member.read_only) note("read-only");
    if (member.deprecated) note("deprecated");
    if (member.kind == 'F' && dot_call) note("call with ':'");
    if (!notes.empty()) out += "\n" + notes;
    return out;
}

std::string api_class_hover(const std::string& name, bool service_call) {
    if (!roblox_api::is_class(name)) return {};
    std::string out = std::string(service_call ? "service" : "class") + " '" + name + "'";
    const std::string& super = roblox_api::superclass_of(name);
    if (!super.empty()) out += " \xc2\xb7 inherits " + super;
    if (service_call) {
        if (!roblox_api::is_service(name)) out += "\nnot a service";
    } else if (roblox_api::is_creatable(name)) {
        out += "\ncreatable with Instance.new";
    } else {
        out += "\nnot creatable with Instance.new";
    }
    return out;
}

std::string api_enum_item_hover(const std::string& enum_name, const std::string& item) {
    if (!roblox_api::is_enum(enum_name)) return {};
    const auto& items = roblox_api::enum_items(enum_name);
    if (std::find(items.begin(), items.end(), item) == items.end()) return {};
    std::string out = "enum item '" + item + "' on Enum." + enum_name;
    if (roblox_api::is_deprecated_enum_item(enum_name, item)) out += "\ndeprecated";
    return out;
}

} // namespace

std::string api_hover_text(std::string_view source, size_t offset) {
    if (source.empty() || offset > source.size()) return {};
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    const int n = static_cast<int>(tokens.size());
    if (n == 0) return {};
    int idx = symbols::token_index_at(tokens, offset);
    if (idx < 0) {
        for (int k = 0; k < n; ++k) {
            const symbols::Token& tok = tokens[static_cast<size_t>(k)];
            if (!is_string_token(tok)) continue;
            const size_t len = string_literal_length(source, tok.start);
            if (len > 0 && offset >= tok.start && offset < tok.start + len) {
                idx = k;
                break;
            }
        }
    }
    if (idx < 0) return {};
    LintResult scratch;
    ApiScan scan(tokens, source, scratch);
    scan.quiet = true;
    scan.advance(idx);
    const symbols::Token& t = tokens[static_cast<size_t>(idx)];

    if (t.ident && t.member && idx >= 2) {
        const std::string& op = tokens[static_cast<size_t>(idx - 1)].text;
        if (op == "." || op == ":") {
            const ApiType recv = scan.type_of_end(idx - 2, 0);
            if (recv.valid()) {
                if (const roblox_api::Member* member = scan.find_member(recv, t.text)) {
                    return api_member_hover(recv.cls, *member, op == ".");
                }
            }
        }
    }
    if (is_string_token(t)) {
        const std::string value = scan.string_at(idx);
        if (value.empty()) return {};
        if (idx >= 4 && tokens[static_cast<size_t>(idx - 1)].text == "(" &&
            tokens[static_cast<size_t>(idx - 2)].text == "new" &&
            tokens[static_cast<size_t>(idx - 3)].text == "." &&
            tokens[static_cast<size_t>(idx - 4)].text == "Instance") {
            return api_class_hover(value, false);
        }
        if (idx >= 3 && tokens[static_cast<size_t>(idx - 1)].text == "(" &&
            tokens[static_cast<size_t>(idx - 2)].text == "GetService" &&
            (tokens[static_cast<size_t>(idx - 3)].text == ":" ||
             tokens[static_cast<size_t>(idx - 3)].text == ".")) {
            return api_class_hover(value, true);
        }
        if (idx >= 6 && tokens[static_cast<size_t>(idx - 1)].text == "(" &&
            tokens[static_cast<size_t>(idx - 2)].text == "FromName" &&
            tokens[static_cast<size_t>(idx - 3)].text == ":" &&
            tokens[static_cast<size_t>(idx - 4)].ident &&
            tokens[static_cast<size_t>(idx - 5)].text == "." &&
            tokens[static_cast<size_t>(idx - 6)].text == "Enum") {
            return api_enum_item_hover(tokens[static_cast<size_t>(idx - 4)].text, value);
        }
        return {};
    }
    if (t.ident && idx >= 4 && tokens[static_cast<size_t>(idx - 1)].text == "." &&
        tokens[static_cast<size_t>(idx - 2)].ident &&
        tokens[static_cast<size_t>(idx - 3)].text == "." &&
        tokens[static_cast<size_t>(idx - 4)].text == "Enum") {
        return api_enum_item_hover(tokens[static_cast<size_t>(idx - 2)].text, t.text);
    }
    if (t.ident && idx >= 2 && tokens[static_cast<size_t>(idx - 1)].text == "." &&
        tokens[static_cast<size_t>(idx - 2)].text == "Enum" && roblox_api::is_enum(t.text)) {
        const size_t count = roblox_api::enum_items(t.text).size();
        return "enum '" + t.text + "' \xc2\xb7 " + std::to_string(count) + " items";
    }
    return {};
}

std::string lint_message(const LintFinding& finding) {
    return "line " + std::to_string(finding.line) + ": " + finding.text;
}

LintResult lint_luau(std::string_view source) {
    LintResult result;
    const std::string code = strip_comments_and_strings(source);

    const std::vector<DeprecatedCall> calls = find_deprecated(code);
    result.deprecated = static_cast<int>(calls.size());
    for (const DeprecatedCall& call : calls) {
        if (result.findings.size() >= kLintMaxFindings) break;
        result.findings.push_back({line_of(code, call.offset),
            std::string(call.item->name) + "() is deprecated; use " + call.item->replacement + "()",
            LintKind::Deprecated, column_of(code, call.offset),
            static_cast<int>(std::strlen(call.item->name)), call.item->name});
    }

    // Long lines, on the stripped code: a long comment is not a finding.
    size_t line_start = 0;
    int line_number = 1;
    while (line_start <= code.size()) {
        const size_t newline = code.find('\n', line_start);
        const size_t line_end = newline == std::string::npos ? code.size() : newline;
        size_t visible = 0;
        for (size_t i = line_start; i < line_end; ++i) {
            if (code[i] != ' ' && code[i] != '\t' && code[i] != '\r') ++visible;
        }
        if (visible > static_cast<size_t>(kLintMaxLineLength)) {
            ++result.long_line;
            if (result.findings.size() < kLintMaxFindings) {
                result.findings.push_back({line_number,
                    "line is longer than " + std::to_string(kLintMaxLineLength) + " characters",
                    LintKind::LongLine, 0, 0, std::string()});
            }
        }
        if (newline == std::string::npos) break;
        line_start = newline + 1;
        ++line_number;
    }

    const std::vector<Token> tokens = tokens_of(code);
    add_unused_locals(code, tokens, result);
    add_builtin_writes(code, tokens, result);
    add_unreachable(code, result);

    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> rich = symbols::tokenize(masked);
    const TokenInfo info = analyze_tokens(rich);
    add_shadow_and_duplicates(rich, info, result);
    add_duplicate_conditions(rich, result);
    add_misleading_and_or(rich, result);
    add_for_ranges(rich, result);
    add_unbalanced_assignments(rich, result);
    add_comparison_precedence(rich, result);
    add_placeholder_reads(rich, result);
    add_deprecated_globals(rich, info, result);
    add_global_used_as_local(rich, info, result);
    add_unknown_types(rich, source, result);
    add_table_literals(rich, source, result);
    add_uninitialized_locals(rich, result);
    add_unknown_globals(rich, info, result);
    add_same_line_statements(rich, result);
    add_multiline_statements(rich, result);
    add_duplicate_functions(rich, result);
    add_comment_directives(source, result);
    add_integer_parsing(rich, result);
    add_implicit_returns(rich, result);
    add_table_operations(rich, result);
    add_format_strings(rich, source, result);
    add_api_lints(rich, source, result);

    std::stable_sort(result.findings.begin(), result.findings.end(),
                     [](const LintFinding& a, const LintFinding& b) { return a.line < b.line; });
    return result;
}

FixResult fix_deprecated(std::string_view source) {
    FixResult result;
    result.text = std::string(source);
    const std::string code = strip_comments_and_strings(source);
    const std::vector<DeprecatedCall> calls = find_deprecated(code);
    if (calls.empty()) return result;

    std::string out;
    out.reserve(source.size() + calls.size() * 5);
    size_t copied = 0;
    for (const DeprecatedCall& call : calls) {
        out.append(source, copied, call.offset - copied);
        out.append(call.item->replacement);
        copied = call.offset + std::strlen(call.item->name);
        ++result.count;
    }
    out.append(source, copied, source.size() - copied);
    result.text = std::move(out);
    result.changed = result.count > 0;
    return result;
}

FixResult fix_unused_name(std::string_view source, int line, std::string_view name) {
    FixResult result;
    result.text = std::string(source);
    if (name.empty() || name.front() == '_' || line <= 0) return result;
    const std::string code = strip_comments_and_strings(source);
    const std::vector<Token> tokens = tokens_of(code);
    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        const Token& keyword = tokens[i];
        if (keyword.member || keyword.text != "local") continue;
        if (line_of(code, keyword.start) != line) continue;
        const Token& next = tokens[i + 1];
        size_t at = std::string::npos;
        if (next.text == "function") {
            if (i + 2 >= tokens.size()) continue;
            const Token& fn = tokens[i + 2];
            if (!fn.member && fn.text == name) at = fn.start;
        } else {
            for (const Declared& decl : local_decl_names(code, next.start)) {
                if (decl.name == name) {
                    at = decl.offset;
                    break;
                }
            }
        }
        if (at == std::string::npos) continue;
        result.text.insert(at, "_");
        result.count = 1;
        result.changed = true;
        return result;
    }
    return result;
}


FixResult fix_comparison_precedence(std::string_view source, int line, int column) {
    FixResult result;
    result.text = std::string(source);
    if (line <= 0 || column < 0) return result;
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    const int n = static_cast<int>(tokens.size());
    int not_idx = -1;
    for (int i = 0; i < n; ++i) {
        if (tokens[i].text == "not" && !tokens[i].member && tokens[i].line == line &&
            tokens[i].column == column) {
            not_idx = i;
            break;
        }
    }
    if (not_idx < 0) return result;
    if (not_idx + 1 >= n || tokens[not_idx + 1].text == "(") return result;
    int nest = 0;
    int op_idx = -1;
    for (int j = not_idx + 1; j < n; ++j) {
        const symbols::Token& c = tokens[j];
        if (c.text == "(" || c.text == "[" || c.text == "{") { ++nest; continue; }
        if (c.text == ")" || c.text == "]" || c.text == "}") { if (nest == 0) break; --nest; continue; }
        if (nest > 0) continue;
        if (is_comparison_op(c.text)) { op_idx = j; break; }
        if (is_comparison_stop(c.text)) break;
    }
    if (op_idx < 0) return result;
    nest = 0;
    int end_idx = op_idx;
    int prev = op_idx;
    for (int j = op_idx + 1; j < n; ++j) {
        const symbols::Token& c = tokens[j];
        if (c.text == "(" || c.text == "[" || c.text == "{") {
            ++nest;
            end_idx = j;
            prev = j;
            continue;
        }
        if (c.text == ")" || c.text == "]" || c.text == "}") {
            if (nest == 0) break;
            --nest;
            end_idx = j;
            prev = j;
            continue;
        }
        if (nest == 0) {
            if (is_comparison_stop(c.text) || is_comparison_op(c.text)) break;
            if (c.line > tokens[prev].line && !continues_after(tokens[prev].text) &&
                !continues_before(c.text)) {
                break;
            }
        }
        end_idx = j;
        prev = j;
    }
    if (end_idx <= op_idx) return result;
    const size_t open_at = tokens[not_idx + 1].start;
    const size_t close_at = tokens[end_idx].end;
    if (close_at > source.size() || open_at > close_at) return result;
    std::string out(source);
    out.insert(close_at, ")");
    out.insert(open_at, "(");
    result.text = std::move(out);
    result.count = 1;
    result.changed = true;
    return result;
}

FixResult fix_chained_comparison(std::string_view source, int line, int column) {
    FixResult result;
    result.text = std::string(source);
    if (line <= 0 || column < 0) return result;
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    const int n = static_cast<int>(tokens.size());
    int op_idx = -1;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if ((t.text == "==" || t.text == "~=") && !t.member && t.line == line && t.column == column) {
            op_idx = i;
            break;
        }
    }
    if (op_idx <= 0) return result;
    // Walk left over the left operand, including an earlier comparison and
    // its operands, until a statement boundary or an opening bracket.
    int nest = 0;
    int start_idx = op_idx;
    for (int j = op_idx - 1; j >= 0; --j) {
        const symbols::Token& t = tokens[j];
        if (t.text == ")" || t.text == "]" || t.text == "}") {
            ++nest;
            start_idx = j;
            continue;
        }
        if (t.text == "(" || t.text == "[" || t.text == "{") {
            if (nest > 0) {
                --nest;
                start_idx = j;
                continue;
            }
            break;
        }
        if (nest > 0) {
            start_idx = j;
            continue;
        }
        if (t.text == "," || t.text == ";" || is_comparison_stop(t.text)) break;
        if (t.line < tokens[j + 1].line && !continues_after(t.text) &&
            !continues_before(tokens[j + 1].text)) {
            break;
        }
        start_idx = j;
    }
    if (start_idx >= op_idx) return result;
    // The left side is already one parenthesized group: nothing to wrap.
    if (tokens[start_idx].text == "(") {
        int depth = 0;
        int close = -1;
        for (int j = start_idx; j < op_idx; ++j) {
            if (tokens[j].text == "(") {
                ++depth;
            } else if (tokens[j].text == ")") {
                --depth;
                if (depth == 0) {
                    close = j;
                    break;
                }
            }
        }
        if (close == op_idx - 1) return result;
    }
    const size_t open_at = tokens[start_idx].start;
    const size_t close_at = tokens[op_idx - 1].end;
    if (close_at > source.size() || open_at >= close_at) return result;
    std::string out(source);
    out.insert(close_at, ")");
    out.insert(open_at, "(");
    result.text = std::move(out);
    result.count = 1;
    result.changed = true;
    return result;
}

namespace {

bool find_misleading_and_or(const std::vector<symbols::Token>& tokens, int line, int column,
                            int& and_idx, int& mid_idx, int& or_idx) {
    const int n = static_cast<int>(tokens.size());
    mid_idx = -1;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if ((t.text == "false" || t.text == "nil") && !t.member && t.line == line &&
            t.column == column) {
            mid_idx = i;
            break;
        }
    }
    if (mid_idx <= 0 || mid_idx + 1 >= n) return false;
    if (tokens[mid_idx - 1].text != "and" || tokens[mid_idx - 1].member) return false;
    if (tokens[mid_idx + 1].text != "or" || tokens[mid_idx + 1].member) return false;
    and_idx = mid_idx - 1;
    or_idx = mid_idx + 1;
    return true;
}

// Start of the left operand of the `and` at `and_idx`: walks left over the
// whole `and` chain and its operands until an `or` or a statement boundary.
int and_operand_start(const std::vector<symbols::Token>& tokens, int and_idx) {
    int nest = 0;
    int start = and_idx;
    for (int j = and_idx - 1; j >= 0; --j) {
        const symbols::Token& t = tokens[j];
        if (t.text == ")" || t.text == "]" || t.text == "}") {
            ++nest;
            start = j;
            continue;
        }
        if (t.text == "(" || t.text == "[" || t.text == "{") {
            if (nest > 0) {
                --nest;
                start = j;
                continue;
            }
            break;
        }
        if (nest > 0) {
            start = j;
            continue;
        }
        if (t.text == "or" || t.text == "," || t.text == ";" || t.text == "=" || t.text == "then" ||
            t.text == "do" || t.text == "else" || t.text == "elseif" || t.text == "until" ||
            t.text == "return" || t.text == "if" || t.text == "while" || t.text == "local" ||
            t.text == "for" || t.text == "function" || t.text == "repeat" || t.text == "in" ||
            t.text == "goto" || t.text == "break" || t.text == "end") {
            break;
        }
        if (t.line < tokens[j + 1].line && !continues_after(t.text) &&
            !continues_before(tokens[j + 1].text)) {
            break;
        }
        start = j;
    }
    return start;
}

bool operand_has_call(const std::vector<symbols::Token>& tokens, int start, int end) {
    for (int k = start; k < end; ++k) {
        if (k == start) continue;
        const symbols::Token& t = tokens[k];
        const symbols::Token& prev = tokens[k - 1];
        const bool callable = prev.ident || prev.text == ")" || prev.text == "]" || prev.text == "}";
        if (!callable) continue;
        if (t.text == "(" || t.text == "{" || is_string_token(t)) return true;
    }
    return false;
}

} // namespace

FixResult fix_misleading_and_or(std::string_view source, int line, int column) {
    FixResult result;
    result.text = std::string(source);
    if (line <= 0 || column < 0) return result;
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    int and_idx = -1, mid_idx = -1, or_idx = -1;
    if (!find_misleading_and_or(tokens, line, column, and_idx, mid_idx, or_idx)) return result;
    const int start = and_operand_start(tokens, and_idx);
    if (start >= and_idx) return result;
    if (operand_has_call(tokens, start, and_idx)) return result;
    if (or_idx + 1 >= static_cast<int>(tokens.size())) return result;
    const symbols::Token& right = tokens[static_cast<size_t>(or_idx + 1)];
    if (is_value_stop_keyword(right.text) && right.text != "if" && right.text != "function") {
        return result;
    }
    const size_t del_start = tokens[static_cast<size_t>(start)].start;
    const size_t del_end = right.start;
    if (del_end <= del_start || del_end > source.size()) return result;
    result.text.erase(del_start, del_end - del_start);
    result.count = 1;
    result.changed = true;
    return result;
}

bool misleading_and_or_fixable(std::string_view source, int line, int column) {
    return fix_misleading_and_or(source, line, column).changed;
}

FixResult fix_duplicate_condition(std::string_view source, int line, int column) {
    FixResult result;
    result.text = std::string(source);
    if (line <= 0 || column < 0) return result;
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    const int n = static_cast<int>(tokens.size());
    int cond_idx = -1;
    for (int i = 0; i < n; ++i) {
        if (tokens[i].line == line && tokens[i].column == column) {
            cond_idx = i;
            break;
        }
    }
    if (cond_idx <= 0) return result;
    if (tokens[cond_idx - 1].text != "elseif" || tokens[cond_idx - 1].member) return result;
    const int elseif_idx = cond_idx - 1;
    const int depth = tokens[elseif_idx].depth;
    int next_idx = -1;
    for (int j = elseif_idx + 1; j < n; ++j) {
        const symbols::Token& t = tokens[j];
        if (t.depth < depth) break;
        if (t.depth == depth && (t.text == "elseif" || t.text == "else" || t.text == "end")) {
            next_idx = j;
            break;
        }
    }
    if (next_idx < 0) return result;
    auto line_start_of = [&](size_t offset) {
        size_t p = offset;
        while (p > 0 && source[p - 1] != '\n') --p;
        return p;
    };
    auto only_space_before = [&](size_t offset) {
        const size_t ls = line_start_of(offset);
        for (size_t p = ls; p < offset; ++p) {
            if (source[p] != ' ' && source[p] != '\t' && source[p] != '\r') return false;
        }
        return true;
    };
    const size_t elseif_at = tokens[elseif_idx].start;
    const size_t next_at = tokens[next_idx].start;
    size_t del_start = elseif_at;
    size_t del_end = next_at;
    if (only_space_before(elseif_at)) del_start = line_start_of(elseif_at);
    if (only_space_before(next_at)) del_end = line_start_of(next_at);
    if (del_end <= del_start || del_end > source.size()) return result;
    result.text.erase(del_start, del_end - del_start);
    result.count = 1;
    result.changed = true;
    return result;
}

// Quick fix for SameLineStatement: moves the second statement to its own line
// with the indentation of the block it sits in.
FixResult fix_same_line_statement(std::string_view source, int line, int column) {
    FixResult result;
    result.text = std::string(source);
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    int idx = -1;
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i) {
        if (tokens[i].line == line && tokens[i].column == column) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return result;
    int first_on_line = idx;
    while (first_on_line > 0 && tokens[first_on_line - 1].line == line) --first_on_line;
    if (first_on_line == idx) return result;
    const size_t line_start = tokens[idx].start - static_cast<size_t>(tokens[idx].column);
    size_t indent_end = line_start;
    while (indent_end < source.size() && (source[indent_end] == ' ' || source[indent_end] == '\t')) {
        ++indent_end;
    }
    const std::string base_indent(source.substr(line_start, indent_end - line_start));
    const bool tabs = base_indent.find('\t') != std::string::npos;
    const int levels = std::max(0, tokens[idx].depth - tokens[first_on_line].depth);
    std::string indent = base_indent;
    for (int k = 0; k < levels; ++k) indent += tabs ? "\t" : "    ";
    size_t insert_at = tokens[idx].start;
    while (insert_at > line_start && (source[insert_at - 1] == ' ' || source[insert_at - 1] == '\t')) {
        --insert_at;
    }
    result.text.erase(insert_at, tokens[idx].start - insert_at);
    result.text.insert(insert_at, "\n" + indent);
    result.changed = true;
    result.count = 1;
    return result;
}

// Quick fix for the TableOperations rows that have a safe rewrite:
// `table.insert(t, #t + 1, v)` -> `table.insert(t, v)`, and an index 0
// argument becomes 1.
FixResult fix_table_operation(std::string_view source, int line, int column,
                              std::string_view token) {
    FixResult result;
    result.text = std::string(source);
    const std::string masked = mask_strings(source);
    const std::vector<symbols::Token> tokens = symbols::tokenize(masked);
    int idx = -1;
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i) {
        if (tokens[i].line == line && tokens[i].column == column) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return result;
    if (token == "insert-zero" || token == "remove-zero" || token == "move-zero" ||
        token == "move-zero-to") {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        if (t.text != "0" && t.text != "0.0") return result;
        result.text.replace(t.start, t.end - t.start, "1");
        result.changed = true;
        result.count = 1;
        return result;
    }
    if (token == "insert-append") {
        if (tokens[static_cast<size_t>(idx)].text != "#") return result;
        int end_idx = -1;
        int depth = 0;
        for (int k = idx + 1; k < static_cast<int>(tokens.size()); ++k) {
            const std::string& s = tokens[static_cast<size_t>(k)].text;
            if (s == "(" || s == "{" || s == "[") {
                ++depth;
            } else if (s == ")" || s == "}" || s == "]") {
                if (depth == 0) break;
                --depth;
            } else if (depth == 0 && s == ",") {
                break;
            } else if (depth == 0 && s == "+" && k + 1 < static_cast<int>(tokens.size()) &&
                       tokens[static_cast<size_t>(k + 1)].text == "1") {
                end_idx = k + 1;
                break;
            }
        }
        if (end_idx < 0) return result;
        size_t from = tokens[static_cast<size_t>(idx)].start;
        size_t to = tokens[static_cast<size_t>(end_idx)].end;
        const int n = static_cast<int>(tokens.size());
        if (end_idx + 1 < n && tokens[static_cast<size_t>(end_idx + 1)].text == ",") {
            to = tokens[static_cast<size_t>(end_idx + 1)].end;
            while (to < source.size() && (source[to] == ' ' || source[to] == '\t')) ++to;
        } else if (idx > 0 && tokens[static_cast<size_t>(idx - 1)].text == ",") {
            from = tokens[static_cast<size_t>(idx - 1)].start;
        } else {
            return result;
        }
        result.text.erase(from, to - from);
        result.changed = true;
        result.count = 1;
        return result;
    }
    return result;
}

FixResult fix_replace_span(std::string_view source, int line, int column, int length,
                           std::string_view replacement) {
    FixResult result;
    result.text = std::string(source);
    if (line <= 0 || column < 0 || length <= 0 || replacement.empty()) return result;
    size_t start = 0;
    int current = 1;
    while (current < line && start < source.size()) {
        const size_t nl = source.find('\n', start);
        if (nl == std::string_view::npos) return result;
        start = nl + 1;
        ++current;
    }
    if (current != line) return result;
    const size_t at = start + static_cast<size_t>(column);
    const size_t line_end = source.find('\n', start);
    const size_t limit = line_end == std::string_view::npos ? source.size() : line_end;
    if (at + static_cast<size_t>(length) > limit) return result;
    if (source.substr(at, static_cast<size_t>(length)) == replacement) return result;
    result.text.replace(at, static_cast<size_t>(length), replacement);
    result.changed = true;
    result.count = 1;
    return result;
}

std::string api_fix_text(std::string_view source, const LintFinding& finding) {
    if (finding.suggestion.empty()) return {};
    if (finding.line <= 0 || finding.column < 0 || finding.length <= 1) return finding.suggestion;
    size_t start = 0;
    int current = 1;
    while (current < finding.line && start < source.size()) {
        const size_t nl = source.find('\n', start);
        if (nl == std::string_view::npos) return finding.suggestion;
        start = nl + 1;
        ++current;
    }
    if (current != finding.line) return finding.suggestion;
    const size_t at = start + static_cast<size_t>(finding.column);
    const size_t length = static_cast<size_t>(finding.length);
    if (at + length > source.size()) return finding.suggestion;
    const char quote = source[at];
    if ((quote == '"' || quote == '\'') && source[at + length - 1] == quote) {
        return std::string(1, quote) + finding.suggestion + std::string(1, quote);
    }
    return finding.suggestion;
}

} // namespace cae
