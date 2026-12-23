#pragma once

// Call hierarchy (0.120.0): who calls the function under the cursor and what
// that function calls, across the open tabs. Pure logic, no ImGui or
// windows.h, so the tests drive it without a window.

#include <cstddef>
#include <string>
#include <vector>

namespace cae::callhier {

struct TabText {
    std::string title;
    std::string text;
};

struct Call {
    int tab = 0;         // index in the input list
    int line = 1;        // 1-based line
    int column = 0;      // 0-based byte column
    std::string caller;  // enclosing function name, or "top level"
    std::string preview; // trimmed line text
};

struct Result {
    bool found = false;
    std::string name;
    std::vector<Call> callers; // calls to `name` in every tab
    std::vector<Call> callees; // calls made inside the function body
};

// Builds the call hierarchy for the symbol at `offset` in the active tab.
Result for_symbol(const std::vector<TabText>& tabs, int active_tab, size_t offset);

} // namespace cae::callhier
