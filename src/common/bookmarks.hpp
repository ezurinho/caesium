#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::bookmarks {

// A tab keeps at most this many bookmarked lines; the cap keeps tabs.json and
// the gutter marker set bounded no matter how long the session runs.
constexpr size_t kMaxBookmarks = 64;

// Adds `line` (0-based) keeping the list sorted and unique. Returns false when
// the line is already marked or the list is at the cap; nothing changes then.
bool add(std::vector<int>& lines, int line);

// Drops `line` from the list. Returns false when it was not bookmarked.
bool remove(std::vector<int>& lines, int line);

// Adds the line when it is not marked, removes it otherwise. Returns true when
// the line is bookmarked after the call. A full list leaves the line unmarked.
bool toggle(std::vector<int>& lines, int line);

// Empty list, empty text.
void clear(std::vector<int>& lines);

// Next bookmarked line strictly after `from`, wrapping to the first entry when
// nothing follows. Returns -1 when the list is empty.
int next(const std::vector<int>& lines, int from);

// Previous bookmarked line strictly before `from`, wrapping to the last entry
// when nothing precedes it. Returns -1 when the list is empty.
int previous(const std::vector<int>& lines, int from);

// Entries that fall inside a document of `line_count` lines, sorted. Lines
// past the end (after edits shortened the file) are left out.
std::vector<int> inside(const std::vector<int>& lines, int line_count);

// "3 bookmarks", "1 bookmark" or "no bookmarks" for the status line.
std::string summary(const std::vector<int>& lines);

} // namespace cae::bookmarks
