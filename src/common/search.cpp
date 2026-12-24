#include "common/search.hpp"

#include "common/regex.hpp"
#include "common/replace.hpp"

#include <algorithm>
#include <cctype>

namespace cae::search {

namespace {

constexpr size_t kPreviewBytes = 96;

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool word_boundary(const std::string& text, size_t start, size_t length) {
    if (start > 0 && is_word_char(text[start - 1])) return false;
    if (start + length < text.size() && is_word_char(text[start + length])) return false;
    return true;
}

std::string lower_bytes(const std::string& text, size_t from, size_t count) {
    std::string out;
    out.reserve(count);
    for (size_t i = 0; i < count && from + i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[from + i]);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string preview_of(const std::string& line, size_t column, size_t length) {
    size_t begin = 0;
    size_t end = line.size();
    while (begin < end && (line[begin] == ' ' || line[begin] == '\t')) ++begin;
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r')) {
        --end;
    }
    if (end - begin <= kPreviewBytes) return line.substr(begin, end - begin);

    // Keep the hit visible when the line is long: centre a window on it and
    // mark both cut ends with a single dot so the column stays readable.
    const size_t hit = std::clamp(column, begin, end);
    size_t start = hit > kPreviewBytes / 3 ? hit - kPreviewBytes / 3 : begin;
    if (start < begin) start = begin;
    size_t stop = std::min(end, start + kPreviewBytes);
    if (stop == end) start = end > kPreviewBytes ? end - kPreviewBytes : begin;
    std::string out = line.substr(start, stop - start);
    if (start > begin) out.insert(0, "...");
    if (stop < end) out += "...";
    (void)length;
    return out;
}

} // namespace

Result find_all(const std::vector<Source>& sources, const std::string& query, bool match_case,
                size_t max_matches, bool whole_word, bool regex) {
    Result result;
    result.sources_scanned = sources.size();
    if (query.empty() || max_matches == 0) return result;

    if (regex) {
        bool current_matched = false;
        for (size_t s = 0; s < sources.size(); ++s) {
            const std::string& text = sources[s].text;
            const rx::Result found = rx::find(text, query, "", match_case);
            if (!found.ok) return result;
            int line_number = 0;
            size_t line_start = 0;
            size_t scanned_to = 0;
            for (const rx::Match& m : found.matches) {
                if (whole_word && !word_boundary(text, m.start, m.length)) continue;
                for (; scanned_to < m.start; ++scanned_to) {
                    if (text[scanned_to] == '\n') {
                        ++line_number;
                        line_start = scanned_to + 1;
                    }
                }
                Match match;
                match.source = s;
                match.line = line_number;
                match.column = static_cast<int>(m.start - line_start);
                match.length = m.length;
                size_t line_end = text.find('\n', line_start);
                if (line_end == std::string::npos) line_end = text.size();
                match.preview = preview_of(text.substr(line_start, line_end - line_start),
                                           static_cast<size_t>(match.column), match.length);
                result.matches.push_back(std::move(match));
                if (!current_matched) {
                    current_matched = true;
                    ++result.sources_matched;
                }
                if (result.matches.size() >= max_matches) {
                    result.truncated = true;
                    return result;
                }
            }
            current_matched = false;
        }
        return result;
    }

    const std::string needle = match_case ? query : lower_bytes(query, 0, query.size());
    bool current_matched = false;

    for (size_t s = 0; s < sources.size(); ++s) {
        const std::string& text = sources[s].text;
        size_t line_start = 0;
        int line_number = 0;
        while (line_start <= text.size()) {
            size_t line_end = text.find('\n', line_start);
            if (line_end == std::string::npos) line_end = text.size();
            const size_t line_length = line_end - line_start;
            std::string haystack;
            const std::string* scan = &text;
            if (!match_case) {
                haystack = lower_bytes(text, line_start, line_length);
                scan = &haystack;
            }
            const size_t base = match_case ? line_start : 0;
            size_t pos = 0;
            while (line_length >= needle.size()) {
                const size_t at = scan->find(needle, base + pos);
                if (at == std::string::npos || at + needle.size() > base + line_length) break;
                const size_t absolute = match_case ? at : line_start + at;
                if (whole_word && !word_boundary(text, absolute, needle.size())) {
                    pos = at - base + 1;
                    continue;
                }
                Match match;
                match.source = s;
                match.line = line_number;
                match.column = static_cast<int>(at - base);
                match.length = needle.size();
                match.preview = preview_of(text.substr(line_start, line_length),
                                           static_cast<size_t>(match.column), match.length);
                result.matches.push_back(std::move(match));
                if (!current_matched) {
                    current_matched = true;
                    ++result.sources_matched;
                }
                if (result.matches.size() >= max_matches) {
                    result.truncated = true;
                    return result;
                }
                pos = at - base + needle.size();
            }
            if (line_end == text.size()) break;
            line_start = line_end + 1;
            ++line_number;
        }
        current_matched = false;
    }
    return result;
}

std::string summarize(const Result& result) {
    if (result.matches.empty()) return "no matches";
    const size_t matches = result.matches.size();
    const size_t tabs = result.sources_matched;
    std::string out = std::to_string(matches) + (matches == 1 ? " match" : " matches") + " in " +
                      std::to_string(tabs) + (tabs == 1 ? " tab" : " tabs");
    if (result.truncated) out += " (first " + std::to_string(matches) + " shown)";
    return out;
}

ReplacePreview preview_replace(const std::vector<Source>& sources, const std::string& query,
                               const std::string& replacement, bool match_case,
                               size_t max_rows, bool whole_word, bool regex) {
    ReplacePreview out;
    if (query.empty()) return out;
    for (size_t s = 0; s < sources.size(); ++s) {
        const replace::Preview one = replace::preview(sources[s].text, query, replacement,
                                                      match_case, max_rows, whole_word, regex);
        if (one.count == 0) continue;
        out.count += one.count;
        ++out.sources;
        for (const replace::PreviewRow& row : one.rows) {
            if (out.rows.size() >= max_rows) break;
            ReplaceRow item;
            item.source = s;
            item.line = row.line;
            item.before = row.before;
            item.after = row.after;
            out.rows.push_back(std::move(item));
        }
    }
    return out;
}

} // namespace cae::search
