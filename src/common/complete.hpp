#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::complete {

struct Item {
    std::string label;  // shown in the list
    std::string kind;   // snippet | keyword | global | helper | member
    std::string detail; // one line hint, may be empty
    std::string insert; // text written at the cursor
};

// Prefix typed on the current line and, for member completion, the trigger
// (':' or '.') and the word before it ("game:", "task.", "Instance.").
struct Query {
    std::string prefix;
    std::string receiver;
    char trigger = 0;
};

struct Replacement {
    std::string text;
    size_t cursor = 0;
    size_t replaced = 0;
    bool ok = false;
};

const std::vector<Item>& catalog();

Query parse_query(const std::string& line_before_cursor);

// Suggestions for a raw line prefix: members after a known receiver trigger,
// otherwise catalog entries. Prefix match ranks before a substring match.
std::vector<const Item*> suggest(const std::string& line_before_cursor, size_t limit = 12);
std::vector<const Item*> filter(char trigger, const std::string& receiver, const std::string& prefix,
                                size_t limit = 12);

// Replaces the typed prefix before `cursor` with the item insert text.
Replacement apply(const std::string& text, size_t cursor, size_t erase, const Item& item);

} // namespace cae::complete
