#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::typedefs {

// One `type Name = ...` or `export type Name = ...` alias in a script.
struct Alias {
    std::string name;
    int line = 0;        // 1-based line of the alias name
    int column = 0;      // 0-based byte column of the alias name
    std::string preview; // trimmed declaration line
};

// What go to type definition knows about the symbol at the cursor.
struct TypeInfo {
    bool found = false;        // a symbol is under the cursor
    std::string symbol;        // the symbol name
    std::string type_name;     // resolved type name, empty when unknown
    bool builtin = false;      // number, string, boolean, table, function, any...
    bool alias = false;        // a `type TypeName = ...` alias exists in the text
    int alias_line = 0;        // 1-based line of the alias name
    int alias_column = 0;      // 0-based byte column of the alias name
    std::string alias_preview; // trimmed alias declaration line
};

// True for the Luau builtin type names (number, string, boolean, table,
// function, thread, buffer, vector, nil, any, unknown, never).
bool is_builtin(const std::string& name);

// Every `type Name = ...` and `export type Name = ...` alias in the text.
std::vector<Alias> aliases(const std::string& text);

// The type of the symbol at `offset`: an explicit annotation (`local x: Foo`,
// `function f(a: Foo): Bar`, `local function f(): Bar`), the Roblox class
// hints from `complete::type_hints` (`Instance.new("Part")`,
// `game:GetService("Players")`, `workspace.CurrentCamera`) or a simple
// inference from the right side of `=` (string, number, boolean, table,
// function literals and common calls). Empty `type_name` when unknown.
TypeInfo type_at(const std::string& text, size_t offset);

// type_at plus a lookup of `type_name` among the aliases in the same text.
TypeInfo resolve(const std::string& text, size_t offset);

} // namespace cae::typedefs
