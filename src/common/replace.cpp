#include "common/replace.hpp"

#include <cctype>

namespace cae::replace {

namespace {

std::string lower_ascii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool word_boundary(const std::string& text, size_t start, size_t length) {
    if (start > 0 && is_word_char(text[start - 1])) return false;
    if (start + length < text.size() && is_word_char(text[start + length])) return false;
    return true;
}

} // namespace

size_t count_matches(const std::string& text, const std::string& needle, bool match_case,
                     bool whole_word) {
    if (needle.empty()) return 0;
    const std::string haystack = match_case ? text : lower_ascii(text);
    const std::string target = match_case ? needle : lower_ascii(needle);
    size_t count = 0;
    size_t position = 0;
    while (position < haystack.size()) {
        const size_t found = haystack.find(target, position);
        if (found == std::string::npos) break;
        if (whole_word && !word_boundary(text, found, target.size())) {
            position = found + 1;
            continue;
        }
        ++count;
        position = found + target.size();
    }
    return count;
}

Result replace_all(const std::string& text, const std::string& needle,
                   const std::string& replacement, bool match_case, bool whole_word) {
    Result result;
    result.text = text;
    if (needle.empty()) return result;
    const std::string haystack = match_case ? text : lower_ascii(text);
    const std::string target = match_case ? needle : lower_ascii(needle);
    std::string output;
    output.reserve(text.size());
    size_t position = 0;
    size_t copied = 0;
    while (position < haystack.size()) {
        const size_t found = haystack.find(target, position);
        if (found == std::string::npos) break;
        if (whole_word && !word_boundary(text, found, target.size())) {
            position = found + 1;
            continue;
        }
        output.append(text, copied, found - copied);
        if (result.count == 0) result.offset = output.size();
        output.append(replacement);
        ++result.count;
        copied = found + target.size();
        position = copied;
    }
    if (result.count == 0) return result;
    output.append(text, copied, text.size() - copied);
    result.text = std::move(output);
    result.length = replacement.size();
    result.ok = true;
    return result;
}

Result replace_next(const std::string& text, size_t cursor, const std::string& needle,
                    const std::string& replacement, bool match_case, bool whole_word) {
    Result result;
    result.text = text;
    if (needle.empty()) return result;
    const std::string haystack = match_case ? text : lower_ascii(text);
    const std::string target = match_case ? needle : lower_ascii(needle);
    if (cursor > haystack.size()) cursor = haystack.size();
    size_t found = std::string::npos;
    size_t from = cursor;
    while (from <= haystack.size()) {
        const size_t hit = haystack.find(target, from);
        if (hit == std::string::npos) break;
        if (!whole_word || word_boundary(text, hit, target.size())) {
            found = hit;
            break;
        }
        from = hit + 1;
    }
    if (found == std::string::npos) {
        from = 0;
        while (from <= haystack.size()) {
            const size_t hit = haystack.find(target, from);
            if (hit == std::string::npos) break;
            if (!whole_word || word_boundary(text, hit, target.size())) {
                found = hit;
                break;
            }
            from = hit + 1;
        }
    }
    if (found == std::string::npos) return result;

    std::string output;
    output.reserve(text.size() - target.size() + replacement.size());
    output.append(text, 0, found);
    result.offset = output.size();
    output.append(replacement);
    output.append(text, found + target.size(), text.size() - found - target.size());
    result.text = std::move(output);
    result.length = replacement.size();
    result.count = 1;
    result.ok = true;
    return result;
}

Preview preview(const std::string& text, const std::string& needle,
                const std::string& replacement, bool match_case, size_t max_rows,
                bool whole_word) {
    Preview out;
    if (needle.empty()) return out;
    const std::string haystack = match_case ? text : lower_ascii(text);
    const std::string target = match_case ? needle : lower_ascii(needle);
    size_t position = 0;
    size_t last_line = 0;
    bool has_line = false;
    // The line counter walks forward with the matches instead of rescanning
    // the text from byte 0 for every hit, so a big file with many matches
    // stays linear.
    size_t line = 1;
    size_t counted_to = 0;
    while (position < haystack.size()) {
        const size_t found = haystack.find(target, position);
        if (found == std::string::npos) break;
        if (whole_word && !word_boundary(text, found, target.size())) {
            position = found + 1;
            continue;
        }
        ++out.count;
        for (; counted_to < found; ++counted_to) {
            if (text[counted_to] == '\n') ++line;
        }
        if (!has_line || line != last_line) {
            ++out.lines;
            last_line = line;
            has_line = true;
        }
        if (out.rows.size() < max_rows) {
            PreviewRow row;
            row.line = line;
            row.before = text.substr(found, target.size());
            row.after = replacement;
            out.rows.push_back(std::move(row));
        }
        position = found + target.size();
    }
    return out;
}

} // namespace cae::replace
