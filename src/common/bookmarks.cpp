#include "common/bookmarks.hpp"

#include <algorithm>

namespace cae::bookmarks {

bool add(std::vector<int>& lines, int line) {
    if (line < 0) return false;
    if (std::find(lines.begin(), lines.end(), line) != lines.end()) return false;
    if (lines.size() >= kMaxBookmarks) return false;
    lines.push_back(line);
    std::sort(lines.begin(), lines.end());
    return true;
}

bool remove(std::vector<int>& lines, int line) {
    const auto it = std::find(lines.begin(), lines.end(), line);
    if (it == lines.end()) return false;
    lines.erase(it);
    return true;
}

bool toggle(std::vector<int>& lines, int line) {
    if (line < 0) return false;
    if (remove(lines, line)) return false;
    return add(lines, line);
}

void clear(std::vector<int>& lines) { lines.clear(); }

int next(const std::vector<int>& lines, int from) {
    if (lines.empty()) return -1;
    for (int line : lines) {
        if (line > from) return line;
    }
    return lines.front();
}

int previous(const std::vector<int>& lines, int from) {
    if (lines.empty()) return -1;
    for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
        if (*it < from) return *it;
    }
    return lines.back();
}

std::vector<int> inside(const std::vector<int>& lines, int line_count) {
    std::vector<int> out;
    if (line_count <= 0) return out;
    out.reserve(lines.size());
    for (int line : lines) {
        if (line >= 0 && line < line_count) out.push_back(line);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string summary(const std::vector<int>& lines) {
    if (lines.empty()) return "no bookmarks";
    if (lines.size() == 1) return "1 bookmark";
    return std::to_string(lines.size()) + " bookmarks";
}

} // namespace cae::bookmarks
