#include "common/offsets_feed.hpp"

#include "common/http.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/sha256.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace cae::offsets {

namespace {

std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::string lower_ascii(std::string_view value) {
    std::string out(value);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool is_hex16(std::string_view value) {
    if (value.size() != 16) return false;
    for (char c : value) {
        const bool digit = c >= '0' && c <= '9';
        const bool alpha = c >= 'a' && c <= 'f';
        if (!digit && !alpha) return false;
    }
    return true;
}

std::string fetch_label(std::string_view url) {
    if (url.find("rbxoffsets.com") != std::string_view::npos) return "rbxoffsets";
    if (url.find("exopanda.com") != std::string_view::npos) return "exopanda";
    if (url.find("imtheo.lol") != std::string_view::npos) return "imtheo";
    return "remote";
}

} // namespace

std::string normalize_hash(std::string_view value) {
    std::string text = lower_ascii(value);
    const std::string prefix = "version-";
    if (text.rfind(prefix, 0) == 0) text.erase(0, prefix.size());
    text.erase(std::remove_if(text.begin(), text.end(),
                              [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }),
               text.end());
    return is_hex16(text) ? text : std::string();
}

std::string version_from_path(std::wstring_view path) {
    std::wstring lower(path);
    for (wchar_t& c : lower) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    const std::wstring marker = L"\\versions\\version-";
    const size_t at = lower.rfind(marker);
    if (at == std::wstring::npos) return {};
    const size_t start = at + marker.size();
    const size_t end = lower.find_first_of(L"\\/", start);
    const std::wstring tail = lower.substr(start, end == std::wstring::npos ? end : end - start);
    return normalize_hash(narrow(tail));
}

std::wstring default_versions_root() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer,
                                               static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
    if (!size || size >= sizeof(buffer) / sizeof(buffer[0])) return {};
    return std::wstring(buffer) + L"\\Roblox\\Versions";
}

std::string newest_installed_hash(const std::wstring& versions_root) {
    if (versions_root.empty()) return {};
    std::error_code code;
    std::filesystem::path root(versions_root);
    if (!std::filesystem::is_directory(root, code)) return {};
    std::string best;
    std::filesystem::file_time_type best_time{};
    bool have_best = false;
    for (const auto& entry : std::filesystem::directory_iterator(root, code)) {
        if (code) break;
        if (!entry.is_directory(code)) continue;
        const std::wstring name = entry.path().filename().wstring();
        const std::wstring lower = [&] {
            std::wstring copy(name);
            for (wchar_t& c : copy) {
                if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
            }
            return copy;
        }();
        if (lower.rfind(L"version-", 0) != 0) continue;
        const std::string hash = normalize_hash(narrow(lower));
        if (hash.empty()) continue;
        const auto stamp = entry.last_write_time(code);
        if (code) continue;
        if (!have_best || stamp > best_time) {
            best = hash;
            best_time = stamp;
            have_best = true;
        }
    }
    return best;
}

std::wstring default_cache_path(std::string_view hash) {
    const std::string normalized = normalize_hash(hash);
    const std::wstring dir = paths::join(paths::app_data_directory(), L"offsets");
    return paths::join(dir, L"version-" + std::wstring(normalized.begin(), normalized.end()) + L".json");
}

VersionDoc parse_version_response(std::string_view body, std::string_view wanted) {
    VersionDoc doc;
    const std::string expect = normalize_hash(wanted);
    if (expect.empty()) {
        doc.error = "invalid Roblox version hash";
        return doc;
    }
    std::string error;
    const auto parsed = json::parse(body, error);
    if (!parsed) {
        doc.error = "version response is not JSON: " + error;
        return doc;
    }
    if (!parsed->is_object()) {
        doc.error = "version response is not an object";
        return doc;
    }
    doc.hash = normalize_hash(parsed->find("version") ? parsed->find("version")->as_string() : "");
    doc.display_version = parsed->find("displayVersion") ? parsed->find("displayVersion")->as_string() : "";
    doc.previous = normalize_hash(parsed->find("previousVersion") ? parsed->find("previousVersion")->as_string() : "");
    doc.sha256 = parsed->find("sha256") ? parsed->find("sha256")->as_string() : "";
    if (const auto* block = parsed->find("offsets"); block && block->is_object()) {
        doc.supported = block->find("supported") && block->find("supported")->as_bool();
    }
    doc.stored = parsed->find("stored") && parsed->find("stored")->as_bool();
    if (doc.hash.empty()) {
        doc.error = "version response has no build hash";
        return doc;
    }
    if (doc.hash != expect) {
        doc.error = "version endpoint reports version-" + doc.hash + ", installed build is version-" + expect;
        return doc;
    }
    doc.ok = true;
    return doc;
}

