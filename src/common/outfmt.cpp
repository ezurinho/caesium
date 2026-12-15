#include "common/outfmt.hpp"

#include <cstdio>

namespace cae::outfmt {

std::string format_lines(const std::vector<std::pair<std::string, std::string>>& lines) {
    std::string text;
    for (const auto& line : lines) {
        text += "[" + line.first + "] " + line.second + "\n";
    }
    return text;
}

std::string snapshot_name(unsigned year, unsigned month, unsigned day, unsigned hour,
                          unsigned minute, unsigned second) {
    char buffer[40] = {};
    std::snprintf(buffer, sizeof(buffer), "output-%04u%02u%02u-%02u%02u%02u.txt", year % 10000u,
                  month % 100u, day % 100u, hour % 100u, minute % 100u, second % 100u);
    return buffer;
}

} // namespace cae::outfmt
