#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::search {

// One open tab as the search sees it: a display name and its text.
struct Source {
    std::string name;
    std::string text;
};

struct Match {
    size_t source = 0;   // index into the sources vector passed to find_all
    int line = 0;        // 0-based line inside the source
    int column = 0;      // 0-based byte offset of the match inside that line
    size_t length = 0;   // byte length of the match
    std::string preview; // the line, trimmed and capped for display
};

struct Result {
    std::vector<Match> matches;
    size_t sources_scanned = 0;
    size_t sources_matched = 0; // sources with at least one match
    bool truncated = false;     // true when max_matches cut the scan short
};

// Searches every source for every occurrence of `query`. An empty query, or
// one longer than a line, yields no matches and still counts the sources.
// Matching is byte-exact (ASCII case folding when match_case is false) and
// non-overlapping: after a hit the scan resumes at the end of the match.
// `max_matches` bounds the work a huge corpus or a one-letter query can ask
// for; when it is reached the result stops early and sets truncated. With
// whole_word, a match must not touch a letter, digit or underscore on either
// side. With regex, query is an ECMAScript regular expression.
Result find_all(const std::vector<Source>& sources, const std::string& query, bool match_case,
                size_t max_matches = 300, bool whole_word = false, bool regex = false);

// "3 matches in 2 tabs", "1 match in 1 tab", "no matches" — for the status line.
std::string summarize(const Result& result);

// Dry-run summary of replacing `query` with `replacement` across every
// source: total matches, how many sources change, and up to `max_rows`
// examples (source index, 1-based line, matched text and replacement).
struct ReplaceRow {
    size_t source = 0;
    size_t line = 0;
    std::string before;
    std::string after;
};

struct ReplacePreview {
    size_t count = 0;
    size_t sources = 0;
    std::vector<ReplaceRow> rows;
};

ReplacePreview preview_replace(const std::vector<Source>& sources, const std::string& query,
                               const std::string& replacement, bool match_case,
                               size_t max_rows = 6, bool whole_word = false, bool regex = false);

} // namespace cae::search
