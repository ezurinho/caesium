#include "common/signature.hpp"

#include <cctype>

namespace cae::signature {

namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::vector<std::string_view> split(std::string_view text) {
    std::vector<std::string_view> tokens;
    size_t position = 0;
    while (position < text.size()) {
        while (position < text.size() && std::isspace(static_cast<unsigned char>(text[position]))) {
            ++position;
        }
        if (position >= text.size()) break;
        const size_t start = position;
        while (position < text.size() &&
               !std::isspace(static_cast<unsigned char>(text[position]))) {
            ++position;
        }
        tokens.push_back(text.substr(start, position - start));
    }
    return tokens;
}

} // namespace

std::optional<Pattern> compile(std::string_view text, std::string& error) {
    error.clear();
    const auto tokens = split(text);
    if (tokens.empty()) {
        error = "pattern is empty";
        return std::nullopt;
    }
    Pattern pattern;
    pattern.bytes.reserve(tokens.size());
    size_t concrete = 0;

    for (const auto token : tokens) {
        if (token == "?" || token == "??") {
            pattern.bytes.push_back(-1);
            continue;
        }
        if (token.size() != 2) {
            error = "bad token '" + std::string(token) + "'";
            return std::nullopt;
        }
        const int high = hex_value(token[0]);
        const int low = hex_value(token[1]);
        if (high < 0 || low < 0) {
            error = "bad token '" + std::string(token) + "'";
            return std::nullopt;
        }
        pattern.bytes.push_back((high << 4) | low);
        ++concrete;
    }
    if (concrete == 0) {
        error = "pattern has no concrete bytes";
        return std::nullopt;
    }
    return pattern;
}

std::optional<size_t> find(const uint8_t* data, size_t size, const Pattern& pattern,
                           size_t start) {
    const size_t width = pattern.bytes.size();
    if (!data || width == 0 || start >= size || width > size - start) return std::nullopt;

    // Read the first concrete byte repeatedly; wildcards around it still have
    // to line up, but this skips most of a large module quickly.
    size_t anchor = 0;
    while (anchor < width && pattern.bytes[anchor] == -1) ++anchor;
    if (anchor == width) return std::nullopt;
    const uint8_t first = static_cast<uint8_t>(pattern.bytes[anchor]);

    for (size_t position = start; position + width <= size; ++position) {
        const size_t candidate = position + anchor;
        const uint8_t* cursor = data + candidate;
        const uint8_t* end = data + size;
        const uint8_t* found = cursor;
        while (found < end && *found != first) ++found;
        if (found == end) break;
        position = static_cast<size_t>(found - data) - anchor;
        if (position + width > size) break;

        bool matched = true;
        for (size_t i = 0; i < width; ++i) {
            const int expected = pattern.bytes[i];
            if (expected != -1 && data[position + i] != static_cast<uint8_t>(expected)) {
                matched = false;
                break;
            }
        }
        if (matched) return position;
    }
    return std::nullopt;
}

} // namespace cae::signature
