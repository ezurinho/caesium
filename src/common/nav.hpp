#pragma once

#include <string>

namespace cae::nav {

// Parses a 1-based line number from a small query ("12", " 12 ", ":12") and
// clamps it into 1..line_count. Returns a 0-based line index, or -1 when the
// query is not a positive number or there are no lines.
int goto_line(const std::string& query, int line_count);

} // namespace cae::nav
