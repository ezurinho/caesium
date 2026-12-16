#include "common/encoding.hpp"

#include <cstdio>

namespace cae::encoding {

namespace {

bool is_cont(unsigned char c) { return (c & 0xC0) == 0x80; }

size_t bom_size(Bom bom) {
    if (bom == Bom::Utf8) return 3;
    if (bom == Bom::Utf16LE || bom == Bom::Utf16BE) return 2;
    return 0;
}

bool valid_utf8_bytes(const std::string& text, size_t start) {
    size_t i = start;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            ++i;
            continue;
        }
        size_t need = 0;
        unsigned char lo = 0x80;
        unsigned char hi = 0xBF;
        if (c >= 0xC2 && c <= 0xDF) {
            need = 1;
        } else if (c == 0xE0) {
            need = 2;
            lo = 0xA0;
        } else if ((c >= 0xE1 && c <= 0xEC) || (c >= 0xEE && c <= 0xEF)) {
            need = 2;
        } else if (c == 0xED) {
            need = 2;
            hi = 0x9F;
        } else if (c == 0xF0) {
            need = 3;
            lo = 0x90;
        } else if (c >= 0xF1 && c <= 0xF3) {
            need = 3;
        } else if (c == 0xF4) {
            need = 3;
            hi = 0x8F;
        } else {
            return false;
        }
        if (i + need >= text.size()) return false;
        const unsigned char first = static_cast<unsigned char>(text[i + 1]);
        if (first < lo || first > hi) return false;
        for (size_t k = 2; k <= need; ++k) {
            if (!is_cont(static_cast<unsigned char>(text[i + k]))) return false;
        }
        i += need + 1;
    }
    return true;
}

std::string endings_label(const Info& info) {
    if (info.crlf == 0 && info.lf_only == 0) return "none";
    if (info.crlf > 0 && info.lf_only > 0) return "mixed";
    return info.crlf > 0 ? "crlf" : "lf";
}

bool decode_utf16(const std::string& text, bool little_endian, std::string& out,
                  std::string& error) {
    out.clear();
    error.clear();
    const size_t body = text.size() - 2;
    if (body % 2 != 0) {
        error = "truncated utf-16 data";
        return false;
    }
    auto unit_at = [&](size_t offset) -> unsigned int {
        const unsigned char a = static_cast<unsigned char>(text[2 + offset]);
        const unsigned char b = static_cast<unsigned char>(text[2 + offset + 1]);
        return little_endian ? static_cast<unsigned int>(a | (b << 8))
                             : static_cast<unsigned int>((a << 8) | b);
    };
    for (size_t i = 0; i < body; i += 2) {
        unsigned int unit = unit_at(i);
        unsigned int cp = 0;
        if (unit >= 0xD800 && unit <= 0xDBFF) {
            if (i + 2 >= body) {
                error = "unpaired utf-16 high surrogate";
                return false;
            }
            const unsigned int low = unit_at(i + 2);
            if (low < 0xDC00 || low > 0xDFFF) {
                error = "unpaired utf-16 high surrogate";
                return false;
            }
            cp = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
            i += 2;
        } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
            error = "unpaired utf-16 low surrogate";
            return false;
        } else {
            cp = unit;
        }
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return true;
}

std::string bom_label(const Info& info) {
    if (info.bom == Bom::Utf8) return "utf-8 (3 bytes)";
    if (info.bom == Bom::Utf16LE) return "utf-16 le (2 bytes)";
    if (info.bom == Bom::Utf16BE) return "utf-16 be (2 bytes)";
    return "none";
}

} // namespace

Info detect(const std::string& text) {
    Info info;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        info.bom = Bom::Utf8;
    } else if (text.size() >= 2 && static_cast<unsigned char>(text[0]) == 0xFF &&
               static_cast<unsigned char>(text[1]) == 0xFE) {
        info.bom = Bom::Utf16LE;
    } else if (text.size() >= 2 && static_cast<unsigned char>(text[0]) == 0xFE &&
               static_cast<unsigned char>(text[1]) == 0xFF) {
        info.bom = Bom::Utf16BE;
    }
    info.bom_bytes = bom_size(info.bom);
    const size_t start = info.bom_bytes;
    info.valid_utf8 = valid_utf8_bytes(text, start);
    for (size_t i = start; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == 0) info.has_nul = true;
        if (c >= 0x80) ++info.non_ascii;
    }
    // Count UTF-8 code points only when the buffer is actually UTF-8 without
    // NUL padding; a UTF-16 document is reported by its BOM instead.
    if (info.valid_utf8 && info.bom != Bom::Utf16LE && info.bom != Bom::Utf16BE) {
        for (size_t i = start; i < text.size(); ++i) {
            if (!is_cont(static_cast<unsigned char>(text[i]))) ++info.chars;
        }
    }
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            ++info.crlf;
            ++i;
        } else if (text[i] == '\n') {
            ++info.lf_only;
        }
    }
    info.mixed_endings = info.crlf > 0 && info.lf_only > 0;
    return info;
}

