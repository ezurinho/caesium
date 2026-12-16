#pragma once

#include <cstddef>
#include <string>

namespace cae::caseops {

// The conversions the editor menu and palette offer. Only ASCII letters are
// rewritten; every other byte (UTF-8 sequences, digits, punctuation, CR/LF)
// stays exactly as it was, so byte lengths and offsets never change.
enum class Mode {
    Upper,     // everything uppercase
    Lower,     // everything lowercase
    Title,     // first letter of every word uppercase, the rest lowercase
    Sentence,  // first letter of every sentence uppercase, the rest lowercase
    Invert,    // swap the case of every letter
};

struct Result {
    bool ok = false;
    bool changed = false;
    std::string text;
    size_t sel_start = 0;
    size_t sel_end = 0;
};

// Converts the bytes in [sel_start, sel_end). An empty range (sel_start ==
// sel_end) converts the whole document, matching the other line tools. The
// range is clamped into the text and mapped back unchanged onto the result
// because the conversion never adds or removes bytes.
Result convert(const std::string& text, size_t sel_start, size_t sel_end, Mode mode);

// Lowercase id used as the transform-history op key: "case_upper", ...
const char* op_name(Mode mode);
// Menu and palette label: "uppercase", "lowercase", "title case",
// "sentence case", "invert case".
const char* label(Mode mode);
// Toast shown when the text is already in the requested case: "already
// uppercase", ...
const char* unchanged_text(Mode mode);

} // namespace cae::caseops
