#include "common/update_feed.hpp"

#include "common/json.hpp"
#include "common/version.hpp"

#include <cctype>

namespace cae::update_feed {

namespace {

bool is_hex_digest(std::string_view text) {
    if (text.size() != 64) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

std::string lower_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string trim_ascii(std::string_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r')) ++begin;
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) --end;
    return std::string(text.substr(begin, end - begin));
}

} // namespace

Release parse_release(std::string_view body, std::string_view installed_version) {
    Release out;
    out.installed = std::string(installed_version);
    std::string parse_error;
    const auto release = json::parse(body, parse_error);
    if (!release || !release->is_object()) {
        out.error = "release feed is not valid JSON: " + parse_error;
        return out;
    }
    const std::string tag = release->find("tag_name") ? release->find("tag_name")->as_string() : "";
    const std::string version_text =
        tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
    if (!parse_version(version_text).has_value()) {
        out.error = "latest release tag is not a version: " + tag;
        return out;
    }
    out.ok = true;
    out.version = version_text;
    out.newer = is_newer(version_text, installed_version);
    out.release_url = release->find("html_url") ? release->find("html_url")->as_string() : "";
    out.notes = release->find("body") ? release->find("body")->as_string() : "";
    if (const auto* assets = release->find("assets"); assets && assets->is_array()) {
        for (const auto& asset : assets->items()) {
            const std::string name = asset.find("name") ? asset.find("name")->as_string() : "";
            const std::string url =
                asset.find("browser_download_url") ? asset.find("browser_download_url")->as_string()
                                                   : "";
            if (name == "caesium.exe") out.exe_url = url;
            if (name == "SHA256SUMS.txt") out.sums_url = url;
        }
    }
    return out;
}

std::string checksum_for(std::string_view sums_text, std::string_view asset_name) {
    if (sums_text.substr(0, 3) == "\xEF\xBB\xBF") sums_text.remove_prefix(3);
    size_t position = 0;
    while (position < sums_text.size()) {
        const size_t end = sums_text.find('\n', position);
        const std::string_view raw =
            sums_text.substr(position, end == std::string_view::npos ? std::string_view::npos
                                                                     : end - position);
        position = end == std::string_view::npos ? sums_text.size() : end + 1;
        const std::string line = trim_ascii(raw);
        if (line.size() < 66) continue;
        const std::string_view digest(line.data(), 64);
        if (!is_hex_digest(digest)) continue;
        if (line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) continue;
        if (line.compare(66, std::string::npos, asset_name) == 0) {
            return lower_ascii(digest);
        }
    }
    return {};
}

} // namespace cae::update_feed
