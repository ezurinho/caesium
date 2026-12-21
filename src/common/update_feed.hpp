#pragma once

#include <string>
#include <string_view>

namespace cae::update_feed {

// The subset of a GitHub "releases/latest" document the updater needs. Pure
// parsing lives in common so it builds and tests on every platform, while the
// WinHTTP fetching stays in the UI layer.
struct Release {
    bool ok = false;
    bool newer = false;
    std::string installed;
    std::string version;
    std::string release_url;
    std::string notes;
    std::string exe_url;
    std::string sums_url;
    std::string error;
};

Release parse_release(std::string_view body, std::string_view installed_version);

// Fallback for when api.github.com is rate limited or down: GitHub redirects
// /releases/latest to /releases/tag/vX.Y.Z, so the final HTML page carries the
// tag. Builds the standard asset URLs (caesium.exe, SHA256SUMS.txt) under the
// tag. Returns ok=false when no tag is found.
Release parse_latest_page(std::string_view html, std::string_view installed_version);

// Returns the lowercase 64-char SHA-256 for `asset_name` from a
// SHA256SUMS.txt body (`<hex>  <name>` or `<hex> *<name>`), or an empty string.
// A leading BOM and CRLF line endings are tolerated.
std::string checksum_for(std::string_view sums_text, std::string_view asset_name);

// Plain-text form of a release body for the panel and the update chip. GitHub
// bodies are markdown (`## 0.82.1 - attach preflight`, `**bold**`, `- item`,
// `[text](url)`, backticks); the panel draws text only, so the markers are
// dropped per line, heading hashes and blockquote signs removed, and bullets
// kept as "- ". CRLF is folded to "\n". Empty when the body is empty.
std::string notes_plain(std::string_view notes);

// One short line for the top-bar update chip: the first non-empty line of
// notes_plain, with a 96-character cap on a word boundary ("..." appended).
// Empty when there is no usable line.
std::string notes_headline(std::string_view notes);

} // namespace cae::update_feed
