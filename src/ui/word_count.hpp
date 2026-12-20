#pragma once

// Status-bar word count: a live, cheap tally of the active buffer. Words are
// whitespace-separated runs and the character count excludes the trailing
// newline, so a buffer that is empty (or just a final line ending) draws no
// segment at all — zero cost where there is nothing to say. The counter walks
// bytes only, no allocations, and is safe to run every frame over GetText().
// Header-only and free of windows.h / ImGui so the unit tests can drive it
// without a window or a GPU.

#include <string>
#include <string_view>

namespace cae::ui::fx {

// The same whitespace set docstats uses: space, tab, CR, LF, FF, VT.
inline bool wc_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

inline bool wc_is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

// Words are whitespace-separated runs. Multibyte UTF-8 characters count as
// word content (their bytes are non-space), so "héllo" is one word.
inline size_t count_words(const std::string& text) {
    size_t words = 0;
    bool in_word = false;
    for (const char raw : text) {
        if (wc_is_space(static_cast<unsigned char>(raw))) {
            in_word = false;
        } else if (!in_word) {
            in_word = true;
            ++words;
        }
    }
    return words;
}

// Characters as code points (a UTF-8 multibyte character counts once) with
// one trailing line ending — LF or a CRLF pair — left out.
inline size_t count_chars(const std::string& text) {
    std::string_view view = text;
    if (!view.empty() && view.back() == '\n') {
        view.remove_suffix(1);
        if (!view.empty() && view.back() == '\r') view.remove_suffix(1);
    }
    size_t chars = 0;
    for (const char raw : view) {
        if (!wc_is_continuation(static_cast<unsigned char>(raw))) ++chars;
    }
    return chars;
}

// The muted status-bar segment, "N words · M chars" with singular forms.
// Empty for an empty buffer: the caller draws nothing at all.
inline std::string word_count_segment(const std::string& text) {
    const size_t words = count_words(text);
    const size_t chars = count_chars(text);
    if (words == 0 && chars == 0) return {};
    return std::to_string(words) + (words == 1 ? " word · " : " words · ") +
           std::to_string(chars) + (chars == 1 ? " char" : " chars");
}

} // namespace cae::ui::fx
