#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace cae::offsets {

// The live Roblox build is identified by the 16-hex hash in
// `Versions\version-<hash>`; offsets only ever match that exact build.
struct VersionDoc {
    bool ok = false;
    std::string hash;
    std::string display_version;
    std::string previous;
    std::string sha256;
    bool supported = false;
    bool stored = false;
    std::string error;
};

struct OffsetsDoc {
    bool ok = false;
    std::string hash;
    std::string display_version;
    std::string source;
    int count = 0;
    std::string offsets_json; // canonical object: class -> field -> integer
    std::string error;
};

// "version-c1f9d027352b4852" / "C1F9D027352B4852" / "c1f9d027352b4852" -> lowercase 16 hex chars.
// Anything that is not exactly 16 hex chars after normalization returns an empty string.
std::string normalize_hash(std::string_view value);

// Reads the `version-<hash>` segment from a client path
// (`...\Versions\version-c1f9d027352b4852\RobloxPlayerBeta.exe`). Empty when absent.
std::string version_from_path(std::wstring_view path);

// Lists `version-<hash>` folders under `versions_root` and returns the hash of the
// newest one (last write time). Empty when the folder is missing or has none.
std::string newest_installed_hash(const std::wstring& versions_root);

// `%LOCALAPPDATA%\Roblox\Versions` on this machine.
std::wstring default_versions_root();
std::wstring default_cache_path(std::string_view hash);

// Roblox version endpoint: hash, display version, `offsets.supported` / `stored`.
VersionDoc parse_version_response(std::string_view body, std::string_view wanted);

// Offsets document from rbxoffsets / exopanda / imtheo: `Offsets` map keyed by class.
// A document whose `Roblox Version` does not match `wanted` is refused, never merged.
OffsetsDoc parse_offsets_document(std::string_view body, std::string_view wanted);

// Lowercase hex SHA-256 of a byte range (empty on failure).
std::string sha256_hex(std::string_view bytes);

struct Fetched {
    int status = 0;
    std::string body;
};

// Injected so tests never touch the network. Production uses win_http_fetch (http::get).
using Fetcher = std::function<Fetched(const std::string& url)>;
Fetcher win_http_fetch();

struct FetchOutcome {
    bool ok = false;
    std::string hash;
    std::string display_version;
    std::string source;
    int count = 0;
    std::string offsets_json;
    std::string sha256;
    std::string error;
};

// Endpoint order: rbxoffsets verified tier (follows the 302 to object storage),
// then the exopanda mirror, then imtheo. The first document that parses and
// matches the requested hash wins. bottega-lol-offsets is a web page, not a
// machine document, so it is not queried.
FetchOutcome fetch_offsets(const std::string& hash, const Fetcher& fetch);

struct Cache {
    std::string hash;
    std::string display_version;
    std::string source;
    long long fetched_at = 0;
    std::string sha256;
    int count = 0;
    std::string offsets_json;
};

bool save_cache(const std::wstring& path, const FetchOutcome& outcome, long long now,
                std::string& error);
std::optional<Cache> load_cache(const std::wstring& path, std::string_view expect_hash,
                                std::string& error);
bool cache_fresh(const Cache& cache, long long now, long long max_age_seconds = 24 * 3600);

struct EnsureResult {
    bool ok = false;
    bool from_cache = false;
    std::string hash;
    std::string display_version;
    std::string source;
    int count = 0;
    std::string offsets_json; // canonical object: class -> field -> integer (empty when !ok)
    std::string cache_path; // narrow for logging
    std::string error;      // ready for the UI when !ok
    std::string status;     // short one-line status for the sidebar
};

// The refusal rule: no offsets for the installed build -> ok=false with a clear
// message and the caller must not attach or run with older offsets. A fresh
// cache for the same hash short-circuits the network; a stale one is replaced.
EnsureResult ensure(const std::wstring& cache_path, const std::string& expect_hash,
                    const Fetcher& fetch, long long now, long long max_age_seconds = 24 * 3600);

// Picks the Roblox instance fields the player bridge needs from a canonical
// offsets table and returns them as `{"Class.Field": offset}`. Fails closed:
// when any required field is absent or out of range, error names every missing
// key and the result is empty (the bridge then refuses to attach).
std::string select_player_fields(std::string_view offsets_json, std::string& error);

// FakeDataModel.Pointer is an RVA inside the client module (hundreds of MB), so
// it does not fit the 16-bit instance-field range. Returns 0 and names the
// error when the value is absent or not a plausible module offset (< 1 GiB).
uint32_t parse_fake_datamodel_pointer(std::string_view offsets_json, std::string& error);

} // namespace cae::offsets
