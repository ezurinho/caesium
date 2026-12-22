#pragma once

#include <string>
#include <vector>

namespace cae::linediff {

// 1.98: the two sides are diffed as lines. A side above the cap is refused
// with a summary that says so rather than an O(n*m) hang on a pasted dump.
constexpr size_t kMaxLinesPerSide = 4000;

struct Row {
    enum class Kind { Same, Added, Removed };
    Kind kind = Kind::Same;
    int a = -1;  // 1-based line in the left text, 0 when n/a
    int b = -1;  // 1-based line in the right text, 0 when n/a
    std::string text;
};

struct Summary {
    bool too_big = false;
    size_t same = 0;
    size_t added = 0;
    size_t removed = 0;
};

inline size_t count_lines(const std::string& text) {
    size_t n = 1;
    for (const char c : text) {
        if (c == '\n') ++n;
    }
    return text.empty() ? 0 : n;
}

// Split into lines without keeping terminators. Pure.
inline std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            lines.emplace_back(text, start, text.size() - start);
            break;
        }
        lines.emplace_back(text, start, end - start);
        start = end + 1;
    }
    while (!lines.empty() && lines.back().empty() && count_lines(text) > lines.size()) {
        // keep trailing empties: they are real lines
        break;
    }
    return lines;
}

// LCS line diff, O(n*m) time and space, bounded by kMaxLinesPerSide per side.
// Pure and deterministic.
inline std::vector<Row> diff_lines(const std::vector<std::string>& a,
                                   const std::vector<std::string>& b) {
    const size_t n = a.size();
    const size_t m = b.size();
    std::vector<size_t> lcs((n + 1) * (m + 1), 0);
    for (size_t i = n; i-- > 0;) {
        for (size_t j = m; j-- > 0;) {
            lcs[i * (m + 1) + j] = a[i] == b[j]
                ? lcs[(i + 1) * (m + 1) + (j + 1)] + 1
                : (lcs[(i + 1) * (m + 1) + j] >= lcs[i * (m + 1) + (j + 1)]
                       ? lcs[(i + 1) * (m + 1) + j]
                       : lcs[i * (m + 1) + (j + 1)]);
        }
    }
    std::vector<Row> rows;
    rows.reserve(n + m);
    size_t i = 0, j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) {
            rows.push_back({Row::Kind::Same, static_cast<int>(i) + 1, static_cast<int>(j) + 1, a[i]});
            ++i;
            ++j;
        } else if (lcs[(i + 1) * (m + 1) + j] >= lcs[i * (m + 1) + (j + 1)]) {
            rows.push_back({Row::Kind::Removed, static_cast<int>(i) + 1, 0, a[i]});
            ++i;
        } else {
            rows.push_back({Row::Kind::Added, 0, static_cast<int>(j) + 1, b[j]});
            ++j;
        }
    }
    while (i < n) {
        rows.push_back({Row::Kind::Removed, static_cast<int>(i) + 1, 0, a[i]});
        ++i;
    }
    while (j < m) {
        rows.push_back({Row::Kind::Added, 0, static_cast<int>(j) + 1, b[j]});
        ++j;
    }
    return rows;
}

// One call for the UI: empty texts, the cap, then the LCS walk. A side over
// the cap returns a single "too big" summary instead of rows.
inline std::vector<Row> compare(const std::string& left, const std::string& right,
                                Summary* summary) {
    Summary s;
    if (count_lines(left) > kMaxLinesPerSide || count_lines(right) > kMaxLinesPerSide) {
        s.too_big = true;
        if (summary) *summary = s;
        return {};
    }
    const std::vector<std::string> a = split_lines(left);
    const std::vector<std::string> b = split_lines(right);
    std::vector<Row> rows = diff_lines(a, b);
    for (const Row& r : rows) {
        if (r.kind == Row::Kind::Same) ++s.same;
        else if (r.kind == Row::Kind::Added) ++s.added;
        else ++s.removed;
    }
    if (summary) *summary = s;
    return rows;
}

}  // namespace cae::linediff
