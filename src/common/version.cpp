#include "common/version.hpp"

#include <charconv>
#include <tuple>

namespace cae {

namespace {

bool parse_component(std::string_view text, int& out) {
    if (text.empty()) return false;
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size()) return false;
    if (value < 0) return false;
    out = value;
    return true;
}

std::string_view trim_prefix(std::string_view text) {
    while (!text.empty() && (text.front() == 'v' || text.front() == 'V' || text.front() == ' ')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    return text;
}

} // namespace

std::optional<Version> parse_version(std::string_view text) {
    text = trim_prefix(text);
    const size_t first = text.find('.');
    if (first == std::string_view::npos) return std::nullopt;
    const size_t second = text.find('.', first + 1);
    if (second == std::string_view::npos) return std::nullopt;
    const size_t suffix = text.find_first_of("-+", second + 1);
    const std::string_view tail =
        suffix == std::string_view::npos ? text.substr(second + 1) : text.substr(second + 1, suffix - second - 1);

    Version version;
    if (!parse_component(text.substr(0, first), version.major)) return std::nullopt;
    if (!parse_component(text.substr(first + 1, second - first - 1), version.minor)) {
        return std::nullopt;
    }
    if (!parse_component(tail, version.patch)) return std::nullopt;
    return version;
}

int compare_versions(const Version& left, const Version& right) {
    if (left.major != right.major) return left.major < right.major ? -1 : 1;
    if (left.minor != right.minor) return left.minor < right.minor ? -1 : 1;
    if (left.patch != right.patch) return left.patch < right.patch ? -1 : 1;
    return 0;
}

std::string version_text(const Version& version) {
    return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
           std::to_string(version.patch);
}

bool is_newer(std::string_view candidate, std::string_view current) {
    const auto next = parse_version(candidate);
    const auto installed = parse_version(current);
    if (!next || !installed) return false;
    return compare_versions(*next, *installed) > 0;
}

bool is_below_min_supported(std::string_view installed) {
    const auto current = parse_version(installed);
    const auto minimum = parse_version(kMinSupportedVersion);
    if (!current || !minimum) return false;
    return compare_versions(*current, *minimum) < 0;
}

const char* version() { return CAESIUM_VERSION; }

} // namespace cae
