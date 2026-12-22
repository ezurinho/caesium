#include "common/colors.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cae::colors {

namespace {

bool is_ident_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool starts_with(const std::string& text, size_t at, const char* prefix) {
    size_t i = 0;
    while (prefix[i] != '\0') {
        if (at + i >= text.size() || text[at + i] != prefix[i]) return false;
        ++i;
    }
    return true;
}

// Length of a long-bracket opener at `at` ("[", zero or more "=", "[") or 0.
size_t long_open(const std::string& text, size_t at) {
    if (at >= text.size() || text[at] != '[') return 0;
    size_t i = at + 1;
    while (i < text.size() && text[i] == '=') ++i;
    if (i < text.size() && text[i] == '[') return i - at + 1;
    return 0;
}

size_t skip_long(const std::string& text, size_t at, size_t open_len) {
    const size_t equals = open_len - 2;
    size_t i = at + open_len;
    while (i < text.size()) {
        if (text[i] == ']') {
            size_t j = i + 1;
            size_t seen = 0;
            while (j < text.size() && text[j] == '=' && seen < equals) {
                ++j;
                ++seen;
            }
            if (seen == equals && j < text.size() && text[j] == ']') return j + 1;
        }
        ++i;
    }
    return text.size();
}

size_t skip_quoted(const std::string& text, size_t at) {
    const char quote = text[at];
    size_t i = at + 1;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\') {
            i += 2;
            continue;
        }
        if (c == quote) return i + 1;
        if (c == '\n' && quote != '`') return i;
        ++i;
    }
    return text.size();
}

void skip_space(const std::string& text, size_t& at) {
    while (at < text.size() && is_space(text[at])) ++at;
}

// Reads one plain number: optional sign, digits with an optional fraction
// (".5" and "5." both count). Returns false when no number starts at `at`.
bool read_number(const std::string& text, size_t& at, double& value) {
    skip_space(text, at);
    const size_t start = at;
    if (at < text.size() && (text[at] == '-' || text[at] == '+')) ++at;
    size_t digits = 0;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
        ++at;
        ++digits;
    }
    if (at < text.size() && text[at] == '.') {
        ++at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
            ++at;
            ++digits;
        }
    }
    if (digits == 0) {
        at = start;
        return false;
    }
    const std::string piece = text.substr(start, at - start);
    value = std::strtod(piece.c_str(), nullptr);
    return true;
}

bool expect_char(const std::string& text, size_t& at, char wanted) {
    skip_space(text, at);
    if (at >= text.size() || text[at] != wanted) return false;
    ++at;
    return true;
}

unsigned char clamp_byte(double value) {
    if (!(value > 0.0)) return 0;
    if (value >= 255.0) return 255;
    const long rounded = std::lround(value);
    if (rounded <= 0) return 0;
    if (rounded >= 255) return 255;
    return static_cast<unsigned char>(rounded);
}

unsigned char unit_byte(double value) {
    if (!(value > 0.0)) return 0;
    if (value >= 1.0) return 255;
    return clamp_byte(value * 255.0);
}

void hsv_to_rgb(double h, double s, double v, unsigned char& r, unsigned char& g, unsigned char& b) {
    if (!(s > 0.0)) s = 0.0;
    if (s > 1.0) s = 1.0;
    if (!(v > 0.0)) v = 0.0;
    if (v > 1.0) v = 1.0;
    h -= std::floor(h);
    if (h < 0.0) h += 1.0;
    const double scaled = h * 6.0;
    const int sector = static_cast<int>(std::floor(scaled)) % 6;
    const double f = scaled - std::floor(scaled);
    const double p = v * (1.0 - s);
    const double q = v * (1.0 - f * s);
    const double t = v * (1.0 - (1.0 - f) * s);
    double rr = v, gg = t, bb = p;
    switch (sector) {
    case 0: rr = v; gg = t; bb = p; break;
    case 1: rr = q; gg = v; bb = p; break;
    case 2: rr = p; gg = v; bb = t; break;
    case 3: rr = p; gg = q; bb = v; break;
    case 4: rr = t; gg = p; bb = v; break;
    default: rr = v; gg = p; bb = q; break;
    }
    r = unit_byte(rr);
    g = unit_byte(gg);
    b = unit_byte(bb);
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool parse_hex_color(const std::string& digits, unsigned char& r, unsigned char& g, unsigned char& b) {
    if (digits.size() == 3) {
        const int r1 = hex_digit(digits[0]);
        const int g1 = hex_digit(digits[1]);
        const int b1 = hex_digit(digits[2]);
        if (r1 < 0 || g1 < 0 || b1 < 0) return false;
        r = static_cast<unsigned char>(r1 * 17);
        g = static_cast<unsigned char>(g1 * 17);
        b = static_cast<unsigned char>(b1 * 17);
        return true;
    }
    if (digits.size() == 6) {
        const int r1 = hex_digit(digits[0]);
        const int r2 = hex_digit(digits[1]);
        const int g1 = hex_digit(digits[2]);
        const int g2 = hex_digit(digits[3]);
        const int b1 = hex_digit(digits[4]);
        const int b2 = hex_digit(digits[5]);
        if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return false;
        r = static_cast<unsigned char>(r1 * 16 + r2);
        g = static_cast<unsigned char>(g1 * 16 + g2);
        b = static_cast<unsigned char>(b1 * 16 + b2);
        return true;
    }
    return false;
}

} // namespace

