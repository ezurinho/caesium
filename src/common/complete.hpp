#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace cae::complete {

struct Item {
    std::string label;  // shown in the list
    std::string kind;   // snippet | keyword | global | helper | member | method | property | event | service | class | enum
    std::string detail; // one line hint, may be empty
    std::string insert; // text written at the cursor; $0 marks the caret
};

// Prefix typed on the current line and, for member completion, the trigger
// (':' or '.') and the word before it ("game:", "task.", "Instance.").
struct Query {
    std::string prefix;
    std::string receiver;
    char trigger = 0;
    // "service" inside GetService("..."), "class" inside Instance.new("..."),
    // empty otherwise.
    std::string context;
};

struct Replacement {
    std::string text;
    size_t cursor = 0;
    size_t replaced = 0;
    bool ok = false;
};

const std::vector<Item>& catalog();

Query parse_query(const std::string& line_before_cursor);

// Like parse_query, and also reads dotted receivers ("Enum.KeyCode.") and
// quoted arguments ("game:GetService(\"Pla", "Instance.new(\"Par").
Query parse_line(const std::string& line_before_cursor);

// Suggestions for a raw line prefix: members after a known receiver trigger,
// otherwise catalog entries. Prefix match ranks before a substring match.
std::vector<const Item*> suggest(const std::string& line_before_cursor, size_t limit = 12);

// Suggestions from a full document and a cursor byte offset. The document is
// scanned for local variable types ("local p = Instance.new(\"Part\")").
std::vector<const Item*> suggest_in_text(const std::string& document, size_t cursor,
                                         size_t limit = 12);

// Suggestions for a parsed query. `document` is optional and only used to
// find local variable types.
std::vector<const Item*> filter_query(const Query& query, const std::string& prefix,
                                      size_t limit, const std::string& document = "");

std::vector<const Item*> filter(char trigger, const std::string& receiver, const std::string& prefix,
                                size_t limit = 12);

// Local name -> class name hints found in a document.
std::map<std::string, std::string> type_hints(const std::string& document);

// Replaces the typed prefix before `cursor` with the item insert text.
Replacement apply(const std::string& text, size_t cursor, size_t erase, const Item& item);

// After a name is inserted inside GetService("...") or Instance.new("..."),
// adds the closing quote and paren when they are missing.
Replacement close_call_string(const std::string& text, size_t cursor, char quote);

} // namespace cae::complete
