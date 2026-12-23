#pragma once

// Workspace symbols (0.120.0): functions, methods, locals and for loop names
// from every open tab, searched from one box. Pure logic, no ImGui or
// windows.h, so the tests drive it without a window.

#include <cstddef>
#include <string>
#include <vector>

namespace cae::wsym {

struct TabText {
    std::string title;
    std::string text;
};

struct Symbol {
    int tab = 0;         // index in the input list
    int line = 1;        // 1-based line
    int column = 0;      // 0-based byte column of the name
    std::string name;
    std::string kind;    // "function", "local function", "method", "local", "for"
    std::string preview; // trimmed line text
};

constexpr size_t kMaxSymbols = 400;

// Collects functions, methods, locals and for loop names from every tab in
// file order, capped at `limit`.
std::vector<Symbol> collect(const std::vector<TabText>& tabs, size_t limit = kMaxSymbols);

// Filters by name (case-insensitive): prefix matches first, then word start,
// then substring; ties keep the collect order.
std::vector<Symbol> filter(const std::vector<Symbol>& all, const std::string& query,
                           size_t limit = 200);

// "3 symbols in 2 tabs" or "2 of 8 symbols in 2 tabs".
std::string status_line(size_t shown, size_t total, size_t tabs);

} // namespace cae::wsym