OffsetsDoc parse_offsets_document(std::string_view body, std::string_view wanted) {
    OffsetsDoc doc;
    const std::string expect = normalize_hash(wanted);
    if (expect.empty()) {
        doc.error = "invalid Roblox version hash";
        return doc;
    }
    std::string error;
    const auto parsed = json::parse(body, error);
    if (!parsed) {
        doc.error = "offsets document is not JSON: " + error;
        return doc;
    }
    if (!parsed->is_object()) {
        doc.error = "offsets document is not an object";
        return doc;
    }
    if (const auto* err = parsed->find("error"); err && err->is_string()) {
        doc.error = "offsets endpoint refused: " + err->as_string();
        return doc;
    }
    doc.hash = normalize_hash(parsed->find("Roblox Version") ? parsed->find("Roblox Version")->as_string() : "");
    doc.display_version = parsed->find("Client Version") ? parsed->find("Client Version")->as_string() : "";
    doc.source = parsed->find("Source") ? parsed->find("Source")->as_string() : "";
    if (doc.hash.empty()) {
        doc.error = "offsets document has no Roblox Version";
        return doc;
    }
    if (doc.hash != expect) {
        doc.error = "offsets document is for version-" + doc.hash + ", installed build is version-" + expect;
        return doc;
    }
    const auto* table = parsed->find("Offsets");
    if (!table || !table->is_object()) {
        doc.error = "offsets document has no Offsets table";
        return doc;
    }
    json::Value clean = json::Value::object();
    int count = 0;
    for (const auto& [class_name, fields] : table->fields()) {
        if (!fields.is_object()) continue;
        json::Value entry = json::Value::object();
        for (const auto& [field, value] : fields.fields()) {
            if (!value.is_number()) continue;
            const double number = value.as_number(-1.0);
            // Instance fields stay small, but FakeDataModel.Pointer is a module
            // RVA (hundreds of MB); keep everything up to 1 GiB.
            if (number < 0.0 || number > 1073741824.0) continue;
            entry[field] = number;
            ++count;
        }
        if (!entry.fields().empty()) clean[class_name] = entry;
    }
    if (count <= 0) {
        doc.error = "offsets document is empty for version-" + expect;
        return doc;
    }
    doc.count = count;
    doc.offsets_json = json::dump(clean);
    doc.ok = true;
    return doc;
}

std::string sha256_hex(std::string_view bytes) {
    const auto hash = sha256_bytes(bytes);
    return hash ? *hash : std::string();
}

std::string select_player_fields(std::string_view offsets_json, std::string& error) {
    error.clear();
    std::string parse_error;
    const auto root = json::parse(offsets_json, parse_error);
    if (!root || !root->is_object()) {
        error = "offsets table is not valid JSON";
        return {};
    }
    struct Need {
        const char* cls;
        const char* field;
    };
    // The fields the player bridge reads to walk DataModel -> PlaceId/GameId and
    // the instance tree (Instance.Name/Parent/ChildrenStart/ChildrenEnd,
    // Player.LocalPlayer, Workspace.CurrentCamera).
    static const Need needs[] = {
        {"DataModel", "PlaceId"},       {"DataModel", "GameId"},
        {"Player", "LocalPlayer"},      {"Instance", "ChildrenStart"},
        {"Instance", "ChildrenEnd"},    {"Instance", "Parent"},
        {"Instance", "Name"},           {"Workspace", "CurrentCamera"},
        {"FakeDataModel", "RealDataModel"},
    };
    json::Value out = json::Value::object();
    std::string missing;
    for (const auto& need : needs) {
        const auto* cls = root->find(need.cls);
        const auto* field = (cls && cls->is_object()) ? cls->find(need.field) : nullptr;
        const double value = field && field->is_number() ? field->as_number(-1.0) : -1.0;
        if (value < 0.0 || value > 65536.0) {
            if (!missing.empty()) missing += ", ";
            missing += std::string(need.cls) + "." + need.field;
            continue;
        }
        out[std::string(need.cls) + "." + need.field] = static_cast<int>(value);
    }
    if (!missing.empty()) {
        error = "missing " + missing;
        return {};
    }
    // Optional fields for the modern instance layout. Tables without them
    // still work with the old layout, so a missing one is skipped.
    static const Need optional_needs[] = {
        {"Instance", "NameContainer"},
        {"Instance", "ClassDescriptor"},
        {"Instance", "ClassName"},
    };
    for (const auto& need : optional_needs) {
        const auto* cls = root->find(need.cls);
        const auto* field = (cls && cls->is_object()) ? cls->find(need.field) : nullptr;
        const double value = field && field->is_number() ? field->as_number(-1.0) : -1.0;
        if (value < 0.0 || value > 65536.0) continue;
        out[std::string(need.cls) + "." + need.field] = static_cast<int>(value);
    }
    return json::dump(out);
}

