#include "common/type_defs.hpp"

#include "common/complete.hpp"
#include "common/symbols.hpp"

#include <cctype>
#include <cstring>
#include <map>
#include <set>

namespace cae::typedefs {
namespace {

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

std::string trimmed_line(const std::string& text, int line) {
    if (line <= 0) return {};
    size_t start = 0;
    int current = 1;
    while (current < line && start < text.size()) {
        const size_t nl = text.find('\n', start);
        if (nl == std::string::npos) return {};
        start = nl + 1;
        ++current;
    }
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t')) ++start;
    while (end > start &&
           (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) {
        --end;
    }
    return text.substr(start, end - start);
}

// Reads a type name starting at token `at`: `{` -> table, `(` -> function,
// `Foo` or `Types.Foo` (last segment), skipping `<...>` and `?`.
std::string read_type_name(const std::vector<symbols::Token>& toks, size_t at) {
    if (at >= toks.size()) return {};
    const symbols::Token& t = toks[at];
    if (t.text == "{") return "table";
    if (t.text == "(") return "function";
    if (!t.ident) return {};
    std::string name = t.text;
    size_t i = at + 1;
    while (i + 1 < toks.size() && toks[i].text == "." && toks[i + 1].ident) {
        name = toks[i + 1].text;
        i += 2;
    }
    if (i < toks.size() && toks[i].text == "<") {
        int depth = 1;
        ++i;
        while (i < toks.size() && depth > 0) {
            if (toks[i].text == "<") {
                ++depth;
            } else if (toks[i].text == ">") {
                --depth;
            }
            ++i;
        }
    }
    if (i < toks.size() && toks[i].text == "?") ++i;
    return name;
}

std::string annotation_after(const std::vector<symbols::Token>& toks, int di) {
    if (di < 0 || di + 1 >= static_cast<int>(toks.size())) return {};
    if (toks[static_cast<size_t>(di) + 1].text != ":") return {};
    return read_type_name(toks, static_cast<size_t>(di) + 2);
}

std::string return_type_after(const std::vector<symbols::Token>& toks, int di) {
    size_t i = static_cast<size_t>(di) + 1;
    while (i < toks.size() && toks[i].text != "(") {
        if (toks[i].text == "=" || toks[i].text == "end") return {};
        ++i;
    }
    if (i >= toks.size()) return {};
    int depth = 0;
    for (; i < toks.size(); ++i) {
        if (toks[i].text == "(") {
            ++depth;
        } else if (toks[i].text == ")") {
            --depth;
            if (depth == 0) {
                ++i;
                break;
            }
        }
    }
    if (i < toks.size() && toks[i].text == ":") return read_type_name(toks, i + 1);
    return {};
}

bool starts_word(const std::string& rhs, const char* word) {
    const size_t n = std::strlen(word);
    if (rhs.compare(0, n, word) != 0) return false;
    return rhs.size() == n || !is_word_char(rhs[n]);
}

bool exact_word(const std::string& rhs, const char* word) {
    const size_t n = std::strlen(word);
    if (rhs.compare(0, n, word) != 0) return false;
    if (rhs.size() == n) return true;
    const char next = rhs[n];
    return next == ' ' || next == '\t' || next == '\r';
}

bool has_comparison(const std::string& rhs) {
    char quote = 0;
    for (size_t i = 0; i < rhs.size(); ++i) {
        const char c = rhs[i];
        if (quote != 0) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        if (c == '-' && i + 1 < rhs.size() && rhs[i + 1] == '-') break;
        if (c == '=' && i + 1 < rhs.size() && rhs[i + 1] == '=') return true;
        if (c == '~' && i + 1 < rhs.size() && rhs[i + 1] == '=') return true;
        if ((c == '<' || c == '>') && i + 1 < rhs.size() && rhs[i + 1] == '=') return true;
        if ((c == '<' || c == '>') && i > 0 && i + 1 < rhs.size() && rhs[i - 1] == ' ' &&
            rhs[i + 1] == ' ') {
            return true;
        }
    }
    return false;
}

std::string infer_from_line(const std::string& line, const std::string& name,
                            const std::string& kind) {
    if (kind == "for") {
        size_t at = 0;
        while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) ++at;
        if (line.compare(at, 3, "for") == 0) {
            at += 3;
            while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) ++at;
            if (line.compare(at, name.size(), name) == 0) {
                at += name.size();
                while (at < line.size() && std::isspace(static_cast<unsigned char>(line[at]))) ++at;
                if (at < line.size() && line[at] == '=') return "number";
            }
        }
        return {};
    }
    size_t at = 0;
    while (true) {
        at = line.find(name, at);
        if (at == std::string::npos) return {};
        const bool left_ok = at == 0 || !is_word_char(line[at - 1]);
        const size_t after = at + name.size();
        const bool right_ok = after >= line.size() || !is_word_char(line[after]);
        if (left_ok && right_ok) break;
        at = after;
    }
    size_t cursor = at + name.size();
    while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
    if (cursor >= line.size() || line[cursor] != '=') return {};
    if (cursor + 1 < line.size() && line[cursor + 1] == '=') return {};
    ++cursor;
    while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
    if (cursor >= line.size()) return {};
    const std::string rhs = line.substr(cursor);
    if (rhs[0] == '"' || rhs[0] == '\'') return "string";
    if (rhs.compare(0, 2, "[[") == 0) return "string";
    if (std::isdigit(static_cast<unsigned char>(rhs[0])) ||
        (rhs[0] == '-' && rhs.size() > 1 && std::isdigit(static_cast<unsigned char>(rhs[1]))) ||
        rhs[0] == '#') {
        return "number";
    }
    if (starts_word(rhs, "true") || starts_word(rhs, "false")) return "boolean";
    if (rhs[0] == '{') return "table";
    if (starts_word(rhs, "function")) return "function";
    if (starts_word(rhs, "not")) return "boolean";
    if (rhs.compare(0, 9, "tostring(") == 0) return "string";
    if (rhs.compare(0, 14, "string.format(") == 0 || rhs.compare(0, 11, "string.rep(") == 0 ||
        rhs.compare(0, 11, "string.sub(") == 0 || rhs.compare(0, 13, "string.upper(") == 0 ||
        rhs.compare(0, 13, "string.lower(") == 0) {
        return "string";
    }
    if (rhs.compare(0, 5, "math.") == 0) return "number";
    if (rhs.compare(0, 9, "os.clock(") == 0 || rhs.compare(0, 8, "os.time(") == 0 ||
        rhs.compare(0, 5, "tick(") == 0 || rhs.compare(0, 5, "time(") == 0) {
        return "number";
    }
    if (rhs.compare(0, 7, "typeof(") == 0 || rhs.compare(0, 5, "type(") == 0) return "string";
    if (exact_word(rhs, "game")) return "DataModel";
    if (exact_word(rhs, "workspace")) return "Workspace";
    if (exact_word(rhs, "script")) return "Instance";
    if (has_comparison(rhs)) return "boolean";
    return {};
}

} // namespace

