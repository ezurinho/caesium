#include "common/symbols.hpp"

#include <algorithm>
#include <cstring>

namespace cae::symbols {
namespace {

bool is_ident_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ident_char(char c) { return is_ident_start(c) || (c >= '0' && c <= '9'); }

bool is_keyword(const std::string& s) {
    static const char* const kWords[] = {
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
        "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then",
        "true", "until", "while"};
    for (const char* w : kWords) {
        if (s == w) return true;
    }
    return false;
}

// End offset of a long bracket that starts at `at` (`[`, `=`*, `[`), or `at`
// when the text there is not a long bracket.
size_t long_bracket_end(const std::string& text, size_t at) {
    size_t i = at + 1;
    size_t level = 0;
    while (i < text.size() && text[i] == '=') {
        ++level;
        ++i;
    }
    if (i >= text.size() || text[i] != '[') return at;
    ++i;
    while (i < text.size()) {
        if (text[i] == ']') {
            size_t j = i + 1;
            size_t lv = 0;
            while (j < text.size() && text[j] == '=') {
                ++lv;
                ++j;
            }
            if (lv == level && j < text.size() && text[j] == ']') return j + 1;
        }
        ++i;
    }
    return text.size();
}


std::string trim_text(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    size_t at = 0;
    while (at <= text.size()) {
        const size_t nl = text.find('\n', at);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(at));
            break;
        }
        lines.push_back(text.substr(at, nl - at));
        at = nl + 1;
    }
    return lines;
}

std::string line_preview(const std::string& text, int line) {
    size_t start = 0;
    int cur = 1;
    while (cur < line && start < text.size()) {
        const size_t nl = text.find('\n', start);
        if (nl == std::string::npos) break;
        start = nl + 1;
        ++cur;
    }
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r')) ++start;
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) --end;
    std::string out = text.substr(start, end - start);
    if (out.size() > 80) out = out.substr(0, 77) + "...";
    return out;
}

bool is_expr_prev(const std::string& s) {
    static const char* const kPrev[] = {
        "=", ",", "(", "[", "{", "return", "and", "or", "not", "..", "+", "-", "*",
        "/", "%", "^", "==", "~=", "<", ">", "<=", ">=", "#", "?", ":", "::", "->",
        "|", "&"};
    for (const char* p : kPrev) {
        if (s == p) return true;
    }
    return false;
}

void parse_params(const std::vector<Token>& tokens, int open, std::vector<Declaration>& decls,
                  std::vector<int>& decl_token) {
    const int n = static_cast<int>(tokens.size());
    if (open < 0 || open >= n || tokens[open].text != "(") return;
    int i = open + 1;
    while (i < n) {
        const Token& t = tokens[i];
        if (t.text == ")") break;
        if (t.text == ",") {
            ++i;
            continue;
        }
        if (t.text == "...") {
            ++i;
            if (i < n && tokens[i].text == ":") {
                ++i;
                int nest = 0;
                while (i < n) {
                    const std::string& s = tokens[i].text;
                    if (s == "(" || s == "{" || s == "[" || s == "<") {
                        ++nest;
                    } else if (s == ")" || s == "}" || s == "]" || s == ">") {
                        if (nest == 0) break;
                        --nest;
                    } else if (s == "," && nest == 0) {
                        break;
                    }
                    ++i;
                }
            }
            continue;
        }
        if (t.ident) {
            Declaration d;
            d.name = t.text;
            d.line = t.line;
            d.column = t.column;
            d.length = static_cast<int>(t.text.size());
            d.offset = t.start;
            d.depth = t.depth;
            d.kind = "parameter";
            decls.push_back(d);
            decl_token.push_back(i);
            ++i;
            if (i < n && tokens[i].text == ":") {
                ++i;
                int nest = 0;
                while (i < n) {
                    const std::string& s = tokens[i].text;
                    if (s == "(" || s == "{" || s == "[" || s == "<") {
                        ++nest;
                    } else if (s == ")" || s == "}" || s == "]" || s == ">") {
                        if (nest == 0) break;
                        --nest;
                    } else if (s == "," && nest == 0) {
                        break;
                    }
                    ++i;
                }
            }
            continue;
        }
        ++i;
    }
}

