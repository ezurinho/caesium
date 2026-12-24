#include "common/require_links.hpp"

#include <cctype>

namespace cae::reqlinks {
namespace {

struct Tok {
    enum class Kind { Ident, String, Punct };
    Kind kind = Kind::Punct;
    std::string text;
    size_t start = 0;
    size_t end = 0;
    int line = 1;
    int column = 0;
};

size_t long_open(const std::string& text, size_t at) {
    if (at >= text.size() || text[at] != '[') return 0;
    size_t i = at + 1;
    while (i < text.size() && text[i] == '=') ++i;
    if (i < text.size() && text[i] == '[') return i - at + 1;
    return 0;
}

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

std::vector<Tok> tokenize(const std::string& text) {
    std::vector<Tok> out;
    size_t i = 0;
    int line = 1;
    size_t line_start = 0;
    auto advance_lines = [&](size_t from, size_t to) {
        for (size_t k = from; k < to && k < text.size(); ++k) {
            if (text[k] == '\n') {
                ++line;
                line_start = k + 1;
            }
        }
    };
    auto push = [&](Tok::Kind kind, size_t start, size_t end) {
        Tok t;
        t.kind = kind;
        t.start = start;
        t.end = end;
        t.line = line;
        t.column = static_cast<int>(start - line_start);
        out.push_back(std::move(t));
    };
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\n') {
            ++line;
            line_start = i + 1;
            ++i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }
        if (c == '-' && i + 1 < text.size() && text[i + 1] == '-') {
            const size_t open = long_open(text, i + 2);
            if (open > 0) {
                const size_t close = long_close(text, i + 2, open);
                advance_lines(i, close);
                i = close;
            } else {
                size_t j = i + 2;
                while (j < text.size() && text[j] != '\n') ++j;
                i = j;
            }
            continue;
        }
        if (c == '[') {
            const size_t open = long_open(text, i);
            if (open > 0) {
                const size_t close = long_close(text, i, open);
                advance_lines(i, close);
                i = close;
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            const size_t start = i;
            size_t j = i + 1;
            std::string content;
            while (j < text.size()) {
                const char d = text[j];
                if (d == '\\' && j + 1 < text.size()) {
                    content.push_back(text[j]);
                    content.push_back(text[j + 1]);
                    j += 2;
                    continue;
                }
                if (d == c || d == '\n') break;
                content.push_back(d);
                ++j;
            }
            const size_t end = (j < text.size() && text[j] == c) ? j + 1 : j;
            push(Tok::Kind::String, start, end);
            out.back().text = content;
            i = end;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            size_t j = i + 1;
            while (j < text.size() &&
                   (std::isalnum(static_cast<unsigned char>(text[j])) || text[j] == '_')) {
                ++j;
            }
            push(Tok::Kind::Ident, i, j);
            out.back().text = text.substr(i, j - i);
            i = j;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i + 1;
            while (j < text.size() &&
                   (std::isalnum(static_cast<unsigned char>(text[j])) || text[j] == '.' ||
                    text[j] == '_')) {
                ++j;
            }
            i = j;
            continue;
        }
        push(Tok::Kind::Punct, i, i + 1);
        out.back().text = std::string(1, c);
        ++i;
    }
    return out;
}

std::string dir_of(const std::string& file) {
    const size_t slash = file.find_last_of('/');
    return slash == std::string::npos ? std::string() : file.substr(0, slash);
}

std::string lower_ascii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

bool find_file(const std::vector<std::string>& files, const std::string& candidate,
               std::string& matched) {
    for (const std::string& f : files) {
        if (f == candidate) {
            matched = f;
            return true;
        }
    }
    const std::string lower = lower_ascii(candidate);
    for (const std::string& f : files) {
        if (lower_ascii(f) == lower) {
            matched = f;
            return true;
        }
    }
    return false;
}

} // namespace

std::string normalize_path(const std::string& path) {
    std::vector<std::string> parts;
    std::string cur;
    bool escaped = false;
    auto flush = [&]() {
        if (cur.empty() || cur == ".") {
            cur.clear();
            return;
        }
        if (cur == "..") {
            if (parts.empty()) {
                escaped = true;
            } else {
                parts.pop_back();
            }
            cur.clear();
            return;
        }
        parts.push_back(cur);
        cur.clear();
    };
    for (char c : path) {
        if (c == '/' || c == '\\') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
    if (escaped) return {};
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out.push_back('/');
        out += parts[i];
    }
    return out;
}

Resolved resolve(const std::string& raw, const std::string& file,
                 const std::vector<std::string>& files) {
    Resolved out;
    if (raw.empty()) return out;
    std::string base;
    std::string rest;
    const bool dot_relative = raw == "." || raw == ".." || raw.rfind("./", 0) == 0 ||
                              raw.rfind("../", 0) == 0;
    if (dot_relative) {
        base = dir_of(file);
        rest = raw;
    } else if (raw.rfind("@self/", 0) == 0) {
        base = dir_of(file);
        rest = raw.substr(6);
    } else if (raw.rfind("@game/", 0) == 0) {
        base.clear();
        rest = raw.substr(6);
    } else if (raw[0] == '@') {
        return out;
    } else if (raw[0] == '/') {
        base.clear();
        rest = raw.substr(1);
    } else {
        base = dir_of(file);
        rest = raw;
    }
    const std::string joined = base.empty() ? rest : base + "/" + rest;
    const std::string candidate = normalize_path(joined);
    if (candidate.empty()) return out;
    const std::string tries[] = {
        candidate,
        candidate + ".luau",
        candidate + ".lua",
        candidate + "/init.luau",
        candidate + "/init.lua",
    };
    std::string matched;
    for (const std::string& t : tries) {
        if (find_file(files, t, matched)) {
            out.path = matched;
            out.exists = true;
            return out;
        }
    }
    out.path = candidate;
    out.exists = false;
    return out;
}

std::vector<Link> scan(const std::string& text, const std::string& file,
                       const std::vector<std::string>& files) {
    std::vector<Link> out;
    const std::vector<Tok> toks = tokenize(text);
    for (size_t i = 0; i < toks.size(); ++i) {
        const Tok& t = toks[i];
        if (t.kind != Tok::Kind::Ident || t.text != "require") continue;
        if (i > 0 && toks[i - 1].kind == Tok::Kind::Punct &&
            (toks[i - 1].text == "." || toks[i - 1].text == ":")) {
            continue;
        }
        size_t j = i + 1;
        if (j < toks.size() && toks[j].kind == Tok::Kind::Punct && toks[j].text == "(") ++j;
        if (j >= toks.size() || toks[j].kind != Tok::Kind::String) continue;
        const Tok& s = toks[j];
        Link link;
        link.line = s.line;
        link.column = s.column;
        link.start = s.start;
        link.end = s.end;
        link.raw = s.text;
        const Resolved r = resolve(s.text, file, files);
        link.target = r.path;
        link.exists = r.exists;
        out.push_back(std::move(link));
    }
    return out;
}

} // namespace cae::reqlinks