uint32_t parse_fake_datamodel_pointer(std::string_view offsets_json, std::string& error) {
    error.clear();
    std::string parse_error;
    const auto root = json::parse(offsets_json, parse_error);
    if (!root || !root->is_object()) {
        error = "offsets table is not valid JSON";
        return 0;
    }
    const auto* cls = root->find("FakeDataModel");
    const auto* field = (cls && cls->is_object()) ? cls->find("Pointer") : nullptr;
    const double value = field && field->is_number() ? field->as_number(-1.0) : -1.0;
    if (value <= 0.0 || value > 1073741824.0) {
        error = "missing FakeDataModel.Pointer";
        return 0;
    }
    return static_cast<uint32_t>(value);
}

Fetcher win_http_fetch() {
    return [](const std::string& url) {
        Fetched out;
        std::wstring wide(url.begin(), url.end());
        const http::Response response = http::get(wide, {}, 8u * 1024u * 1024u);
        out.status = response.status;
        out.body = response.body;
        return out;
    };
}

FetchOutcome fetch_offsets(const std::string& hash, const Fetcher& fetch) {
    FetchOutcome out;
    out.hash = normalize_hash(hash);
    if (out.hash.empty()) {
        out.error = "invalid Roblox version hash";
        return out;
    }
    if (!fetch) {
        out.error = "no fetcher configured";
        return out;
    }
    std::string display;
    std::string notes;

    // One call to the version endpoint gives the display version and whether the
    // tracker has a verified offsets set for this build. Its failure is not fatal:
    // the offsets endpoints are tried anyway.
    const std::string version_url = "https://rbxoffsets.com/api/v1/windows/version";
    const Fetched version_reply = fetch(version_url);
    if (version_reply.status == 200) {
        const VersionDoc version = parse_version_response(version_reply.body, out.hash);
        if (version.ok) {
            display = version.display_version;
            if (!version.supported) notes = "tracker reports offsets not supported for this build";
        } else if (version.error.find("installed build is") != std::string::npos) {
            notes = version.error;
        }
    }

    struct Endpoint {
        std::string url;
    };
    const std::vector<std::string> endpoints = {
        "https://rbxoffsets.com/api/v1/windows/offsets/version-" + out.hash + "/json",
        "https://exopanda.com/api/version/" + out.hash,
        "https://offsets.imtheo.lol/roblox/offsets.json",
    };
    std::vector<std::string> failures;
    for (const auto& url : endpoints) {
        const Fetched reply = fetch(url);
        if (reply.status != 200) {
            failures.push_back(fetch_label(url) + " HTTP " + std::to_string(reply.status));
            continue;
        }
        OffsetsDoc doc = parse_offsets_document(reply.body, out.hash);
        if (!doc.ok) {
            failures.push_back(fetch_label(url) + ": " + doc.error);
            continue;
        }
        out.ok = true;
        out.source = fetch_label(url) + (doc.source.empty() ? "" : " (" + doc.source + ")");
        out.count = doc.count;
        out.offsets_json = doc.offsets_json;
        out.display_version = !doc.display_version.empty() ? doc.display_version : display;
        out.sha256 = sha256_hex(doc.offsets_json);
        return out;
    }
    out.display_version = display;
    out.error = "no offsets published yet for version-" + out.hash;
    if (!notes.empty()) out.error += " (" + notes + ")";
    if (!failures.empty()) {
        out.error += ": ";
        for (size_t i = 0; i < failures.size(); ++i) {
            if (i) out.error += "; ";
            out.error += failures[i];
        }
    }
    return out;
}