void parse_local(const std::vector<Token>& tokens, int local_idx, std::vector<Declaration>& decls,
                 std::vector<int>& decl_token) {
    const int n = static_cast<int>(tokens.size());
    int i = local_idx + 1;
    if (i >= n) return;
    if (tokens[i].text == "function") {
        if (i + 1 < n && tokens[i + 1].ident) {
            const Token& name = tokens[i + 1];
            Declaration d;
            d.name = name.text;
            d.line = name.line;
            d.column = name.column;
            d.length = static_cast<int>(name.text.size());
            d.offset = name.start;
            d.depth = tokens[local_idx].depth;
            d.kind = "local function";
            decls.push_back(d);
            decl_token.push_back(i + 1);
            if (i + 2 < n && tokens[i + 2].text == "(") {
                parse_params(tokens, i + 2, decls, decl_token);
            }
        }
        return;
    }
    while (i < n) {
        if (!tokens[i].ident) break;
        const Token& name = tokens[i];
        Declaration d;
        d.name = name.text;
        d.line = name.line;
        d.column = name.column;
        d.length = static_cast<int>(name.text.size());
        d.offset = name.start;
        d.depth = tokens[local_idx].depth;
        d.kind = "local";
        decls.push_back(d);
        decl_token.push_back(i);
        ++i;
        if (i < n && tokens[i].text == "<") {
            while (i < n && tokens[i].text != ">") ++i;
            if (i < n) ++i;
        }
        if (i < n && tokens[i].text == ":") {
            ++i;
            int nest = 0;
            while (i < n) {
                const std::string& s = tokens[i].text;
                if (s == "(" || s == "{" || s == "[" || s == "<") {
                    ++nest;
                } else if (s == ")" || s == "}" || s == "]" || s == ">") {
                    if (nest == 0) break;
                    --nest;
                } else if (nest == 0 && (s == "," || s == "=")) {
                    break;
                } else if (nest == 0 && tokens[i].line > tokens[i - 1].line) {
                    break;
                }
                ++i;
            }
        }
        if (i < n && tokens[i].text == ",") {
            ++i;
            continue;
        }
        break;
    }
}

void parse_function(const std::vector<Token>& tokens, int fn_idx, std::vector<Declaration>& decls,
                    std::vector<int>& decl_token) {
    const int n = static_cast<int>(tokens.size());
    int i = fn_idx + 1;
    if (i >= n) return;
    if (tokens[i].ident) {
        int name_idx = i;
        std::string kind = "function";
        ++i;
        while (i + 1 < n && (tokens[i].text == "." || tokens[i].text == ":") &&
               tokens[i + 1].ident) {
            if (tokens[i].text == ":") kind = "method";
            name_idx = i + 1;
            i += 2;
        }
        const Token& name = tokens[name_idx];
        Declaration d;
        d.name = name.text;
        d.line = name.line;
        d.column = name.column;
        d.length = static_cast<int>(name.text.size());
        d.offset = name.start;
        d.depth = tokens[fn_idx].depth;
        d.kind = kind;
        decls.push_back(d);
        decl_token.push_back(name_idx);
        if (i < n && tokens[i].text == "(") parse_params(tokens, i, decls, decl_token);
        return;
    }
    if (tokens[i].text == "(") parse_params(tokens, i, decls, decl_token);
}

void parse_for(const std::vector<Token>& tokens, int for_idx, std::vector<Declaration>& decls,
               std::vector<int>& decl_token) {
    const int n = static_cast<int>(tokens.size());
    int i = for_idx + 1;
    while (i < n) {
        if (!tokens[i].ident) break;
        const Token& name = tokens[i];
        Declaration d;
        d.name = name.text;
        d.line = name.line;
        d.column = name.column;
        d.length = static_cast<int>(name.text.size());
        d.offset = name.start;
        d.depth = name.depth;
        d.kind = "for";
        decls.push_back(d);
        decl_token.push_back(i);
        ++i;
        if (i < n && tokens[i].text == ":") {
            ++i;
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
                }
                ++i;
            }
        }
        if (i < n && tokens[i].text == ",") {
            ++i;
            continue;
        }
        break;
    }
}

