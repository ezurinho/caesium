#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::outline {

// One named function definition found in a script. `line` and `column` are
// 0-based; `column` is the byte offset of the first character of the name.
struct Symbol {
    int line = 0;
    int column = 0;
    std::string name;
    // "function", "local function" or "method" (declared with a colon).
    std::string kind;
};

// A huge or generated file cannot turn the palette into an endless list.
constexpr size_t kMaxSymbols = 300;

// Scans a Lua/Luau document for function definitions written at statement
// start:
//   local function name(
//   function name(
//   function a.b.c(
//   function obj:method(
//   local name = function(
//   name = function(
//   a.b = function(
// Line comments and long comments (--[[ ... ]]) are skipped, and anonymous
// functions and calls to a function named `function` are ignored. Matches come
// back in file order, capped at `max_symbols`.
std::vector<Symbol> scan(const std::string& text, size_t max_symbols = kMaxSymbols);

// First line of `text` (0-based, CR stripped) trimmed and capped for display,
// used as the preview of a bookmark or symbol row.
std::string line_preview(const std::string& text, int line, size_t max_chars = 60);

} // namespace cae::outline
