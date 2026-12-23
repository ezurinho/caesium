#include "common/minimap.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace cae::minimap {

Layout layout(int line_count, float height, float max_row) {
    Layout out;
    if (line_count <= 0 || height <= 0.0f) return out;
    const float per = height / static_cast<float>(line_count);
    if (per >= 1.0f) {
        out.row_height = std::min(max_row, per);
        out.step = 1;
        out.rows = line_count;
    } else {
        out.row_height = 1.0f;
        out.step = std::max(1, static_cast<int>(std::ceil(1.0f / per)));
        out.rows = (line_count + out.step - 1) / out.step;
    }
    return out;
}

int line_at(float y, const Layout& layout, int line_count) {
    if (line_count <= 0 || layout.rows <= 0 || layout.row_height <= 0.0f) return 0;
    int row = static_cast<int>(y / layout.row_height);
    row = std::clamp(row, 0, layout.rows - 1);
    return std::clamp(row * layout.step, 0, line_count - 1);
}

Viewport viewport(float scroll_y, float editor_height, float line_height, int line_count) {
    Viewport out;
    if (line_count <= 0 || line_height <= 0.0f) return out;
    out.first = std::clamp(static_cast<int>(scroll_y / line_height), 0, line_count - 1);
    out.count = std::max(1, static_cast<int>(editor_height / line_height));
    out.count = std::min(out.count, line_count - out.first);
    return out;
}

Bar bar(const std::string& line, float max_width, float char_width) {
    Bar out;
    if (max_width <= 0.0f || char_width <= 0.0f) return out;
    size_t first = 0;
    while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) ++first;
    size_t last = line.size();
    while (last > first &&
           (line[last - 1] == ' ' || line[last - 1] == '\t' || line[last - 1] == '\r')) {
        --last;
    }
    if (last <= first) return out;
    const float indent = static_cast<float>(first) * char_width;
    out.offset = std::min(indent, max_width * 0.45f);
    const float room = max_width - out.offset;
    const float width = static_cast<float>(last - first) * char_width;
    out.width = std::min(std::max(width, 2.0f), room);
    return out;
}

int line_class(const std::string& line) {
    size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (i >= line.size()) return 0;
    if (line.compare(i, 2, "--") == 0) return 1;
    size_t j = i;
    while (j < line.size() &&
           (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '_')) {
        ++j;
    }
    const std::string word = line.substr(i, j - i);
    static const char* const kKeywords[] = {
        "local", "function", "if", "then", "else", "elseif", "end", "for",
        "while", "do", "repeat", "until", "return", "break"};
    for (const char* k : kKeywords) {
        if (word == k) return 3;
    }
    if (line.find('"') != std::string::npos || line.find('\'') != std::string::npos) return 2;
    return 0;
}

} // namespace cae::minimap
