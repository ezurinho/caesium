#pragma once

#include <string>
#include <utility>
#include <vector>

namespace cae::outfmt {

// One "[level] text\n" line per entry, the same shape Copy output uses.
std::string format_lines(const std::vector<std::pair<std::string, std::string>>& lines);

// File name for a saved output snapshot: "output-YYYYMMDD-HHMMSS.txt".
std::string snapshot_name(unsigned year, unsigned month, unsigned day, unsigned hour,
                          unsigned minute, unsigned second);

} // namespace cae::outfmt
