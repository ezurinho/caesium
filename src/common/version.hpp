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

const char* version();

} // namespace cae
