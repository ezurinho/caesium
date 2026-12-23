#include "common/lint.hpp"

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

// Replaces the body of every comment and string literal with spaces, so the
// scanners below only see code. Newlines stay, so line numbers hold.
std::string strip_comments_and_strings(std::string_view source) {
    std::string out(source);
    const size_t n = out.size();
    size_t i = 0;
    while (i < n) {
        const char c = out[i];
        const bool comment = c == '-' && i + 1 < n && out[i + 1] == '-';
        const bool long_open = c == '[' && i + 1 < n && (out[i + 1] == '[' || out[i + 1] == '=');
        if (comment && long_open == false) {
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
        if (long_open) {
            size_t eq = 0;
            size_t p = i + 1;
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
            continue;
        }
        ++i;
    }
    return out;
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
            result.unused += 1;
            if (result.findings.size() < kLintMaxFindings) {
                result.findings.push_back({line_of(code, decl.offset),
                    "variable '" + decl.name + "' is never used; prefix with '_' to silence",
                    LintKind::UnusedLocal, column_of(code, decl.offset),
                    static_cast<int>(decl.name.size()), decl.name});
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

} // namespace cae
