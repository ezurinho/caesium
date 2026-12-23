#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::sighelp {

// One function signature shown while the cursor is inside a call.
struct Result {
    bool ok = false;
    std::string name;                 // callee as written, e.g. "GetService"
    std::vector<std::string> params;  // "className: string", "parent?"
    std::string returns;              // "Instance" or empty
    int active = 0;                   // 0-based index of the parameter at the cursor
    int line = 0;                     // 1-based line of the call's "("
    int column = 0;                   // 0-based byte column of the call's "("
    // "name(p1, p2): returns"
    std::string label() const;
};

// Signature of the call the cursor is inside, or ok=false when the cursor is
// not inside a call or the callee is unknown. The callee is looked up in the
// document's own functions, the Roblox API dump (through the receiver's class
// or a local type hint) and a table of builtin functions.
Result signature_at(const std::string& text, size_t cursor);

// Signature for one callee in a document. `receiver` is the text before the
// "." or ":" (empty for a plain call). Used by signature_at and the tests.
Result lookup(const std::string& document, const std::string& callee, const std::string& receiver);

} // namespace cae::sighelp