void scan_declarations(const std::vector<Token>& tokens, std::vector<Declaration>& decls,
                       std::vector<int>& decl_token) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        const Token& t = tokens[i];
        if (t.text == "local") {
            parse_local(tokens, i, decls, decl_token);
        } else if (t.text == "function") {
            if (i > 0 && tokens[i - 1].text == "local") continue;
            parse_function(tokens, i, decls, decl_token);
        } else if (t.text == "for") {
            parse_for(tokens, i, decls, decl_token);
        }
    }
}

bool visible(const std::vector<Token>& tokens, int from_idx, int to_idx, int depth) {
    for (int j = from_idx + 1; j <= to_idx; ++j) {
        if (tokens[j].depth < depth) return false;
    }
    return true;
}

bool is_field_key(const std::vector<Token>& tokens, int i) {
    if (i <= 0 || i + 1 >= static_cast<int>(tokens.size())) return false;
    if (tokens[i + 1].text != "=") return false;
    const std::string& prev = tokens[i - 1].text;
    return prev == "{" || prev == ",";
}

int find_decl_token(const std::vector<Token>& tokens, size_t offset) {
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i) {
        if (tokens[i].start == offset) return i;
    }
    return -1;
}

} // namespace

bool valid_identifier(const std::string& name) {
    if (name.empty()) return false;
    if (!is_ident_start(name[0])) return false;
    for (const char c : name) {
        if (!is_ident_char(c)) return false;
    }
    return !is_keyword(name);
}

std::vector<Token> tokenize(const std::string& text) {
    std::vector<Token> out;
    size_t i = 0;
    int line = 1;
    size_t line_start = 0;
    int depth = 0;
    bool pending_do = false;
    auto push = [&](size_t start, size_t end, bool ident) {
        Token t;
        t.text = text.substr(start, end - start);
        t.start = start;
        t.end = end;
        t.line = line;
        t.column = static_cast<int>(start - line_start);
        t.depth = depth;
        t.ident = ident;
        t.member = !out.empty() && (out.back().text == "." || out.back().text == ":");
        out.push_back(std::move(t));
    };
    auto advance_lines = [&](size_t from, size_t to) {
        for (size_t k = from; k < to && k < text.size(); ++k) {
            if (text[k] == '\n') {
                ++line;
                line_start = k + 1;
            }
        }
    };
    while (i < text.size()) {
        const char c = text[i];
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
        if (c == '-' && i + 1 < text.size() && text[i + 1] == '-') {
            size_t j = i + 2;
            if (j < text.size() && text[j] == '[') {
                const size_t end = long_bracket_end(text, j);
                if (end > j) {
                    advance_lines(i, end);
                    i = end;
                    continue;
                }
            }
            while (j < text.size() && text[j] != '\n') ++j;
            i = j;
            continue;
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < text.size() && text[j] != '\n') {
                if (text[j] == '\\' && j + 1 < text.size()) {
                    j += 2;
                    continue;
                }
                if (text[j] == c) {
                    ++j;
                    break;
                }
                ++j;
            }
            advance_lines(i, j);
            i = j;
            continue;
        }
        if (c == '[') {
            const size_t end = long_bracket_end(text, i);
            if (end > i) {
                advance_lines(i, end);
                i = end;
                continue;
            }
        }
        if (is_ident_start(c)) {
            size_t j = i + 1;
            while (j < text.size() && is_ident_char(text[j])) ++j;
            const std::string word = text.substr(i, j - i);
            const bool ident = !is_keyword(word);
            push(i, j, ident);
            if (word == "function") {
                ++depth;
            } else if (word == "if") {
                bool stmt = true;
                if (out.size() >= 2 && is_expr_prev(out[out.size() - 2].text)) stmt = false;
                if (stmt) ++depth;
            } else if (word == "for" || word == "while") {
                ++depth;
                pending_do = true;
            } else if (word == "do") {
                if (pending_do) {
                    pending_do = false;
                } else {
                    ++depth;
                }
            } else if (word == "repeat") {
                ++depth;
            } else if (word == "end" || word == "until") {
                if (depth > 0) --depth;
            }
            i = j;
            continue;
        }
        if ((c >= '0' && c <= '9') ||
            (c == '.' && i + 1 < text.size() && text[i + 1] >= '0' && text[i + 1] <= '9')) {
            size_t j = i + 1;
            while (j < text.size()) {
                const char d = text[j];
                if ((d >= '0' && d <= '9') || (d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z') ||
                    d == '_' || d == '.') {
                    ++j;
                    continue;
                }
                if ((d == '+' || d == '-') && j > i && (text[j - 1] == 'e' || text[j - 1] == 'E')) {
                    ++j;
                    continue;
                }
                break;
            }
            push(i, j, false);
            i = j;
            continue;
        }
        static const char* const kOps[] = {"...", "..=", "..", "::", "==", "~=", "<=", ">=",
                                           "+=",  "-=",  "*=", "/=", "%=", "^=", "//=", "//",
                                           "<<",  ">>",  "->"};
        size_t len = 1;
        for (const char* op : kOps) {
            const size_t n = std::strlen(op);
            if (i + n <= text.size() && text.compare(i, n, op) == 0) {
                len = n;
                break;
            }
        }
        push(i, i + len, false);
        i += len;
    }
    return out;
}

