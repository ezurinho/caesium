#include "common/caseops.hpp"

#include <algorithm>

namespace cae::caseops {

namespace {

bool is_upper(unsigned char c) { return c >= 'A' && c <= 'Z'; }
bool is_lower(unsigned char c) { return c >= 'a' && c <= 'z'; }
bool is_alpha(unsigned char c) { return is_upper(c) || is_lower(c); }
bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }
bool is_alnum(unsigned char c) { return is_alpha(c) || is_digit(c); }
bool is_space(unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

unsigned char to_upper(unsigned char c) { return is_lower(c) ? static_cast<unsigned char>(c - 'a' + 'A') : c; }
unsigned char to_lower(unsigned char c) { return is_upper(c) ? static_cast<unsigned char>(c - 'A' + 'a') : c; }

bool is_sentence_end(unsigned char c) { return c == '.' || c == '!' || c == '?'; }

} // namespace

Result convert(const std::string& text, size_t sel_start, size_t sel_end, Mode mode) {
    Result result;
    result.ok = true;
    result.text = text;
    result.sel_start = std::min(sel_start, text.size());
    result.sel_end = std::min(sel_end, text.size());
    if (result.sel_start > result.sel_end) std::swap(result.sel_start, result.sel_end);

    // Empty selection means the whole document, like sort and trim.
    size_t begin = result.sel_start;
    size_t end = result.sel_end;
    if (begin == end) {
        begin = 0;
        end = text.size();
    }
    result.sel_start = begin;
    result.sel_end = end;
    if (begin == end) return result;

    // Word state for Title: a word starts at a letter that follows a non
    // alphanumeric byte (or the start of the range).
    bool at_word_start = true;
    // Sentence state for Sentence: the first letter after the range start or
    // after a . ! ? is capitalised.
    bool at_sentence_start = true;

    for (size_t i = begin; i < end; ++i) {
        unsigned char c = static_cast<unsigned char>(result.text[i]);
        const bool alpha = is_alpha(c);
        const bool alnum = is_alnum(c);
        unsigned char out = c;
        switch (mode) {
        case Mode::Upper:
            out = to_upper(c);
            break;
        case Mode::Lower:
            out = to_lower(c);
            break;
        case Mode::Title:
            if (alpha) out = at_word_start ? to_upper(c) : to_lower(c);
            break;
        case Mode::Sentence:
            if (alpha) out = at_sentence_start ? to_upper(c) : to_lower(c);
            break;
        case Mode::Invert:
            if (is_upper(c)) out = to_lower(c);
            else if (is_lower(c)) out = to_upper(c);
            break;
        }
        result.text[i] = static_cast<char>(out);

        if (mode == Mode::Title) {
            if (alnum) at_word_start = false;
            else at_word_start = true;
        } else if (mode == Mode::Sentence) {
            if (alpha) at_sentence_start = false;
            else if (is_sentence_end(c)) at_sentence_start = true;
        }
    }

    result.changed = result.text != text;
    return result;
}

const char* op_name(Mode mode) {
    switch (mode) {
    case Mode::Upper: return "case_upper";
    case Mode::Lower: return "case_lower";
    case Mode::Title: return "case_title";
    case Mode::Sentence: return "case_sentence";
    case Mode::Invert: return "case_invert";
    }
    return "case_upper";
}

const char* label(Mode mode) {
    switch (mode) {
    case Mode::Upper: return "uppercase";
    case Mode::Lower: return "lowercase";
    case Mode::Title: return "title case";
    case Mode::Sentence: return "sentence case";
    case Mode::Invert: return "invert case";
    }
    return "uppercase";
}

const char* unchanged_text(Mode mode) {
    switch (mode) {
    case Mode::Upper: return "already uppercase";
    case Mode::Lower: return "already lowercase";
    case Mode::Title: return "already title case";
    case Mode::Sentence: return "already sentence case";
    case Mode::Invert: return "nothing to invert";
    }
    return "unchanged";
}

} // namespace cae::caseops
