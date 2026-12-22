#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::colors {

// One Color3 literal found in a script: where it sits, the RGB bytes it
// builds and the "#RRGGBB" text shown in the swatch chip and the list.
struct Hit {
    int line = 0;       // 1-based line number
    int column = 0;     // byte column in the line
    int length = 0;     // bytes of the literal, from Color3 to the closing paren
    unsigned char r = 0;
    unsigned char g = 0;
    unsigned char b = 0;
    std::string hex;    // "#RRGGBB", upper case
    std::string text;   // the literal as written
};

// Finds Color3 literals outside comments and strings:
//   Color3.fromRGB(r, g, b)   numbers 0..255
//   Color3.new(r, g, b)       numbers 0..1
//   Color3.fromHSV(h, s, v)   numbers 0..1, hue wraps around
//   Color3.fromHex("rrggbb")  3 or 6 hex digits, optional '#'
// Only literal arguments count: a call with variables or other code is
// skipped. Hits come in source order, capped at max_hits.
std::vector<Hit> scan(const std::string& text, size_t max_hits = 200);

// "#RRGGBB" for three bytes.
std::string hex_of(unsigned r, unsigned g, unsigned b);

} // namespace cae::colors
