#include "common/indent_guides.hpp"

#include <algorithm>

namespace cae::guides {

std::vector<LineGuide> for_text(const std::string& text, int tab_size, int indent_width,
                                int max_levels) {
    std::vector<LineGuide> out;
    if (indent_width <= 0 || max_levels <= 0) return out;
    if (tab_size <= 0) tab_size = 4;
    int line = 0;
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        int columns = 0;
        bool blank = true;
        for (size_t i = at; i < nl; ++i) {
            const char c = text[i];
            if (c == ' ') {
                ++columns;
            } else if (c == '\t') {
                columns += tab_size - (columns % tab_size);
            } else if (c == '\r') {
                continue;
            } else {
                blank = false;
                break;
            }
        }
        if (!blank) {
            const int levels = std::min(columns / indent_width, max_levels);
            if (levels > 0) out.push_back({line, levels});
        }
        if (nl == text.size()) break;
        at = nl + 1;
        ++line;
    }
    return out;
}

} // namespace cae::guides