bool is_builtin(const std::string& name) {
    static const std::set<std::string> names = {
        "any", "unknown", "never", "nil", "boolean", "number", "string",
        "table", "function", "thread", "buffer", "vector", "userdata",
    };
    return names.count(name) != 0;
}

std::vector<Alias> aliases(const std::string& text) {
    std::vector<Alias> out;
    const std::vector<symbols::Token> toks = symbols::tokenize(text);
    for (size_t i = 0; i + 1 < toks.size(); ++i) {
        const symbols::Token& t = toks[i];
        if (t.text != "type" || t.member) continue;
        const symbols::Token& name = toks[i + 1];
        if (!name.ident) continue;
        size_t j = i + 2;
        if (j < toks.size() && toks[j].text == "<") {
            int depth = 1;
            ++j;
            while (j < toks.size() && depth > 0) {
                if (toks[j].text == "<") {
                    ++depth;
                } else if (toks[j].text == ">") {
                    --depth;
                }
                ++j;
            }
        }
        if (j >= toks.size() || toks[j].text != "=") continue;
        Alias alias;
        alias.name = name.text;
        alias.line = name.line;
        alias.column = name.column;
        alias.preview = trimmed_line(text, name.line);
        out.push_back(std::move(alias));
    }
    return out;
}

TypeInfo type_at(const std::string& text, size_t offset) {
    TypeInfo info;
    const std::vector<symbols::Token> toks = symbols::tokenize(text);
    const int idx = symbols::token_index_at(toks, offset);
    if (idx < 0) return info;
    const symbols::Token& tok = toks[static_cast<size_t>(idx)];
    if (!tok.ident) return info;
    info.found = true;
    info.symbol = tok.text;

    for (const Alias& a : aliases(text)) {
        if (a.line == tok.line && a.column == tok.column) {
            info.type_name = a.name;
            return info;
        }
    }

    const symbols::Declaration decl = symbols::declaration_at(text, offset);
    if (!decl.valid()) return info;
    int di = -1;
    for (size_t i = 0; i < toks.size(); ++i) {
        if (toks[i].start == decl.offset) {
            di = static_cast<int>(i);
            break;
        }
    }
    if (di >= 0) {
        const std::string annotated = annotation_after(toks, di);
        if (!annotated.empty()) {
            info.type_name = annotated;
            return info;
        }
        if (decl.kind == "function" || decl.kind == "local function" || decl.kind == "method") {
            const std::string ret = return_type_after(toks, di);
            if (!ret.empty()) {
                info.type_name = ret;
                return info;
            }
        }
    }
    const std::map<std::string, std::string> hints = complete::type_hints(text);
    const auto it = hints.find(decl.name);
    if (it != hints.end() && !it->second.empty()) {
        info.type_name = it->second;
        return info;
    }
    const std::string line = trimmed_line(text, decl.line);
    info.type_name = infer_from_line(line, decl.name, decl.kind);
    return info;
}

TypeInfo resolve(const std::string& text, size_t offset) {
    TypeInfo info = type_at(text, offset);
    if (!info.found || info.type_name.empty()) return info;
    if (is_builtin(info.type_name)) {
        info.builtin = true;
        return info;
    }
    for (const Alias& a : aliases(text)) {
        if (a.name == info.type_name) {
            info.alias = true;
            info.alias_line = a.line;
            info.alias_column = a.column;
            info.alias_preview = a.preview;
            break;
        }
    }
    return info;
}

} // namespace cae::typedefs
