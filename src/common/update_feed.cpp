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

std::string html_unescape(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '&') {
            out.push_back(text[i]);
            continue;
        }
        const std::string_view rest = text.substr(i);
        const auto take = [&](std::string_view entity, char ch) {
            if (rest.substr(0, entity.size()) == entity) {
                out.push_back(ch);
                i += entity.size() - 1;
                return true;
            }
            return false;
        };
        if (take("&amp;", '&') || take("&quot;", '"') || take("&#39;", '\'') ||
            take("&#x27;", '\'') || take("&lt;", '<') || take("&gt;", '>')) {
            continue;
        }
        out.push_back('&');
    }
    return out;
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
            const std::string digest =
                asset.find("digest") ? asset.find("digest")->as_string() : "";
            if (name == "caesium.exe") {
                out.exe_url = url;
                out.exe_digest = digest;
            } else if (name == "caesium-core.dll") {
                out.core_url = url;
                out.core_digest = digest;
            } else if (name == "caesium-sandbox.exe") {
                out.sandbox_url = url;
                out.sandbox_digest = digest;
            } else if (name == "caesium-signatures.json") {
                out.signatures_url = url;
                out.signatures_digest = digest;
            } else if (name == "SHA256SUMS.txt") {
                out.sums_url = url;
            }
        }
    }
    return out;
}

UpdatePlan plan_update(const Release& release, std::string_view sums_text) {
    UpdatePlan plan;
    if (!release.ok) {
        plan.error = release.error.empty() ? "release feed is not valid" : release.error;
        return plan;
    }
    struct Slot {
        const char* name;
        const std::string* url;
        const std::string* digest;
        bool required;
    };
    const Slot slots[] = {
        {"caesium.exe", &release.exe_url, &release.exe_digest, true},
        {"caesium-core.dll", &release.core_url, &release.core_digest, true},
        {"caesium-sandbox.exe", &release.sandbox_url, &release.sandbox_digest, false},
        {"caesium-signatures.json", &release.signatures_url, &release.signatures_digest, false},
    };
    for (const Slot& slot : slots) {
        const std::string expected = checksum_for(sums_text, slot.name);
        const bool has_url = !slot.url->empty();
        const bool has_sum = !expected.empty();
        if (!has_url && !has_sum) {
            if (slot.required) {
                plan.error = std::string("the latest release has no ") + slot.name + " asset";
                plan.files.clear();
                return plan;
            }
            continue;
        }
        if (!has_url) {
            plan.error = std::string("the latest release has no ") + slot.name + " asset";
            plan.files.clear();
            return plan;
        }
        if (!has_sum) {
            plan.error = std::string("SHA256SUMS.txt has no line for ") + slot.name;
            plan.files.clear();
            return plan;
        }
        if (!slot.digest->empty()) {
            const std::string digest = lower_ascii(*slot.digest);
            const std::string prefix = "sha256:";
            if (digest.size() > prefix.size() && digest.compare(0, prefix.size(), prefix) == 0) {
                const std::string hex = digest.substr(prefix.size());
                if (is_hex_digest(hex) && hex != expected) {
                    plan.error = std::string("SHA256SUMS.txt does not match the GitHub digest for ") +
                                 slot.name;
                    plan.files.clear();
                    return plan;
                }
            }
        }
        plan.files.push_back({slot.name, *slot.url, expected});
    }
    plan.ok = true;
    return plan;
}

