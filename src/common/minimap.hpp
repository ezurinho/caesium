#pragma once

#include <string>

namespace cae::minimap {

// One row of the minimap: how tall it is and how many source lines it covers.
struct Layout {
    float row_height = 3.0f;
    int rows = 0;
    int step = 1;
};

// Fits line_count lines into height pixels. Short files get one row per line
// (up to max_row pixels tall); long files drop to 1 px rows and sample lines
// with step > 1 so the whole file always fits.
Layout layout(int line_count, float height, float max_row = 3.0f);

// Source line under a y offset inside the map, clamped to the file.
int line_at(float y, const Layout& layout, int line_count);

struct Viewport {
    int first = 0;
    int count = 0;
};

// Visible line range from the editor scroll offset and height.
Viewport viewport(float scroll_y, float editor_height, float line_height, int line_count);

struct Bar {
    float offset = 0.0f;
    float width = 0.0f;
};

// Bar for one line: offset follows the indentation, width follows the trimmed
// length, both in pixels and capped to max_width. Blank lines give width 0.
Bar bar(const std::string& line, float max_width, float char_width);

// 0 = plain, 1 = comment, 2 = string, 3 = keyword.
int line_class(const std::string& line);

} // namespace cae::minimap