bool save_cache(const std::wstring& path, const FetchOutcome& outcome, long long now,
                std::string& error) {
    if (!outcome.ok) {
        error = "refusing to cache an empty offsets result";
        return false;
    }
    std::string parse_error;
    const auto offsets = json::parse(outcome.offsets_json, parse_error);
    if (!offsets) {
        error = "offsets payload is not JSON: " + parse_error;
        return false;
    }
    json::Value root = json::Value::object();
    root["schema"] = 1;
    root["hash"] = outcome.hash;
    root["version"] = "version-" + outcome.hash;
    root["display_version"] = outcome.display_version;
    root["source"] = outcome.source;
    root["fetched_at"] = static_cast<double>(now);
    root["offsets_sha256"] = outcome.sha256;
    root["count"] = outcome.count;
    root["offsets"] = *offsets;
    std::error_code code;
    std::filesystem::path target(path);
    std::filesystem::create_directories(target.parent_path(), code);
    return paths::write_text(path, json::dump(root), error);
}

std::optional<Cache> load_cache(const std::wstring& path, std::string_view expect_hash,
                                std::string& error) {
    const std::string expect = normalize_hash(expect_hash);
    const auto text = paths::read_text(path);
    if (!text) {
        error = "no cached offsets";
        return std::nullopt;
    }
    std::string parse_error;
    const auto root = json::parse(*text, parse_error);
    if (!root || !root->is_object()) {
        error = "cache is not valid JSON: " + parse_error;
        return std::nullopt;
    }
    Cache cache;
    cache.hash = normalize_hash(root->find("hash") ? root->find("hash")->as_string() : "");
    cache.display_version = root->find("display_version") ? root->find("display_version")->as_string() : "";
    cache.source = root->find("source") ? root->find("source")->as_string() : "";
    cache.fetched_at = static_cast<long long>(root->find("fetched_at") ? root->find("fetched_at")->as_number() : 0.0);
    cache.sha256 = root->find("offsets_sha256") ? root->find("offsets_sha256")->as_string() : "";
    cache.count = root->find("count") ? static_cast<int>(root->find("count")->as_number()) : 0;
    const auto* offsets = root->find("offsets");
    if (!offsets || !offsets->is_object() || root->find("schema") == nullptr ||
        static_cast<int>(root->find("schema")->as_number()) != 1) {
        error = "cache has an unknown schema";
        return std::nullopt;
    }
    cache.offsets_json = json::dump(*offsets);
    if (cache.hash.empty() || cache.hash != expect) {
        error = "cache is for another build";
        return std::nullopt;
    }
    if (cache.sha256.empty() || sha256_hex(cache.offsets_json) != cache.sha256) {
        error = "cache checksum mismatch";
        return std::nullopt;
    }
    error.clear();
    return cache;
}

bool cache_fresh(const Cache& cache, long long now, long long max_age_seconds) {
    if (cache.fetched_at <= 0 || now <= 0) return false;
    if (cache.fetched_at > now + 300) return false; // clock moved backwards: treat as stale
    return now - cache.fetched_at <= max_age_seconds;
}

EnsureResult ensure(const std::wstring& cache_path, const std::string& expect_hash,
                    const Fetcher& fetch, long long now, long long max_age_seconds) {
    EnsureResult out;
    out.cache_path = narrow(cache_path);
    out.hash = normalize_hash(expect_hash);
    if (out.hash.empty()) {
        out.error = "Roblox version could not be read from the client folder";
        out.status = "offsets: Roblox version unknown";
        return out;
    }
    std::string cache_error;
    if (const auto cached = load_cache(cache_path, out.hash, cache_error);
        cached && cache_fresh(*cached, now, max_age_seconds)) {
        out.ok = true;
        out.from_cache = true;
        out.offsets_json = cached->offsets_json;
        out.source = cached->source;
        out.display_version = cached->display_version;
        out.count = cached->count;
        out.status = "offsets: version-" + out.hash + " cached (" + std::to_string(out.count) + ")";
        return out;
    }
    const FetchOutcome fetched = fetch_offsets(out.hash, fetch);
    if (!fetched.ok) {
        out.error = fetched.error;
        out.status = "offsets: version-" + out.hash + " not available yet - not attaching";
        return out;
    }
    std::string save_error;
    if (!save_cache(cache_path, fetched, now, save_error)) {
        // The offsets are valid in memory even if the cache could not be written.
        out.error.clear();
    }
    out.ok = true;
    out.from_cache = false;
    out.offsets_json = fetched.offsets_json;
    out.source = fetched.source;
    out.display_version = fetched.display_version;
    out.count = fetched.count;
    out.status = "offsets: version-" + out.hash + " from " + fetched.source + " (" +
                 std::to_string(fetched.count) + ")";
    return out;
}

} // namespace cae::offsets
