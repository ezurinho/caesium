#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::symbols {

// One token of a Luau source: identifiers, keywords and punctuation. Comments
// and strings are skipped so a name inside a comment never counts as a use.
struct Token {
    std::string text;
    size_t start = 0;
    size_t end = 0;
    int line = 1;        // 1-based
    int column = 0;      // 0-based byte column
    int depth = 0;       // block depth before this token
    bool ident = false;  // identifier, not a keyword
    bool member = false; // right after '.' or ':'
};

// One named declaration: a local, a local function, a function, a method, a
// parameter or a for loop variable.
struct Declaration {
    std::string name;
    int line = 0;      // 1-based
    int column = 0;    // 0-based byte column of the name
    int length = 0;    // name length in bytes
    size_t offset = 0; // byte offset of the name
    int depth = 0;     // scope depth
    std::string kind;  // local, local function, function, method, parameter, for
    bool valid() const { return !name.empty(); }
};

// One place a symbol appears: the declaration itself or a use.
struct Reference {
    int line = 0;        // 1-based
    int column = 0;      // 0-based byte column
    int length = 0;
    size_t offset = 0;
    std::string preview; // trimmed line text
    bool declaration = false;
};

struct RenameResult {
    std::string text;
    int count = 0;
    std::string error;
    bool ok() const { return error.empty(); }
};

// True when `name` is a valid Luau identifier and not a keyword.
bool valid_identifier(const std::string& name);

// Tokens of a Luau source in file order.
std::vector<Token> tokenize(const std::string& text);

// Token index at a byte offset, or -1. A cursor right after an identifier
// still finds that identifier.
int token_index_at(const std::vector<Token>& tokens, size_t offset);

// Declaration of the symbol referenced at `offset` (or the declaration itself
// when the cursor is on it). Empty when nothing matches.
Declaration declaration_at(const std::string& text, size_t offset);

// Every place the symbol declared at `decl` appears, declaration first.
std::vector<Reference> references_of(const std::string& text, const Declaration& decl);

// Renames the symbol declared at `decl` to `new_name` everywhere in `text`.
// `error` is set when the name is not a valid identifier or keyword.
RenameResult rename_symbol(const std::string& text, const Declaration& decl,
                           const std::string& new_name);

// Doc comment right above a declaration line: consecutive `---` lines or a
// `--[[ ... ]]` / `--[=[ ... ]=]` block comment ending on the line above.
// Returns the text without comment markers, trimmed; empty when none.
std::string doc_comment_above(const std::string& text, int line);

// Tooltip text for the symbol at `offset`: kind, name, line, declaration
// preview and doc comment. Empty when no symbol is there.
std::string hover_text(const std::string& text, size_t offset);

} // namespace cae::symbols
