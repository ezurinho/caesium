#include "common/workspace_symbols.hpp"

#include "common/outline.hpp"
#include "common/symbols.hpp"

#include <algorithm>
#include <cctype>

namespace cae::wsym {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

void add_symbol(std::vector<Symbol>& out, size_t limit, int tab, const std::string& text,
                const symbols::Token& token, const std::string& name, const std::string& kind) {
    if (out.size() >= limit) return;
    Symbol s;
    s.tab = tab;
    s.line = token.line;
    s.column = token.column;
    s.name = name;
    s.kind = kind;
    s.preview = outline::line_preview(text, token.line - 1, 60);
    out.push_back(std::move(s));
}

// Skips a type annotation after `:` and stops on the next `,` or `=` at the
// top level of the annotation.
int skip_type(const std::vector<symbols::Token>& tokens, int k) {
    const int n = static_cast<int>(tokens.size());
    int nest = 0;
    while (k < n) {
        const std::string& s = tokens[k].text;
        if (s == "{" || s == "(" || s == "[" || s == "<") {
            ++nest;
        } else if (s == "}" || s == ")" || s == "]" || s == ">") {
            if (nest == 0) return k;
            --nest;
        } else if (nest == 0 && (s == "," || s == "=")) {
            return k;
        } else if (nest == 0 && !tokens[k].ident &&
                   (s == "local" || s == "function" || s == "if" || s == "for" || s == "while" ||
                    s == "return" || s == "end" || s == "do" || s == "then")) {
            return k;
        }
        ++k;
    }
    return k;
}

void collect_locals(const std::vector<symbols::Token>& tokens, int i, int tab,
                    const std::string& text, std::vector<Symbol>& out, size_t limit) {
    const int n = static_cast<int>(tokens.size());
    int k = i + 1;
    if (k >= n) return;
    if (tokens[k].text == "function") {
        if (k + 1 < n && tokens[k + 1].ident) {
            add_symbol(out, limit, tab, text, tokens[k + 1], tokens[k + 1].text, "local function");
        }
        return;
    }
    while (k < n && out.size() < limit) {
        if (tokens[k].text == "<") {
            while (k < n && tokens[k].text != ">") ++k;
            if (k < n) ++k;
            continue;
        }
        if (!tokens[k].ident) break;
        add_symbol(out, limit, tab, text, tokens[k], tokens[k].text, "local");
        ++k;
        if (k < n && tokens[k].text == ":") {
            ++k;
            k = skip_type(tokens, k);
        }
        if (k < n && tokens[k].text == ",") {
            ++k;
            continue;
        }
        break;
    }
}

void collect_function(const std::vector<symbols::Token>& tokens, int i, int tab,
                      const std::string& text, std::vector<Symbol>& out, size_t limit) {
    const int n = static_cast<int>(tokens.size());
    int k = i + 1;
    if (k >= n || !tokens[k].ident) return;
    const symbols::Token& first = tokens[k];
    std::string name = first.text;
    std::string kind = "function";
    ++k;
    while (k + 1 < n && (tokens[k].text == "." || tokens[k].text == ":") && tokens[k + 1].ident) {
        if (tokens[k].text == ":") kind = "method";
        name += tokens[k].text + tokens[k + 1].text;
        k += 2;
    }
    add_symbol(out, limit, tab, text, first, name, kind);
}

void collect_for(const std::vector<symbols::Token>& tokens, int i, int tab,
                 const std::string& text, std::vector<Symbol>& out, size_t limit) {
    const int n = static_cast<int>(tokens.size());
    int k = i + 1;
    while (k < n && out.size() < limit) {
        if (!tokens[k].ident) break;
        add_symbol(out, limit, tab, text, tokens[k], tokens[k].text, "for");
        ++k;
        if (k < n && tokens[k].text == ",") {
            ++k;
            continue;
        }
        break;
    }
}

bool word_start(const std::string& name, const std::string& query) {
    size_t at = name.find(query);
    while (at != std::string::npos) {
        if (at == 0) return true;
        const char prev = name[at - 1];
        if (prev == '_' || prev == '.' || prev == ':') return true;
        at = name.find(query, at + 1);
    }
    return false;
}

} // namespace

std::vector<Symbol> collect(const std::vector<TabText>& tabs, size_t limit) {
    std::vector<Symbol> out;
    for (size_t t = 0; t < tabs.size() && out.size() < limit; ++t) {
        const std::vector<symbols::Token> tokens = symbols::tokenize(tabs[t].text);
        const int n = static_cast<int>(tokens.size());
        for (int i = 0; i < n && out.size() < limit; ++i) {
            const symbols::Token& tok = tokens[i];
            if (tok.ident) continue;
            if (tok.text == "local") {
                collect_locals(tokens, i, static_cast<int>(t), tabs[t].text, out, limit);
            } else if (tok.text == "function") {
                if (i > 0 && tokens[i - 1].text == "local") continue;
                collect_function(tokens, i, static_cast<int>(t), tabs[t].text, out, limit);
            } else if (tok.text == "for") {
                collect_for(tokens, i, static_cast<int>(t), tabs[t].text, out, limit);
            }
        }
    }
    return out;
}

std::vector<Symbol> filter(const std::vector<Symbol>& all, const std::string& query, size_t limit) {
    const std::string q = lower(trim(query));
    std::vector<Symbol> out;
    if (q.empty()) {
        out.assign(all.begin(), all.begin() + static_cast<long long>(std::min(all.size(), limit)));
        return out;
    }
    struct Scored {
        int score = 0;
        size_t index = 0;
    };
    std::vector<Scored> scored;
    for (size_t i = 0; i < all.size(); ++i) {
        const std::string name = lower(all[i].name);
        int score = -1;
        if (name.rfind(q, 0) == 0) {
            score = 0;
        } else if (word_start(name, q)) {
            score = 1;
        } else if (name.find(q) != std::string::npos) {
            score = 2;
        }
        if (score >= 0) scored.push_back({score, i});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a, const Scored& b) {
        if (a.score != b.score) return a.score < b.score;
        return a.index < b.index;
    });
    for (const Scored& s : scored) {
        if (out.size() >= limit) break;
        out.push_back(all[s.index]);
    }
    return out;
}

std::string status_line(size_t shown, size_t total, size_t tabs) {
    std::string s = std::to_string(shown);
    if (shown != total) s += " of " + std::to_string(total);
    s += total == 1 ? " symbol" : " symbols";
    s += " in " + std::to_string(tabs) + (tabs == 1 ? " tab" : " tabs");
    return s;
}

} // namespace cae::wsym
