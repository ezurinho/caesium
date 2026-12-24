#pragma once

#include "common/search.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace cae::wsearch {

// One workspace file as the search sees it: the relative path shown in the
// UI and its text.
struct FileText {
    std::string name;
    std::string text;
};

struct Change {
    size_t file = 0;  // index into the files vector passed to replace_all
    std::string text; // new text for that file
    size_t count = 0; // replacements made in that file
};

struct ApplyResult {
    std::vector<Change> changes;
    size_t total = 0; // replacements across every file
};

// "3 matches in 2 files", "1 match in 1 file", "no matches" — for the status
// line of the workspace search.
std::string summarize(const search::Result& result);

// Replaces every match in every file. Files with no match are left out of
// `changes`; `total` counts every replacement across all files. An empty
// query changes nothing.
ApplyResult replace_all(const std::vector<FileText>& files, const std::string& query,
                        const std::string& replacement, bool match_case,
                        bool whole_word = false, bool regex = false);

} // namespace cae::wsearch
