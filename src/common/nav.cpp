#include "common/nav.hpp"

#include <cctype>

namespace cae::nav {

int goto_line(const std::string& query, int line_count) {
    if (line_count <= 0) return -1;
    size_t start = 0;
    size_t end = query.size();
    while (start < end && std::isspace(static_cast<unsigned char>(query[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(query[end - 1]))) --end;
    if (start < end && query[start] == ':') ++start;
    if (start >= end) return -1;

    long long value = 0;
    for (size_t i = start; i < end; ++i) {
        const unsigned char c = static_cast<unsigned char>(query[i]);
        if (std::isdigit(c) == 0) return -1;
        if (value <= 100000000LL) value = value * 10 + (c - '0');
    }
    if (value < 1) return -1;
    if (value > line_count) value = line_count;
    return static_cast<int>(value - 1);
}

} // namespace cae::nav
