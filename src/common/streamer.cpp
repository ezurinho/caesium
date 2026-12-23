#include "common/streamer.hpp"

#include <cctype>

namespace cae::streamer {
namespace {

char lower_char(char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool iequals_at(std::string_view text, size_t at, std::string_view word) {
    if (at + word.size() > text.size()) return false;
    for (size_t i = 0; i < word.size(); ++i) {
        if (lower_char(text[at + i]) != lower_char(word[i])) return false;
    }
    return true;
}

bool is_drive_letter(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0;
}

bool is_segment_end(char c) {
    return c == '\\' || c == '/' || c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '"' ||
           c == '\'';
}

} // namespace

std::string mask_text(std::string_view text, std::string_view user) {
    std::string out;
    out.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        // <drive>:\Users\<name> or <drive>:/Users/<name> -> ~
        const bool profile = i + 8 <= text.size() && is_drive_letter(text[i]) && text[i + 1] == ':' &&
                             (text[i + 2] == '\\' || text[i + 2] == '/') &&
                             iequals_at(text, i + 3, "Users") &&
                             (i + 8 == text.size() || text[i + 8] == '\\' || text[i + 8] == '/');
        if (profile) {
            size_t j = i + 9;
            while (j < text.size() && !is_segment_end(text[j])) ++j;
            out += '~';
            i = j;
            continue;
        }
        out += text[i];
        ++i;
    }
    if (user.size() >= 2) {
        std::string masked;
        masked.reserve(out.size());
        size_t k = 0;
        while (k < out.size()) {
            if (iequals_at(out, k, user)) {
                masked += "user";
                k += user.size();
            } else {
                masked += out[k];
                ++k;
            }
        }
        out.swap(masked);
    }
    return out;
}

std::string mask_path(std::string_view path, std::string_view user) {
    return mask_text(path, user);
}

} // namespace cae::streamer
