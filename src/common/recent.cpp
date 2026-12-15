#include "common/recent.hpp"

#include <cctype>

namespace cae::recent {

namespace {

std::string trimmed(const std::string& value) {
    size_t start = 0;
    size_t end = value.size();
    while (start < end && std::isspace(static_cast<unsigned char>(value[start]))) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return value.substr(start, end - start);
}

} // namespace

std::string key(const std::string& path) {
    std::string out;
    out.reserve(path.size());
    for (const char c : path) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (c == '\\') {
            out.push_back('/');
        } else if (std::isalpha(u) != 0) {
            out.push_back(static_cast<char>(std::tolower(u)));
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::vector<std::string> push(const std::vector<std::string>& list, const std::string& path) {
    const std::string clean = trimmed(path);
    if (clean.empty()) return list;

    std::vector<std::string> out;
    out.reserve(kMaxRecent);
    out.push_back(clean);
    const std::string wanted = key(clean);
    for (const std::string& entry : list) {
        if (out.size() >= kMaxRecent) break;
        if (entry.empty()) continue;
        if (key(entry) == wanted) continue;
        out.push_back(entry);
    }
    return out;
}

std::vector<std::string> drop(const std::vector<std::string>& list, const std::string& path) {
    const std::string wanted = key(trimmed(path));
    std::vector<std::string> out;
    out.reserve(list.size());
    for (const std::string& entry : list) {
        if (!wanted.empty() && key(entry) == wanted) continue;
        out.push_back(entry);
    }
    return out;
}

std::string label(const std::string& path) {
    const size_t cut = path.find_last_of("\\/");
    if (cut == std::string::npos) return path;
    return path.substr(cut + 1);
}

} // namespace cae::recent
