#include "common/call_hierarchy.hpp"

#include "common/outline.hpp"
#include "common/symbols.hpp"

#include <algorithm>

namespace cae::callhier {
namespace {

bool is_expr_prev(const std::string& s) {
    static const char* const kList[] = {"=", "(", ",", "return", "then", "else", "and", "or",
                                        "not", "+", "-", "*", "/", "%", "^", "..", "==", "~=",
                                        "<", ">", "<=", ">=", "//", "<<", ">>", "#"};
    for (const char* item : kList) {
        if (s == item) return true;
    }
    return false;
}

// Name written after the `function` keyword at index `i`: `f`, `M.go` or
// `obj:method`. Empty for an anonymous function.
std::string function_name_at(const std::vector<symbols::Token>& tokens, int i) {
    const int n = static_cast<int>(tokens.size());
    int k = i + 1;
    if (k >= n || !tokens[k].ident) return {};
    std::string name = tokens[k].text;
    ++k;
    while (k + 1 < n && (tokens[k].text == "." || tokens[k].text == ":") && tokens[k + 1].ident) {
        name += tokens[k].text + tokens[k + 1].text;
        k += 2;
    }
    return name;
}

// True when token `i` is the name in a function declaration (`function f`,
// `local function f`, `function M.go`), not a call.
bool is_declaration_token(const std::vector<symbols::Token>& tokens, int i) {
    int k = i - 1;
    while (k >= 1 && (tokens[k].text == "." || tokens[k].text == ":") && tokens[k - 1].ident) {
        k -= 2;
    }
    return k >= 0 && tokens[k].text == "function";
}

bool is_call_token(const std::vector<symbols::Token>& tokens, int i) {
    const int n = static_cast<int>(tokens.size());
    if (i + 1 >= n) return false;
    const std::string& next = tokens[i + 1].text;
    return next == "(" || next == "{";
}

std::string last_segment(const std::string& name) {
    const size_t at = name.find_last_of(".:");
    return at == std::string::npos ? name : name.substr(at + 1);
}

struct Block {
    bool fn = false;
    std::string name;
};

std::vector<Call> callers_of(const std::vector<TabText>& tabs, int tab_index,
                             const std::string& target) {
    std::vector<Call> out;
    const std::string& text = tabs[static_cast<size_t>(tab_index)].text;
    const std::vector<symbols::Token> tokens = symbols::tokenize(text);
    const int n = static_cast<int>(tokens.size());
    std::vector<Block> stack;
    bool pending_do = false;
    for (int i = 0; i < n; ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident) {
            if (t.text == "function") {
                std::string name = function_name_at(tokens, i);
                stack.push_back({true, name.empty() ? std::string("anonymous") : name});
            } else if (t.text == "if") {
                const bool stmt = !(i >= 1 && is_expr_prev(tokens[i - 1].text));
                if (stmt) stack.push_back({false, {}});
            } else if (t.text == "for" || t.text == "while") {
                stack.push_back({false, {}});
                pending_do = true;
            } else if (t.text == "do") {
                if (pending_do) {
                    pending_do = false;
                } else {
                    stack.push_back({false, {}});
                }
            } else if (t.text == "repeat") {
                stack.push_back({false, {}});
            } else if (t.text == "end" || t.text == "until") {
                if (!stack.empty()) stack.pop_back();
            }
            continue;
        }
        if (t.text != target || !is_call_token(tokens, i) || is_declaration_token(tokens, i)) {
            continue;
        }
        Call c;
        c.tab = tab_index;
        c.line = t.line;
        c.column = t.column;
        c.caller = "top level";
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            if (it->fn) {
                c.caller = it->name;
                break;
            }
        }
        c.preview = outline::line_preview(text, t.line - 1, 60);
        out.push_back(std::move(c));
    }
    return out;
}

