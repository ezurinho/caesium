#include "common/occurrences.hpp"

#include "common/symbols.hpp"

namespace cae::occurrences {

std::vector<Span> at(const std::string& text, size_t offset, size_t max_spans) {
    std::vector<Span> out;
    if (max_spans == 0) return out;
    const symbols::Declaration decl = symbols::declaration_at(text, offset);
    if (!decl.valid()) return out;
    const std::vector<symbols::Reference> refs = symbols::references_of(text, decl);
    out.reserve(refs.size() < max_spans ? refs.size() : max_spans);
    for (const symbols::Reference& ref : refs) {
        if (out.size() >= max_spans) break;
        Span span;
        span.line = ref.line;
        span.column = ref.column;
        span.length = ref.length;
        out.push_back(span);
    }
    return out;
}

} // namespace cae::occurrences
