#include "common/editops.hpp"

#include <algorithm>
#include <vector>

namespace cae::editops {
namespace {

size_t line_start_of(const std::string& text, size_t offset) {
    if (offset > text.size()) offset = text.size();
    if (offset == 0) return 0;
    const size_t nl = text.rfind('\n', offset - 1);
    return nl == std::string::npos ? 0 : nl + 1;
}

size_t line_end_of(const std::string& text, size_t offset) {
    if (offset > text.size()) offset = text.size();
    const size_t nl = text.find('\n', offset);
    return nl == std::string::npos ? text.size() : nl;
}

bool is_blank(const std::string& line) {
    return std::all_of(line.begin(), line.end(), [](unsigned char c) {
        return c == ' ' || c == '\t' || c == '\r';
    });
}

size_t indent_len(const std::string& line) {
    size_t n = 0;
    while (n < line.size() && (line[n] == ' ' || line[n] == '\t')) ++n;
    return n;
}

bool is_commented(const std::string& line) {
    const size_t indent = indent_len(line);
    return line.size() >= indent + 2 && line[indent] == '-' && line[indent + 1] == '-';
}

} // namespace

DupResult duplicate_line(const std::string& text, size_t cursor) {
    DupResult out;
    if (cursor > text.size()) return out;
    const size_t start = line_start_of(text, cursor);
    const size_t end = line_end_of(text, cursor);
    const std::string line = text.substr(start, end - start);
    out.text.reserve(text.size() + line.size() + 1);
    out.text.append(text, 0, end);
    out.text.push_back('\n');
    out.text.append(line);
    out.text.append(text, end, std::string::npos);
    out.cursor = cursor + line.size() + 1;
    out.ok = true;
    return out;
}

CommentResult toggle_comment(const std::string& text, size_t sel_start, size_t sel_end) {
    CommentResult out;
    if (sel_start > text.size() || sel_end > text.size()) return out;
    if (sel_start > sel_end) std::swap(sel_start, sel_end);

    const size_t first_line = line_start_of(text, sel_start);
    size_t last_probe = sel_end;
    // A selection that ends at the very start of a line does not touch that line.
    if (sel_end > sel_start && sel_end > 0 && text[sel_end - 1] == '\n') --last_probe;
    const size_t last_line = line_end_of(text, last_probe);

    // Collect line bounds covered by [first_line, last_line].
    std::vector<std::pair<size_t, size_t>> lines;
    size_t pos = first_line;
    while (true) {
        const size_t end = line_end_of(text, pos);
        lines.emplace_back(pos, end);
        if (end >= last_line || end >= text.size()) break;
        pos = end + 1;
    }

    bool any_content = false;
    bool all_commented = true;
    for (const auto& [ls, le] : lines) {
        std::string line = text.substr(ls, le - ls);
        if (is_blank(line)) continue;
        any_content = true;
        if (!is_commented(line)) all_commented = false;
    }
    if (!any_content) {
        out.ok = true;
        out.commented = false;
        out.text = text;
        out.sel_start = sel_start;
        out.sel_end = sel_end;
        return out;
    }

    const bool uncomment = all_commented;
    struct Edit {
        size_t pos;
        size_t removed;
        size_t inserted;
    };
    std::vector<Edit> edits;
    for (const auto& [ls, le] : lines) {
        const std::string line = text.substr(ls, le - ls);
        if (is_blank(line)) continue;
        const size_t indent = indent_len(line);
        if (uncomment) {
            if (!is_commented(line)) continue;
            size_t remove = 2;
            if (indent + 2 < line.size() && line[indent + 2] == ' ') remove = 3;
            edits.push_back({ls + indent, remove, 0});
        } else {
            if (is_commented(line)) continue;
            edits.push_back({ls + indent, 0, 3});
        }
    }

    std::string result;
    result.reserve(text.size() + edits.size() * 3);
    size_t copied = 0;
    for (const Edit& edit : edits) {
        result.append(text, copied, edit.pos - copied);
        if (edit.inserted > 0) result.append("-- ");
        copied = edit.pos + edit.removed;
    }
    result.append(text, copied, std::string::npos);

    auto map_offset = [&edits](size_t offset) {
        for (const Edit& edit : edits) {
            if (edit.removed == 0) {
                if (offset > edit.pos) offset += edit.inserted;
            } else if (offset >= edit.pos + edit.removed) {
                offset = offset + edit.inserted - edit.removed;
            } else if (offset > edit.pos) {
                offset = edit.pos + edit.inserted;
            }
        }
        return offset;
    };

    out.ok = true;
    out.commented = !uncomment;
    out.sel_start = map_offset(sel_start);
    out.sel_end = map_offset(sel_end);
    out.text = std::move(result);
    return out;
}

namespace {

bool ends_with_word(const std::string& trim, const char* word) {
    const size_t length = std::char_traits<char>::length(word);
    if (trim.size() < length) return false;
    if (trim.compare(trim.size() - length, length, word) != 0) return false;
    if (trim.size() == length) return true;
    const unsigned char before = static_cast<unsigned char>(trim[trim.size() - length - 1]);
    const bool ident = (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') ||
                       (before >= '0' && before <= '9') || before == '_';
    return !ident;
}

std::string trimmed_line(const std::string& line) {
    size_t start = 0;
    while (start < line.size() && (line[start] == ' ' || line[start] == '\t' || line[start] == '\r')) ++start;
    size_t end = line.size();
    while (end > start && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r')) --end;
    return line.substr(start, end - start);
}

bool opens_block_line(const std::string& line) {
    const std::string trim = trimmed_line(line);
    if (trim.empty() || trim.rfind("--", 0) == 0) return false;
    const char last = trim.back();
    if (last == '{' || last == '(' || last == '[') return true;
    if (last == ')' && trim.find("function") != std::string::npos) return true;
    return ends_with_word(trim, "then") || ends_with_word(trim, "do") ||
           ends_with_word(trim, "function") || ends_with_word(trim, "else") ||
           ends_with_word(trim, "repeat");
}

bool is_pair(char open, char close) {
    return (open == '(' && close == ')') || (open == '[' && close == ']') ||
           (open == '{' && close == '}') || (open == '\'' && close == '\'') ||
           (open == '"' && close == '"');
}

char pair_closer(char open) {
    switch (open) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    case '\'': return '\'';
    case '"': return '"';
    default: return 0;
    }
}

TypingResult unchanged(const std::string& text, size_t cursor) {
    TypingResult out;
    out.ok = true;
    out.changed = false;
    out.text = text;
    out.cursor = cursor;
    return out;
}

} // namespace

TypingResult auto_indent(const std::string& text, size_t cursor) {
    if (cursor > text.size()) return TypingResult{};
    if (cursor == 0) return unchanged(text, cursor);
    // The line above the cursor is the code that just got its newline.
    const size_t newline = cursor - 1;
    if (text[newline] != '\n') return unchanged(text, cursor);
    const size_t prev_start = line_start_of(text, newline);
    const std::string prev = text.substr(prev_start, newline - prev_start);
    if (!opens_block_line(prev)) return unchanged(text, cursor);
    TypingResult out;
    out.ok = true;
    out.changed = true;
    out.text = text.substr(0, cursor) + "    " + text.substr(cursor);
    out.cursor = cursor + 4;
    return out;
}

TypingResult auto_pair(const std::string& text, size_t cursor, char typed) {
    if (cursor == 0 || cursor > text.size()) return TypingResult{};
    // Skip-over first: a quote is both an opener and a closer, and when the
    // same quote already sits at the cursor the typed one is a duplicate.
    if ((typed == ')' || typed == ']' || typed == '}' || typed == '\'' || typed == '"') &&
        cursor < text.size() && text[cursor] == typed && text[cursor - 1] == typed) {
        TypingResult out;
        out.ok = true;
        out.changed = true;
        out.text = text;
        out.text.erase(out.text.begin() + static_cast<std::ptrdiff_t>(cursor - 1));
        out.cursor = cursor;
        return out;
    }
    const char closer = pair_closer(typed);
    if (closer != 0) {
        TypingResult out;
        out.ok = true;
        out.changed = true;
        out.text = text;
        out.text.insert(out.text.begin() + static_cast<std::ptrdiff_t>(cursor), closer);
        out.cursor = cursor;
        return out;
    }
    return unchanged(text, cursor);
}

TypingResult pair_backspace(const std::string& text, size_t cursor, char removed) {
    if (cursor > text.size()) return TypingResult{};
    const char closer = pair_closer(removed);
    if (closer == 0 || cursor >= text.size() || text[cursor] != closer) {
        return unchanged(text, cursor);
    }
    TypingResult out;
    out.ok = true;
    out.changed = true;
    out.text = text;
    out.text.erase(out.text.begin() + static_cast<std::ptrdiff_t>(cursor));
    out.cursor = cursor;
    return out;
}

} // namespace cae::editops
