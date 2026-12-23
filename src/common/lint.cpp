#include "common/lint.hpp"

#include "common/symbols.hpp"
#include "common/roblox_api.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <unordered_map>

namespace cae {

namespace {

bool is_ident_char(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

// True when `text` at `at` starts a long bracket with `eq` equals signs:
// `[` `=`{eq} `[` when opening, `]` `=`{eq} `]` when closing.
bool long_bracket_at(const std::string& text, size_t at, size_t eq, char edge) {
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
                 std::string token) {
    if (result.findings.size() >= kLintMaxFindings) return;
    result.findings.push_back({line, std::move(text), kind, column, length, std::move(token)});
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

bool is_roblox_type_name(const std::string& name) {
    static const char* const kList[] = {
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
    for (const char* item : kList) {
        if (name == item) return true;
    }
    return roblox_api::is_class(name) || roblox_api::is_enum(name);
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
    auto flag = [&](int idx, const std::string& message, const std::string& token) {
        const symbols::Token& t = tokens[static_cast<size_t>(idx)];
        const size_t len = string_literal_length(source, t.start);
        result.unknown_type += 1;
        add_finding(result, t.line, message, LintKind::UnknownType, t.column,
                    static_cast<int>(len == 0 ? 1 : len), token);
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
                    flag(i, "unknown type '" + value + "'", value);
                }
            } else if (!is_primitive_type_name(value)) {
                flag(i, "unknown type '" + value + "' (expected a primitive type)", value);
            }
            continue;
        }
        if (i >= 2 && tokens[i - 1].text == "(" && tokens[i - 2].ident) {
            const std::string& fn = tokens[i - 2].text;
            const bool member_call =
                i >= 3 && (tokens[i - 3].text == "." || tokens[i - 3].text == ":");
            if (fn == "new" && member_call && i >= 4 && tokens[i - 4].text == "Instance") {
                if (!roblox_api::is_class(value)) {
                    flag(i, "unknown class '" + value + "'", value);
                } else if (!roblox_api::is_creatable(value)) {
                    flag(i, "class '" + value + "' cannot be created with Instance.new", value);
                }
            } else if (fn == "IsA" && member_call) {
                if (!roblox_api::is_class(value)) flag(i, "unknown class '" + value + "'", value);
            } else if (fn == "GetService" && member_call) {
                if (!roblox_api::is_class(value)) {
                    flag(i, "unknown service '" + value + "'", value);
                } else if (!roblox_api::is_service(value)) {
                    flag(i, "'" + value + "' is not a service", value);
                }
            }
        }
    }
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

} // namespace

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

} // namespace cae
