#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cae::signature {

// IDA-style byte pattern: hex pairs plus '?' / '??' wildcards, separated by
// spaces. The scanner is a pure byte search and is unit-tested; the core DLL
// uses it against the loaded Roblox module with guarded reads.
struct Pattern {
    std::vector<int> bytes; // -1 means wildcard
};

std::optional<Pattern> compile(std::string_view text, std::string& error);

// Finds the first match at or after `start`. Returns the offset into `data`.
std::optional<size_t> find(const uint8_t* data, size_t size, const Pattern& pattern,
                           size_t start = 0);

} // namespace cae::signature
