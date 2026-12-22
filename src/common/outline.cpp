#include "common/outline.hpp"

#include <cctype>

namespace cae::outline {

namespace {

bool ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool starts_with(const std::string& text, size_t at, const char* word) {
    size_t i = 0;
    while (word[i] != '\0') {
        if (at + i >= text.size() || text[at + i] != word[i]) return false;
        ++i;
    }
    return true;
}

// Parses identifier ('.' identifier | ':' identifier)* starting at `at`.
// Returns the end offset, or `at` when no identifier starts there.
size_t parse_path(const std::string& text, size_t at) {
    size_t pos = at;
    if (pos >= text.size() || !ident_start(text[pos])) return at;
    while (pos < text.size() && ident_char(text[pos])) ++pos;
    while (pos + 1 < text.size() && (text[pos] == '.' || text[pos] == ':')) {
        if (!ident_start(text[pos + 1])) break;
        ++pos;
        while (pos < text.size() && ident_char(text[pos])) ++pos;
    }
    return pos;
}

size_t skip_spaces(const std::string& text, size_t pos) {
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    return pos;
}

// Long bracket level at `at` (`[[` is 0, `[=[` is 1, ...). Returns -1
// when `at` is not a long bracket.
int long_bracket_level(const std::string& line, size_t at) {
    if (at >= line.size() || line[at] != '[') return -1;
    size_t i = at + 1;
    int level = 0;
    while (i < line.size() && line[i] == '=') {
        ++level;
        ++i;
    }
    if (i < line.size() && line[i] == '[') return level;
    return -1;
}

// True when the close (`]`, level `=` signs, `]`) is on this line at or
// after `from`.
bool has_long_close(const std::string& line, size_t from, int level) {
    const std::string closer = "]" + std::string(static_cast<size_t>(level), '=') + "]";
    return line.find(closer, from) != std::string::npos;
}

// True when what follows the parsed name is the parameter list (or, for the
// `= function` forms, a space followed by '('). A path followed by anything
// else — `function = 3`, `foo = function_call()` — is not a definition.
bool opens_params(const std::string& text, size_t pos) {
    pos = skip_spaces(text, pos);
    if (pos >= text.size()) return true; // truncated line, still a definition
    return text[pos] == '(';
}

// Matches `... = function (`. `after_eq` points just past '='.
bool function_after_equals(const std::string& text, size_t after_eq) {
    size_t pos = skip_spaces(text, after_eq);
    if (!starts_with(text, pos, "function")) return false;
    const size_t end = pos + 8;
    if (end < text.size() && ident_char(text[end])) return false;
    return opens_params(text, end);
}

} // namespace

std::vector<Symbol> scan(const std::string& text, size_t max_symbols) {
    std::vector<Symbol> out;
    if (text.empty() || max_symbols == 0) return out;

    int line_number = 0;
    size_t start = 0;
    bool in_long_comment = false;
    int long_level = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();

        const int this_line = line_number++;
        start = end + 1;

        const size_t indent = skip_spaces(line, 0);
        if (in_long_comment) {
            if (has_long_close(line, indent, long_level)) in_long_comment = false;
            continue;
        }
        if (starts_with(line, indent, "--[")) {
            // --[[ or --[==[ opens a long comment; a -- line comment does not.
            const int level = long_bracket_level(line, indent + 2);
            if (level >= 0) {
                const size_t body = indent + 4 + static_cast<size_t>(level);
                in_long_comment = !has_long_close(line, body, level);
                long_level = level;
                continue;
            }
        }
        if (indent >= line.size() || starts_with(line, indent, "--")) continue;

        Symbol symbol;
        symbol.line = this_line;

        if (starts_with(line, indent, "local")) {
            const size_t after = indent + 5;
            if (after < line.size() && !(line[after] == ' ' || line[after] == '\t')) continue;
            size_t pos = skip_spaces(line, after);
            if (starts_with(line, pos, "function") &&
                (pos + 8 >= line.size() || !ident_char(line[pos + 8]))) {
                pos = skip_spaces(line, pos + 8);
                const size_t name_end = parse_path(line, pos);
                if (name_end > pos && opens_params(line, name_end)) {
                    symbol.column = static_cast<int>(pos);
                    symbol.name = line.substr(pos, name_end - pos);
                    symbol.kind = "local function";
                }
            } else {
                const size_t name_end = parse_path(line, pos);
                if (name_end > pos) {
                    size_t eq = skip_spaces(line, name_end);
                    if (eq < line.size() && line[eq] == '=' &&
                        function_after_equals(line, eq + 1)) {
                        symbol.column = static_cast<int>(pos);
                        symbol.name = line.substr(pos, name_end - pos);
                        symbol.kind = "local function";
                    }
                }
            }
        } else if (starts_with(line, indent, "function")) {
            const size_t after = indent + 8;
            if (after >= line.size() || !(line[after] == ' ' || line[after] == '\t')) continue;
            const size_t pos = skip_spaces(line, after);
            const size_t name_end = parse_path(line, pos);
            if (name_end > pos && opens_params(line, name_end)) {
                symbol.column = static_cast<int>(pos);
                symbol.name = line.substr(pos, name_end - pos);
                symbol.kind = symbol.name.find(':') != std::string::npos ? "method" : "function";
            }
        } else {
            const size_t name_end = parse_path(line, indent);
            if (name_end > indent) {
                const size_t eq = skip_spaces(line, name_end);
                if (eq < line.size() && line[eq] == '=' &&
                    function_after_equals(line, eq + 1)) {
                    symbol.column = static_cast<int>(indent);
                    symbol.name = line.substr(indent, name_end - indent);
                    symbol.kind = symbol.name.find(':') != std::string::npos ? "method" : "function";
                }
            }
        }

        if (!symbol.name.empty()) {
            out.push_back(std::move(symbol));
            if (out.size() >= max_symbols) break;
        }
    }
    return out;
}

std::string line_preview(const std::string& text, int line, size_t max_chars) {
    if (line < 0) return {};
    int current = 0;
    size_t start = 0;
    while (current < line && start < text.size()) {
        const size_t newline = text.find('\n', start);
        if (newline == std::string::npos) return {};
        start = newline + 1;
        ++current;
    }
    if (start > text.size()) return {};
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string out = text.substr(start, end - start);
    if (!out.empty() && out.back() == '\r') out.pop_back();
    size_t begin = 0;
    while (begin < out.size() && (out[begin] == ' ' || out[begin] == '\t')) ++begin;
    out.erase(0, begin);
    while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back();
    if (max_chars > 0 && out.size() > max_chars) {
        out.resize(max_chars);
        // Do not cut an UTF-8 sequence in half.
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
            out.pop_back();
        }
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80) != 0) out.pop_back();
        out += "...";
    }
    return out;
}

} // namespace cae::outline
