#include "common/lint.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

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
            std::string(call.item->name) + "() is deprecated; use " + call.item->replacement + "()"});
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
                    "line is longer than " + std::to_string(kLintMaxLineLength) + " characters"});
            }
        }
        if (newline == std::string::npos) break;
        line_start = newline + 1;
        ++line_number;
    }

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

} // namespace cae
