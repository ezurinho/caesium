#include "common/replace.hpp"

#include "common/regex.hpp"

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
                     bool whole_word, bool regex) {
    if (needle.empty()) return 0;
    if (regex) {
        const rx::Result found = rx::find(text, needle, "", match_case);
        if (!found.ok) return 0;
        size_t count = 0;
        for (const rx::Match& m : found.matches) {
            if (whole_word && !word_boundary(text, m.start, m.length)) continue;
            ++count;
        }
        return count;
    }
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
                   const std::string& replacement, bool match_case, bool whole_word,
                   bool regex) {
    Result result;
    result.text = text;
    if (needle.empty()) return result;
    if (regex) {
        const rx::Result found = rx::find(text, needle, replacement, match_case);
        if (!found.ok) return result;
        std::string output;
        output.reserve(text.size());
        size_t copied = 0;
        for (const rx::Match& m : found.matches) {
            if (whole_word && !word_boundary(text, m.start, m.length)) continue;
            output.append(text, copied, m.start - copied);
            if (result.count == 0) {
                result.offset = output.size();
                result.length = m.expanded.size();
            }
            output.append(m.expanded);
            ++result.count;
            copied = m.start + m.length;
        }
        if (result.count == 0) return result;
        output.append(text, copied, text.size() - copied);
        result.text = std::move(output);
        result.ok = true;
        return result;
    }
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
                    const std::string& replacement, bool match_case, bool whole_word,
                    bool regex) {
    Result result;
    result.text = text;
    if (needle.empty()) return result;
    if (regex) {
        const rx::Result found = rx::find(text, needle, replacement, match_case);
        if (!found.ok) return result;
        const rx::Match* pick = nullptr;
        for (const rx::Match& m : found.matches) {
            if (m.start < cursor) continue;
            if (whole_word && !word_boundary(text, m.start, m.length)) continue;
            pick = &m;
            break;
        }
        if (!pick) {
            for (const rx::Match& m : found.matches) {
                if (whole_word && !word_boundary(text, m.start, m.length)) continue;
                pick = &m;
                break;
            }
        }
        if (!pick) return result;
        std::string output;
        output.reserve(text.size() - pick->length + pick->expanded.size());
        output.append(text, 0, pick->start);
        result.offset = output.size();
        output.append(pick->expanded);
        output.append(text, pick->start + pick->length, text.size() - pick->start - pick->length);
        result.text = std::move(output);
        result.length = pick->expanded.size();
        result.count = 1;
        result.ok = true;
        return result;
    }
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

Hit find_next(const std::string& text, size_t cursor, const std::string& needle,
              bool match_case, bool whole_word, bool regex, bool backwards) {
    Hit hit;
    if (needle.empty()) return hit;
    if (regex) {
        const rx::Result found = rx::find(text, needle, "", match_case);
        if (!found.ok) return hit;
        std::vector<rx::Match> ok;
        ok.reserve(found.matches.size());
        for (const rx::Match& m : found.matches) {
            if (whole_word && !word_boundary(text, m.start, m.length)) continue;
            ok.push_back(m);
        }
        if (ok.empty()) return hit;
        if (!backwards) {
            for (const rx::Match& m : ok) {
                if (m.start >= cursor) {
                    hit.found = true;
                    hit.start = m.start;
                    hit.length = m.length;
                    return hit;
                }
            }
            hit.found = true;
            hit.start = ok.front().start;
            hit.length = ok.front().length;
            return hit;
        }
        size_t limit = cursor;
        for (const rx::Match& m : ok) {
            if (m.start + m.length == cursor) {
                limit = m.start;
                break;
            }
        }
        const rx::Match* pick = nullptr;
        for (const rx::Match& m : ok) {
            if (m.start < limit) pick = &m;
        }
        if (!pick) pick = &ok.back();
        hit.found = true;
        hit.start = pick->start;
        hit.length = pick->length;
        return hit;
    }
    const std::string haystack = match_case ? text : lower_ascii(text);
    const std::string target = match_case ? needle : lower_ascii(needle);
    const size_t length = target.size();
    auto boundary = [&](size_t at) {
        if (!whole_word) return true;
        return word_boundary(text, at, length);
    };
    constexpr size_t kNone = std::string::npos;
    size_t position = kNone;
    const bool at_match_end = cursor >= length && cursor <= text.size() &&
                              haystack.compare(cursor - length, length, target) == 0 &&
                              boundary(cursor - length);
    if (backwards) {
        const size_t limit = at_match_end ? cursor - length : cursor;
        size_t from = limit;
        while (from > 0) {
            const size_t found = haystack.rfind(target, from - 1);
            if (found == kNone) break;
            if (boundary(found)) {
                position = found;
                break;
            }
            if (found == 0) break;
            from = found;
        }
        if (position == kNone) {
            from = haystack.size();
            while (from > 0) {
                const size_t found = haystack.rfind(target, from - 1);
                if (found == kNone) break;
                if (boundary(found)) {
                    position = found;
                    break;
                }
                if (found == 0) break;
                from = found;
            }
        }
    } else {
        size_t from = cursor;
        while (from < haystack.size()) {
            const size_t found = haystack.find(target, from);
            if (found == kNone) break;
            if (boundary(found)) {
                position = found;
                break;
            }
            from = found + 1;
        }
        if (position == kNone) {
            from = 0;
            while (from < haystack.size()) {
                const size_t found = haystack.find(target, from);
                if (found == kNone) break;
                if (boundary(found)) {
                    position = found;
                    break;
                }
                from = found + 1;
            }
        }
    }
    if (position == kNone) return hit;
    hit.found = true;
    hit.start = position;
    hit.length = length;
    return hit;
}

Preview preview(const std::string& text, const std::string& needle,
                const std::string& replacement, bool match_case, size_t max_rows,
                bool whole_word, bool regex) {
    Preview out;
    if (needle.empty()) return out;
    if (regex) {
        const rx::Result found = rx::find(text, needle, replacement, match_case);
        if (!found.ok) return out;
        size_t last_line = 0;
        bool has_line = false;
        size_t line = 1;
        size_t counted_to = 0;
        for (const rx::Match& m : found.matches) {
            if (whole_word && !word_boundary(text, m.start, m.length)) continue;
            ++out.count;
            for (; counted_to < m.start; ++counted_to) {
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
                row.before = text.substr(m.start, m.length);
                row.after = m.expanded;
                out.rows.push_back(std::move(row));
            }
        }
        return out;
    }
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