Release parse_latest_page(std::string_view html, std::string_view installed_version) {
    Release out;
    out.installed = std::string(installed_version);
    // Prefer the canonical release link; fall back to any releases/tag/vX.Y.Z mention.
    const std::string marker = "/ezurinho/caesium/releases/tag/";
    std::string_view tag;
    if (const size_t at = html.find(marker); at != std::string_view::npos) {
        const size_t begin = at + marker.size();
        size_t end = begin;
        while (end < html.size()) {
            const char c = html[end];
            const bool ok = (c >= '0' && c <= '9') || c == '.' || (end == begin && (c == 'v' || c == 'V'));
            if (!ok) break;
            ++end;
        }
        tag = html.substr(begin, end - begin);
    }
    const std::string version_text =
        tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? std::string(tag.substr(1)) : std::string(tag);
    if (!parse_version(version_text).has_value()) {
        out.error = "releases page has no version tag";
        return out;
    }
    const std::string base = "https://github.com/ezurinho/caesium/releases/download/v" + version_text + "/";
    out.ok = true;
    out.version = version_text;
    out.newer = is_newer(version_text, installed_version);
    out.release_url = "https://github.com/ezurinho/caesium/releases/tag/v" + version_text;
    out.exe_url = base + "caesium.exe";
    out.core_url = base + "caesium-core.dll";
    out.sandbox_url = base + "caesium-sandbox.exe";
    out.signatures_url = base + "caesium-signatures.json";
    out.sums_url = base + "SHA256SUMS.txt";
    // Short note from the page description; the API body is preferred when it works.
    const std::string meta = "<meta name=\"description\" content=\"";
    if (const size_t at = html.find(meta); at != std::string_view::npos) {
        const size_t begin = at + meta.size();
        const size_t end = html.find('"', begin);
        if (end != std::string_view::npos) {
            std::string description = html_unescape(html.substr(begin, end - begin));
            // Drop the site tagline before " - "; the useful part follows it.
            if (const size_t dash = description.rfind(" - "); dash != std::string::npos) {
                description = description.substr(dash + 3);
            }
            out.notes = description;
        }
    }
    if (out.notes.empty()) out.notes = "Release " + version_text + " (from the releases page; the API was unavailable).";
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

namespace {

// Inline markdown markers that carry no meaning as plain text: emphasis stars
// and inline code backticks. A link [label](target) keeps the label.
std::string strip_inline_markdown(std::string_view line) {
    std::string out;
    out.reserve(line.size());
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '`' || c == '*') continue;
        if (c == '[') {
            const size_t close = line.find(']', i + 1);
            if (close != std::string_view::npos && close + 1 < line.size() && line[close + 1] == '(') {
                const size_t end = line.find(')', close + 2);
                if (end != std::string_view::npos) {
                    out.append(line.substr(i + 1, close - i - 1));
                    i = end;
                    continue;
                }
            }
        }
        out.push_back(c);
    }
    return out;
}

// One body line to plain text; empty when the line is only markers (a rule
// like "---" or a bare "##").
std::string clean_note_line(std::string_view raw) {
    std::string line = trim_ascii(raw);
    if (line.empty()) return {};
    bool heading = false;
    size_t start = 0;
    while (start < line.size() && (line[start] == '#' || line[start] == '>')) {
        if (line[start] == '#') heading = true;
        ++start;
    }
    while (start < line.size() && (line[start] == ' ' || line[start] == '\t')) ++start;
    line = line.substr(start);
    if (line.size() >= 2 && (line.compare(0, 2, "- ") == 0 || line.compare(0, 2, "* ") == 0 ||
                             line.compare(0, 2, "+ ") == 0)) {
        line = "- " + line.substr(2);
    }
    line = strip_inline_markdown(line);
    line = trim_ascii(line);
    // A rule ("---", "***") shrinks to "--"/"" after marker stripping; drop it.
    bool only_rule = !line.empty();
    for (const char c : line) {
        if (c != '-' && c != ' ' && c != '_' && c != '=') {
            only_rule = false;
            break;
        }
    }
    if (only_rule || (heading && line.empty())) return {};
    return line;
}

} // namespace

std::string notes_plain(std::string_view notes) {
    std::string out;
    size_t position = 0;
    while (position < notes.size()) {
        const size_t end = notes.find('\n', position);
        const std::string_view raw =
            notes.substr(position, end == std::string_view::npos ? std::string_view::npos
                                                                 : end - position);
        position = end == std::string_view::npos ? notes.size() : end + 1;
        const std::string line = clean_note_line(raw);
        if (line.empty()) continue;
        if (!out.empty()) out.push_back('\n');
        out += line;
    }
    return out;
}

std::string notes_headline(std::string_view notes) {
    const std::string plain = notes_plain(notes);
    if (plain.empty()) return {};
    const size_t newline = plain.find('\n');
    std::string line = newline == std::string::npos ? plain : plain.substr(0, newline);
    constexpr size_t kCap = 96;
    if (line.size() <= kCap) return line;
    size_t cut = line.rfind(' ', kCap - 3);
    if (cut == std::string::npos || cut < kCap / 2) cut = kCap - 3;
    line.resize(cut);
    while (!line.empty() && line.back() == ' ') line.pop_back();
    line += "...";
    return line;
}

} // namespace cae::update_feed