// Finds the body of the function named `target` in `tokens`: returns the
// index of the `function` keyword and sets `body_end` to the matching `end`.
int find_function(const std::vector<symbols::Token>& tokens, const std::string& target,
                  int& body_end) {
    const int n = static_cast<int>(tokens.size());
    for (int i = 0; i < n; ++i) {
        if (tokens[i].ident || tokens[i].text != "function") continue;
        const std::string name = function_name_at(tokens, i);
        if (name.empty()) continue;
        if (name != target && last_segment(name) != target) continue;
        int depth = 0;
        bool pending_do = false;
        body_end = n;
        for (int k = i; k < n; ++k) {
            const symbols::Token& t = tokens[k];
            if (t.ident) continue;
            if (t.text == "function") {
                ++depth;
            } else if (t.text == "if") {
                const bool stmt = !(k >= 1 && is_expr_prev(tokens[k - 1].text));
                if (stmt) ++depth;
            } else if (t.text == "for" || t.text == "while") {
                ++depth;
                pending_do = true;
            } else if (t.text == "do") {
                if (pending_do) {
                    pending_do = false;
                } else {
                    ++depth;
                }
            } else if (t.text == "repeat") {
                ++depth;
            } else if (t.text == "end" || t.text == "until") {
                --depth;
                if (depth <= 0) {
                    body_end = k;
                    break;
                }
            }
        }
        return i;
    }
    return -1;
}

std::vector<Call> callees_of(const std::vector<TabText>& tabs, int tab_index,
                             const std::string& target) {
    std::vector<Call> out;
    const std::string& text = tabs[static_cast<size_t>(tab_index)].text;
    const std::vector<symbols::Token> tokens = symbols::tokenize(text);
    int body_end = static_cast<int>(tokens.size());
    const int start = find_function(tokens, target, body_end);
    if (start < 0) return out;
    for (int i = start + 1; i < body_end && i < static_cast<int>(tokens.size()); ++i) {
        const symbols::Token& t = tokens[i];
        if (!t.ident) continue;
        if (t.text == target) continue;
        if (!is_call_token(tokens, i) || is_declaration_token(tokens, i)) continue;
        Call c;
        c.tab = tab_index;
        c.line = t.line;
        c.column = t.column;
        c.caller = target;
        c.preview = outline::line_preview(text, t.line - 1, 60);
        out.push_back(std::move(c));
    }
    return out;
}

void dedup(std::vector<Call>& calls) {
    std::vector<Call> kept;
    for (Call& c : calls) {
        bool seen = false;
        for (const Call& k : kept) {
            if (k.tab == c.tab && k.line == c.line && k.column == c.column) {
                seen = true;
                break;
            }
        }
        if (!seen) kept.push_back(std::move(c));
    }
    calls.swap(kept);
}

} // namespace

Result for_symbol(const std::vector<TabText>& tabs, int active_tab, size_t offset) {
    Result result;
    if (active_tab < 0 || active_tab >= static_cast<int>(tabs.size())) return result;
    const std::string& active_text = tabs[static_cast<size_t>(active_tab)].text;
    const symbols::Declaration decl = symbols::declaration_at(active_text, offset);
    std::string name = decl.valid() ? decl.name : std::string();
    if (name.empty()) {
        const std::vector<symbols::Token> tokens = symbols::tokenize(active_text);
        const int idx = symbols::token_index_at(tokens, offset);
        if (idx >= 0 && tokens[static_cast<size_t>(idx)].ident) {
            name = tokens[static_cast<size_t>(idx)].text;
        }
    }
    if (name.empty()) return result;
    result.name = name;
    for (int t = 0; t < static_cast<int>(tabs.size()); ++t) {
        std::vector<Call> calls = callers_of(tabs, t, name);
        result.callers.insert(result.callers.end(), calls.begin(), calls.end());
    }
    dedup(result.callers);
    result.callees = callees_of(tabs, active_tab, name);
    dedup(result.callees);
    result.found = !result.callers.empty() || !result.callees.empty() || decl.valid();
    return result;
}

} // namespace cae::callhier