std::string hex_of(unsigned r, unsigned g, unsigned b) {
    char buffer[8] = {};
    std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", r & 0xFFu, g & 0xFFu, b & 0xFFu);
    return buffer;
}

std::vector<Hit> scan(const std::string& text, size_t max_hits) {
    std::vector<Hit> hits;
    if (text.empty() || max_hits == 0) return hits;

    int line = 1;
    size_t line_start = 0;
    size_t counted_to = 0;
    auto advance_to = [&](size_t position) {
        for (; counted_to < position && counted_to < text.size(); ++counted_to) {
            if (text[counted_to] == '\n') {
                ++line;
                line_start = counted_to + 1;
            }
        }
    };

    size_t i = 0;
    while (i < text.size() && hits.size() < max_hits) {
        const char c = text[i];
        if (c == '-' && i + 1 < text.size() && text[i + 1] == '-') {
            const size_t open = long_open(text, i + 2);
            if (open > 0) {
                i = skip_long(text, i + 2, open);
                continue;
            }
            while (i < text.size() && text[i] != '\n') ++i;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            i = skip_quoted(text, i);
            continue;
        }
        if (c == '[') {
            const size_t open = long_open(text, i);
            if (open > 0) {
                i = skip_long(text, i, open);
                continue;
            }
            ++i;
            continue;
        }
        if (c == 'C' && starts_with(text, i, "Color3.") &&
            (i == 0 || !is_ident_char(text[i - 1]))) {
            const size_t start = i;
            size_t at = i + 7;
            unsigned char r = 0, g = 0, b = 0;
            bool ok = false;
            if (starts_with(text, at, "fromRGB(")) {
                at += 8;
                double rv = 0, gv = 0, bv = 0;
                if (read_number(text, at, rv) && expect_char(text, at, ',') &&
                    read_number(text, at, gv) && expect_char(text, at, ',') &&
                    read_number(text, at, bv) && expect_char(text, at, ')')) {
                    r = clamp_byte(rv);
                    g = clamp_byte(gv);
                    b = clamp_byte(bv);
                    ok = true;
                }
            } else if (starts_with(text, at, "new(")) {
                at += 4;
                double rv = 0, gv = 0, bv = 0;
                if (read_number(text, at, rv) && expect_char(text, at, ',') &&
                    read_number(text, at, gv) && expect_char(text, at, ',') &&
                    read_number(text, at, bv) && expect_char(text, at, ')')) {
                    r = unit_byte(rv);
                    g = unit_byte(gv);
                    b = unit_byte(bv);
                    ok = true;
                }
            } else if (starts_with(text, at, "fromHSV(")) {
                at += 8;
                double hv = 0, sv = 0, vv = 0;
                if (read_number(text, at, hv) && expect_char(text, at, ',') &&
                    read_number(text, at, sv) && expect_char(text, at, ',') &&
                    read_number(text, at, vv) && expect_char(text, at, ')')) {
                    hsv_to_rgb(hv, sv, vv, r, g, b);
                    ok = true;
                }
            } else if (starts_with(text, at, "fromHex(")) {
                at += 8;
                skip_space(text, at);
                if (at < text.size() && (text[at] == '"' || text[at] == '\'')) {
                    const char quote = text[at++];
                    std::string digits;
                    bool closed = false;
                    while (at < text.size() && text[at] != '\n') {
                        if (text[at] == quote) {
                            closed = true;
                            ++at;
                            break;
                        }
                        digits.push_back(text[at++]);
                    }
                    if (closed && !digits.empty() && digits[0] == '#') digits.erase(0, 1);
                    if (closed && parse_hex_color(digits, r, g, b) && expect_char(text, at, ')')) {
                        ok = true;
                    }
                }
            }
            if (ok) {
                advance_to(start);
                Hit hit;
                hit.line = line;
                hit.column = static_cast<int>(start - line_start);
                hit.length = static_cast<int>(at - start);
                hit.r = r;
                hit.g = g;
                hit.b = b;
                hit.hex = hex_of(r, g, b);
                hit.text = text.substr(start, at - start);
                hits.push_back(std::move(hit));
                i = at;
                continue;
            }
            i += 7;
            continue;
        }
        ++i;
    }
    return hits;
}

} // namespace cae::colors
