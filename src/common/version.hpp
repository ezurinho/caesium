#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cae {

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

std::optional<Version> parse_version(std::string_view text);
int compare_versions(const Version& left, const Version& right);
std::string version_text(const Version& version);
bool is_newer(std::string_view candidate, std::string_view current);

// Oldest build allowed to load the core and inject. The loaded-module import
// resolver and the thread-hijack fallback (0.75.0) are the baseline: anything
// older is refused even when no update answer is cached or the PC is offline,
// so a stale 0.4x build can never reach the game.
inline constexpr std::string_view kMinSupportedVersion = "0.75.0";

// True when `installed` parses and sits below kMinSupportedVersion. An
// unparseable string is not treated as old (no false alarm on junk).
bool is_below_min_supported(std::string_view installed);

const char* version();

} // namespace cae