int token_index_at(const std::vector<Token>& tokens, size_t offset) {
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i) {
        if (offset >= tokens[i].start && offset < tokens[i].end) return i;
    }
    for (int i = 0; i < static_cast<int>(tokens.size()); ++i) {
        if (tokens[i].ident && offset == tokens[i].end) return i;
    }
    return -1;
}

Declaration declaration_at(const std::string& text, size_t offset) {
    const std::vector<Token> tokens = tokenize(text);
    const int idx = token_index_at(tokens, offset);
    if (idx < 0 || !tokens[idx].ident) return {};
    std::vector<Declaration> decls;
    std::vector<int> decl_token;
    scan_declarations(tokens, decls, decl_token);
    const Token& tok = tokens[idx];
    for (size_t d = 0; d < decls.size(); ++d) {
        if (decls[d].offset == tok.start) return decls[d];
    }
    if (tok.member) {
        for (size_t d = 0; d < decls.size(); ++d) {
            if (decls[d].name == tok.text &&
                (decls[d].kind == "function" || decls[d].kind == "method")) {
                return decls[d];
            }
        }
        return {};
    }
    int best = -1;
    for (size_t d = 0; d < decls.size(); ++d) {
        if (decls[d].name != tok.text) continue;
        const int di = decl_token[d];
        if (di > idx) continue;
        if (!visible(tokens, di, idx, decls[d].depth)) continue;
        if (best < 0 || di > decl_token[best]) best = static_cast<int>(d);
    }
    if (best >= 0) return decls[static_cast<size_t>(best)];
    for (size_t d = 0; d < decls.size(); ++d) {
        if (decls[d].name == tok.text && decls[d].kind == "function" && decl_token[d] > idx) {
            return decls[d];
        }
    }
    return {};
}

std::vector<Reference> references_of(const std::string& text, const Declaration& decl) {
    std::vector<Reference> out;
    if (!decl.valid()) return out;
    const std::vector<Token> tokens = tokenize(text);
    const int decl_idx = find_decl_token(tokens, decl.offset);
    if (decl_idx < 0) return out;
    std::vector<Declaration> decls;
    std::vector<int> decl_token;
    scan_declarations(tokens, decls, decl_token);
    const bool member_symbol = tokens[decl_idx].member;
    auto add = [&](int i, bool is_decl) {
        Reference r;
        r.line = tokens[i].line;
        r.column = tokens[i].column;
        r.length = static_cast<int>(tokens[i].text.size());
        r.offset = tokens[i].start;
        r.declaration = is_decl;
        r.preview = line_preview(text, tokens[i].line);
        out.push_back(r);
    };
    add(decl_idx, true);
    for (int i = decl_idx + 1; i < static_cast<int>(tokens.size()); ++i) {
        const Token& t = tokens[i];
        if (member_symbol) {
            if (t.ident && t.member && t.text == decl.name) add(i, false);
            continue;
        }
        if (t.depth < decl.depth) break;
        if (!t.ident || t.text != decl.name) continue;
        if (t.member) continue;
        bool other_decl = false;
        for (size_t d = 0; d < decls.size(); ++d) {
            if (decls[d].offset == t.start) {
                other_decl = true;
                break;
            }
        }
        if (other_decl) break;
        if (is_field_key(tokens, i)) continue;
        add(i, false);
    }
    return out;
}

