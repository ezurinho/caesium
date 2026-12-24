#include "common/todos.hpp"

#include <cctype>
#include <set>

namespace cae::todos {
namespace {

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

char lower_char(char c) {
    if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
    return c;
}

std::string lower_ascii(std::string value) {
    for (char& c : value) c = lower_char(c);
    return value;
}

// Length of the long bracket opener at `at` (`[[` -> 2, `[=[` -> 3), or 0.
size_t long_open(const std::string& text, size_t at) {
    if (at >= text.size() || text[at] != '[') return 0;
    size_t i = at + 1;
    while (i < text.size() && text[i] == '=') ++i;
    if (i < text.size() && text[i] == '[') return i - at + 1;
    return 0;
}

// End offset just past the matching closer of a long bracket opened at `at`.
size_t long_close(const std::string& text, size_t at, size_t open_len) {
    const size_t equals = open_len - 2;
    size_t i = at + open_len;
    while (i < text.size()) {
        if (text[i] == ']') {
            size_t j = i + 1;
            size_t seen = 0;
            while (j < text.size() && text[j] == '=' && seen < equals) {
                ++j;
                ++seen;
            }
            if (seen == equals && j < text.size() && text[j] == ']') return j + 1;
        }
        ++i;
    }
    return text.size();
}

const char* const kTags[] = {"TODO", "FIXME", "HACK", "NOTE", "BUG", "XXX"};

// Tag at `at` in `text` when it has word boundaries on both sides.
const char* tag_at(const std::string& text, size_t at, size_t end) {
    if (at > 0 && is_word_char(text[at - 1])) return nullptr;
    for (const char* tag : kTags) {
        const size_t n = std::char_traits<char>::length(tag);
        if (at + n > end) continue;
        bool same = true;
        for (size_t k = 0; k < n; ++k) {
            if (lower_char(text[at + k]) != lower_char(tag[k])) {
                same = false;
                break;
            }
        }
        if (!same) continue;
        if (at + n < end && is_word_char(text[at + n])) continue;
        return tag;
    }
    return nullptr;
}

std::string trim_text(const std::string& value) {
    size_t begin = 0;
    size_t end = value.size();
    while (begin < end && (value[begin] == ' ' || value[begin] == '\t' || value[begin] == '\r')) {
        ++begin;
    }
    while (end > begin &&
           (value[end - 1] == ' ' || value[end - 1] == '\t' || value[end - 1] == '\r')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

std::string cap_text(const std::string& value, size_t max_bytes) {
    if (value.size() <= max_bytes) return value;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut;
    return value.substr(0, cut) + "...";
}

// Scans one comment body [begin, end) for the first tag and adds an item.
// `line` and `line_start` describe the position of `begin`.
void scan_comment(const std::string& text, int line, size_t line_start, size_t begin, size_t end,
                  const std::string& file, std::vector<Item>& out, size_t max_items) {
    if (out.size() >= max_items) return;
    for (size_t p = begin; p < end; ++p) {
        const char* tag = tag_at(text, p, end);
        if (!tag) continue;
        int tag_line = line;
        size_t tag_line_start = line_start;
        for (size_t k = begin; k < p; ++k) {
            if (text[k] == '\n') {
                ++tag_line;
                tag_line_start = k + 1;
            }
        }
        Item item;
        item.tag = tag;
        item.file = file;
        item.line = tag_line;
        item.column = static_cast<int>(p - tag_line_start);
        const size_t n = std::char_traits<char>::length(tag);
        size_t line_end = text.find('\n', p);
        if (line_end == std::string::npos || line_end > end) line_end = end;
        std::string rest = trim_text(text.substr(p + n, line_end - p - n));
        while (!rest.empty() && (rest[0] == ':' || rest[0] == '-' || rest[0] == '=')) {
            rest.erase(0, 1);
            rest = trim_text(rest);
        }
        item.text = cap_text(rest, 80);
        out.push_back(std::move(item));
        return;
    }
}

} // namespace

std::vector<Item> scan(const std::string& text, const std::string& file, size_t max_items) {
    std::vector<Item> out;
    if (max_items == 0) return out;
    size_t i = 0;
    int line = 1;
    size_t line_start = 0;
    auto advance = [&](size_t from, size_t to) {
        for (size_t k = from; k < to && k < text.size(); ++k) {
            if (text[k] == '\n') {
                ++line;
                line_start = k + 1;
            }
        }
    };
    while (i < text.size() && out.size() < max_items) {
        const char c = text[i];
        if (c == '-' && i + 1 < text.size() && text[i + 1] == '-') {
            const size_t open = long_open(text, i + 2);
            if (open > 0) {
                const size_t close = long_close(text, i + 2, open);
                const size_t body_begin = i + 2 + open;
                const size_t body_end = close >= open ? close - open : close;
                scan_comment(text, line, line_start, body_begin, body_end, file, out, max_items);
                advance(i, close);
                i = close;
            } else {
                size_t end = text.find('\n', i + 2);
                if (end == std::string::npos) end = text.size();
                scan_comment(text, line, line_start, i + 2, end, file, out, max_items);
                i = end;
            }
            continue;
        }
        if (c == '[') {
            const size_t open = long_open(text, i);
            if (open > 0) {
                const size_t close = long_close(text, i, open);
                advance(i, close);
                i = close;
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < text.size()) {
                if (text[j] == '\\' && j + 1 < text.size()) {
                    j += 2;
                    continue;
                }
                if (text[j] == c || text[j] == '\n') break;
                ++j;
            }
            i = (j < text.size() && text[j] == c) ? j + 1 : j;
            continue;
        }
        if (c == '\n') {
            ++line;
            line_start = i + 1;
        }
        ++i;
    }
    return out;
}

std::vector<Item> filter(const std::vector<Item>& items, const std::string& query) {
    if (query.empty()) return items;
    const std::string needle = lower_ascii(query);
    std::vector<Item> out;
    out.reserve(items.size());
    for (const Item& item : items) {
        if (lower_ascii(item.tag).find(needle) != std::string::npos ||
            lower_ascii(item.file).find(needle) != std::string::npos ||
            lower_ascii(item.text).find(needle) != std::string::npos) {
            out.push_back(item);
        }
    }
    return out;
}

std::string summarize(const std::vector<Item>& items, size_t files_scanned) {
    if (items.empty()) return "no todos";
    std::set<std::string> files;
    for (const Item& item : items) files.insert(item.file);
    const size_t count = items.size();
    const size_t file_count = files.empty() ? files_scanned : files.size();
    std::string out = std::to_string(count) + (count == 1 ? " todo" : " todos") + " in " +
                      std::to_string(file_count) + (file_count == 1 ? " file" : " files");
    return out;
}

} // namespace cae::todos
