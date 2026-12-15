#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::recent {

inline constexpr size_t kMaxRecent = 8;

// Comparison key for a Windows path: lowercase ASCII and forward slashes.
// The same file can arrive with either separator or any letter case.
std::string key(const std::string& path);

// Puts a file at the front of the list. Empty paths are ignored, duplicates
// (by key) move to the front, and the list is capped at kMaxRecent.
std::vector<std::string> push(const std::vector<std::string>& list, const std::string& path);

// Drops one path (by key) from the list so a missing file leaves no ghost row.
std::vector<std::string> drop(const std::vector<std::string>& list, const std::string& path);

// Last component of a path, for the palette label.
std::string label(const std::string& path);

} // namespace cae::recent
