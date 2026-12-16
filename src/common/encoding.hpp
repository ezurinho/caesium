#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace cae::encoding {

enum class Bom { None, Utf8, Utf16LE, Utf16BE };

struct Info {
    Bom bom = Bom::None;
    bool valid_utf8 = true;
    bool has_nul = false;
    size_t bom_bytes = 0;
    size_t non_ascii = 0;
    size_t chars = 0;
    size_t crlf = 0;
    size_t lf_only = 0;
    bool mixed_endings = false;
};

enum class Action { StripBom, AddBom, DecodeUtf16 };

struct Result {
    bool ok = false;
    bool changed = false;
    std::string text;
    std::string message;
};

// Reads the byte order mark, UTF-8 validity, NUL bytes, non-ASCII byte count and
// line-ending style without assuming the document is text in any one encoding.
Info detect(const std::string& text);

// StripBom removes a UTF-8 BOM, AddBom prepends one when the document is valid
// UTF-8 without NUL bytes, and DecodeUtf16 turns a UTF-16 LE/BE document with a
// BOM into UTF-8 without a BOM. Every action leaves the document untouched and
// returns ok=false with a lowercase reason when the input is not eligible.
Result apply(const std::string& text, Action action);

// "utf-8", "utf-8 bom", "utf-16 le", "utf-16 be" or "invalid utf-8".
const char* label(const Info& info);

// Short status-bar badge; empty for a plain UTF-8 document without a BOM.
std::string status_badge(const std::string& text);

// Two-column rows for the encoding modal.
std::vector<std::pair<std::string, std::string>> rows(const std::string& text);

// Transform-history keys and labels.
const char* op_name(Action action);
const char* action_label(Action action);

} // namespace cae::encoding