Result apply(const std::string& text, Action action) {
    Result result;
    result.text = text;
    const Info info = detect(text);
    if (action == Action::StripBom) {
        if (info.bom == Bom::Utf16LE || info.bom == Bom::Utf16BE) {
            result.message = "document is utf-16; decode it to utf-8 first";
            return result;
        }
        if (info.bom != Bom::Utf8) {
            result.ok = true;
            result.message = "no utf-8 bom";
            return result;
        }
        result.text.erase(0, 3);
        result.ok = true;
        result.changed = true;
        result.message = "utf-8 bom removed";
        return result;
    }
    if (action == Action::AddBom) {
        if (info.bom == Bom::Utf8) {
            result.ok = true;
            result.message = "utf-8 bom already set";
            return result;
        }
        if (info.bom == Bom::Utf16LE || info.bom == Bom::Utf16BE) {
            result.message = "document is utf-16; decode it to utf-8 first";
            return result;
        }
        if (!info.valid_utf8 || info.has_nul) {
            result.message = "document is not utf-8";
            return result;
        }
        result.text = std::string("\xEF\xBB\xBF", 3) + text;
        result.ok = true;
        result.changed = true;
        result.message = "utf-8 bom added";
        return result;
    }
    // DecodeUtf16
    if (info.bom == Bom::None) {
        result.ok = true;
        result.message = "no utf-16 bom found";
        return result;
    }
    if (info.bom == Bom::Utf8) {
        result.message = "document is already utf-8";
        return result;
    }
    std::string decoded;
    std::string error;
    const bool le = info.bom == Bom::Utf16LE;
    if (!decode_utf16(text, le, decoded, error)) {
        result.message = error;
        return result;
    }
    result.text = std::move(decoded);
    result.ok = true;
    result.changed = true;
    result.message = le ? "decoded utf-16 le to utf-8" : "decoded utf-16 be to utf-8";
    return result;
}

const char* label(const Info& info) {
    if (info.bom == Bom::Utf16LE) return "utf-16 le";
    if (info.bom == Bom::Utf16BE) return "utf-16 be";
    if (info.bom == Bom::Utf8) return "utf-8 bom";
    if (!info.valid_utf8) return "invalid utf-8";
    return "utf-8";
}

std::string status_badge(const std::string& text) {
    const Info info = detect(text);
    const std::string text_label = label(info);
    if (text_label == "utf-8") return {};
    return text_label;
}

std::vector<std::pair<std::string, std::string>> rows(const std::string& text) {
    const Info info = detect(text);
    const std::string text_label = label(info);
    std::vector<std::pair<std::string, std::string>> out;
    out.emplace_back("encoding", text_label);
    out.emplace_back("bom", bom_label(info));
    out.emplace_back("utf-8 valid", info.valid_utf8 ? "yes" : "no");
    out.emplace_back("characters", info.bom == Bom::Utf16LE || info.bom == Bom::Utf16BE
                                       ? std::string("decode to count")
                                       : std::to_string(info.chars));
    out.emplace_back("non-ascii bytes", std::to_string(info.non_ascii));
    out.emplace_back("nul bytes", info.has_nul ? "present" : "none");
    out.emplace_back("line endings",
                     info.bom == Bom::Utf16LE || info.bom == Bom::Utf16BE
                         ? std::string("decode first")
                         : endings_label(info));
    return out;
}

const char* op_name(Action action) {
    if (action == Action::StripBom) return "enc_strip_bom";
    if (action == Action::AddBom) return "enc_add_bom";
    return "enc_utf16_utf8";
}

const char* action_label(Action action) {
    if (action == Action::StripBom) return "strip utf-8 bom";
    if (action == Action::AddBom) return "add utf-8 bom";
    return "decode utf-16 to utf-8";
}

} // namespace cae::encoding