RenameResult rename_symbol(const std::string& text, const Declaration& decl,
                           const std::string& new_name) {
    RenameResult result;
    result.text = text;
    if (new_name.empty()) {
        result.error = "enter a name";
        return result;
    }
    if (is_keyword(new_name)) {
        result.error = "that name is a keyword";
        return result;
    }
    if (!valid_identifier(new_name)) {
        result.error = "not a valid name";
        return result;
    }
    if (!decl.valid()) {
        result.error = "no symbol under the cursor";
        return result;
    }
    if (new_name == decl.name) return result;
    const std::vector<Reference> refs = references_of(text, decl);
    if (refs.empty()) {
        result.error = "nothing to rename";
        return result;
    }
    std::string out = text;
    for (size_t k = refs.size(); k-- > 0;) {
        out.replace(refs[k].offset, static_cast<size_t>(refs[k].length), new_name);
    }
    result.text = std::move(out);
    result.count = static_cast<int>(refs.size());
    return result;
}


std::string doc_comment_above(const std::string& text, int line) {
    if (line <= 1) return "";
    const std::vector<std::string> lines = split_lines(text);
    const int above = line - 2;
    if (above < 0 || above >= static_cast<int>(lines.size())) return "";
    const std::string prev = trim_text(lines[static_cast<size_t>(above)]);
    if (!prev.empty() && prev.back() == ']') {
        size_t i = prev.size() - 1;
        size_t level = 0;
        while (i > 0 && prev[i - 1] == '=') {
            --i;
            ++level;
        }
        if (i > 0 && prev[i - 1] == ']') {
            const std::string open_marker = "--[" + std::string(level, '=') + "[";
            const std::string close_marker = "]" + std::string(level, '=') + "]";
            for (int k = above; k >= 0; --k) {
                const std::string row = trim_text(lines[static_cast<size_t>(k)]);
                const size_t open = row.find(open_marker);
                if (open == std::string::npos) continue;
                std::vector<std::string> parts;
                if (k == above) {
                    const size_t close = row.rfind(close_marker);
                    if (close == std::string::npos || close < open + open_marker.size()) return "";
                    parts.push_back(trim_text(row.substr(open + open_marker.size(),
                                                         close - open - open_marker.size())));
                } else {
                    parts.push_back(trim_text(row.substr(open + open_marker.size())));
                    for (int m = k + 1; m < above; ++m) {
                        parts.push_back(trim_text(lines[static_cast<size_t>(m)]));
                    }
                    const size_t close = prev.rfind(close_marker);
                    if (close == std::string::npos) return "";
                    parts.push_back(trim_text(prev.substr(0, close)));
                }
                std::string out;
                for (const std::string& part : parts) {
                    if (part.empty()) continue;
                    if (!out.empty()) out += '\n';
                    out += part;
                }
                return out;
            }
        }
    }
    std::vector<std::string> docs;
    for (int k = above; k >= 0; --k) {
        const std::string row = trim_text(lines[static_cast<size_t>(k)]);
        if (row.size() < 3 || row.compare(0, 3, "---") != 0) break;
        if (row.size() > 3 && row[3] == '-') break;
        std::string body = row.substr(3);
        if (!body.empty() && (body[0] == ' ' || body[0] == '\t')) body.erase(0, 1);
        docs.push_back(body);
    }
    std::string out;
    for (size_t k = docs.size(); k-- > 0;) {
        if (!out.empty()) out += '\n';
        out += docs[k];
    }
    return out;
}

std::string hover_text(const std::string& text, size_t offset) {
    const Declaration decl = declaration_at(text, offset);
    if (!decl.valid()) return "";
    std::string out = decl.kind + " '" + decl.name + "' \xc2\xb7 line " + std::to_string(decl.line);
    const std::string preview = line_preview(text, decl.line);
    if (!preview.empty()) out += "\n" + preview;
    std::string doc = doc_comment_above(text, decl.line);
    if (doc.size() > 400) doc = doc.substr(0, 397) + "...";
    if (!doc.empty()) out += "\n\n" + doc;
    return out;
}

} // namespace cae::symbols
