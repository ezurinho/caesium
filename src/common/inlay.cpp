#include "common/inlay.hpp"

#include "common/complete.hpp"

#include <cctype>
#include <map>
#include <utility>

namespace cae::inlay {
namespace {

bool is_word_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool starts_with(const std::string& s, size_t at, const char* word) {
    size_t i = 0;
    while (word[i] != '\0') {
        if (at + i >= s.size() || s[at + i] != word[i]) return false;
        ++i;
    }
    return true;
}

void skip_spaces(const std::string& s, size_t& at) {
    while (at < s.size() && (s[at] == ' ' || s[at] == '\t')) ++at;
}

bool read_ident(const std::string& s, size_t& at, std::string& out) {
    if (at >= s.size() || !(std::isalpha(static_cast<unsigned char>(s[at])) != 0 || s[at] == '_')) {
        return false;
    }
    const size_t start = at;
    while (at < s.size() && is_word_char(s[at])) ++at;
    out = s.substr(start, at - start);
    return true;
}

// Byte column where the code on the line ends, before a trailing comment.
int code_end_column(const std::string& line) {
    char quote = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (quote != 0) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        if (c == '-' && i + 1 < line.size() && line[i + 1] == '-') {
            size_t end = i;
            while (end > 0 && (line[end - 1] == ' ' || line[end - 1] == '\t')) --end;
            return static_cast<int>(end);
        }
    }
    size_t end = line.size();
    while (end > 0 && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r')) --end;
    return static_cast<int>(end);
}

} // namespace

std::vector<Hint> hints_for(std::string_view source) {
    std::vector<Hint> hints;
    const std::string document(source);
    const std::map<std::string, std::string> types = complete::type_hints(document);
    if (types.empty()) return hints;
    int line_no = 0;
    size_t pos = 0;
    while (pos <= document.size()) {
        size_t end = document.find('\n', pos);
        if (end == std::string::npos) end = document.size();
        std::string line = document.substr(pos, end - pos);
        ++line_no;
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t at = 0;
        skip_spaces(line, at);
        bool has_local = false;
        if (starts_with(line, at, "local") && (at + 5 >= line.size() || !is_word_char(line[at + 5]))) {
            at += 5;
            skip_spaces(line, at);
            has_local = true;
        }
        std::string name;
        if (has_local && read_ident(line, at, name)) {
            skip_spaces(line, at);
            if (at < line.size() && line[at] == '=') {
                const auto it = types.find(name);
                if (it != types.end() && !it->second.empty()) {
                    Hint hint;
                    hint.line = line_no;
                    hint.column = code_end_column(line);
                    hint.text = ": " + it->second;
                    hints.push_back(std::move(hint));
                }
            }
        }
        if (end == document.size()) break;
    }
    return hints;
}

} // namespace cae::inlay
