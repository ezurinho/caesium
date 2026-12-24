#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::occurrences {

// One occurrence of the symbol under the cursor: 1-based line, 0-based byte
// column and byte length.
struct Span {
    int line = 0;
    int column = 0;
    int length = 0;
};

// Every occurrence of the symbol under `offset` in `text` (the declaration
// and its uses), in file order, capped at `max_spans`. Empty when the cursor
// is not on a symbol.
std::vector<Span> at(const std::string& text, size_t offset, size_t max_spans = 200);

} // namespace cae::occurrences
