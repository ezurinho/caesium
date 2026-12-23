#pragma once

// Inlay hints (0.119.0): the inferred type shown after a local declaration
// that has no type annotation, like `local Players = game:GetService("Players")`
// showing `: Players`. Pure logic, no ImGui or windows.h, so the tests drive
// it without a window.

#include <string>
#include <string_view>
#include <vector>

namespace cae::inlay {

struct Hint {
    int line = 1;      // 1-based line number
    int column = 0;    // 0-based byte column where the hint starts
    std::string text;  // what to draw, like ": Players"
};

// Returns one hint per local declaration without a type annotation whose type
// can be inferred from the right side of the `=`.
std::vector<Hint> hints_for(std::string_view source);

} // namespace cae::inlay
