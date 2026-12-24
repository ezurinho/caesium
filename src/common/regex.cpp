#include "common/regex.hpp"

#include <regex>

namespace cae::rx {
namespace {

std::string error_text(std::regex_constants::error_type code) {
    switch (code) {
        case std::regex_constants::error_collate:
            return "bad character range";
        case std::regex_constants::error_ctype:
            return "bad character class";
        case std::regex_constants::error_escape:
            return "bad escape";
        case std::regex_constants::error_backref:
            return "bad backreference";
        case std::regex_constants::error_brack:
            return "unmatched [ or ]";
        case std::regex_constants::error_paren:
            return "unmatched ( or )";
        case std::regex_constants::error_brace:
            return "unmatched { or }";
        case std::regex_constants::error_badbrace:
            return "bad { } count";
        case std::regex_constants::error_range:
            return "bad range";
        case std::regex_constants::error_space:
            return "pattern too big";
        case std::regex_constants::error_badrepeat:
            return "nothing to repeat";
        case std::regex_constants::error_complexity:
            return "pattern too complex";
        case std::regex_constants::error_stack:
            return "pattern too deep";
        default:
            return "bad pattern";
    }
}

} // namespace

bool valid(const std::string& pattern, std::string& error) {
    error.clear();
    if (pattern.empty()) return true;
    try {
        std::regex re(pattern, std::regex::ECMAScript);
        (void)re;
        return true;
    } catch (const std::regex_error& e) {
        error = error_text(e.code());
        return false;
    }
}

Result find(const std::string& text, const std::string& pattern,
            const std::string& replacement, bool match_case) {
    Result out;
    if (pattern.empty()) {
        out.ok = true;
        return out;
    }
    try {
        std::regex::flag_type flags = std::regex::ECMAScript;
        if (!match_case) flags |= std::regex::icase;
        const std::regex re(pattern, flags);
        out.ok = true;
        const auto end = std::sregex_iterator();
        for (auto it = std::sregex_iterator(text.begin(), text.end(), re); it != end; ++it) {
            const std::smatch& m = *it;
            if (m.length(0) == 0) continue;
            Match item;
            item.start = static_cast<size_t>(m.position(0));
            item.length = static_cast<size_t>(m.length(0));
            if (!replacement.empty()) {
                try {
                    item.expanded = m.format(replacement);
                } catch (const std::regex_error&) {
                    item.expanded = replacement;
                }
            }
            out.matches.push_back(std::move(item));
        }
    } catch (const std::regex_error& e) {
        out.ok = false;
        out.error = error_text(e.code());
        out.matches.clear();
    }
    return out;
}

} // namespace cae::rx
