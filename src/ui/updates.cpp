#include "ui/updates.hpp"

#include "common/http.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/sha256.hpp"
#include "common/update_feed.hpp"
#include "common/update_schedule.hpp"
#include "common/version.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <vector>

namespace cae::ui {

namespace {

// Same window as the periodic auto-check: a cache entry older than one check
// interval is refreshed instead of hiding a release published minutes ago.
constexpr int64_t kCacheSeconds = update_schedule::kAutoCheckSeconds;
// Cache layout written by 0.102.0 and later: it stores every asset URL and
// the GitHub digests. An older cache entry is ignored and fetched again.
constexpr int kCacheSchema = 2;
constexpr const wchar_t* kApiLatest =
    L"https://api.github.com/repos/ezurinho/caesium/releases/latest";
// Non-API fallback: redirects to the latest tag page and is not rate limited.
constexpr const wchar_t* kLatestPage =
    L"https://github.com/ezurinho/caesium/releases/latest";

std::vector<std::wstring> headers() {
    return {L"Accept: application/vnd.github+json", L"X-GitHub-Api-Version: 2022-11-28",
            L"User-Agent: Caesium"};
}

std::wstring utf8_to_wide(std::string_view text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

std::string wide_to_utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::string time_text(int64_t epoch) {
    const std::time_t stamp = static_cast<std::time_t>(epoch);
    std::tm local{};
    localtime_s(&local, &stamp);
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &local);
    return buffer;
}

std::wstring cache_path() { return paths::join(paths::app_data_directory(), L"update-cache.json"); }

std::wstring staging_dir(std::string_view version) {
    return paths::join(paths::temp_directory(),
                       L"caesium-update-" + utf8_to_wide(version));
}

bool is_plain_semver(std::string_view text) {
    return parse_version(text).has_value();
}

std::string json_string(const json::Value& object, const char* key) {
    const auto* value = object.find(key);
    return value ? value->as_string() : "";
}

} // namespace

UpdateService::~UpdateService() { stop(); }

void UpdateService::start() {
    std::lock_guard lock(mutex_);
    state_.installed = version();
    state_.phase = UpdateSnapshot::Phase::Idle;
}

void UpdateService::stop() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    if (worker_.joinable()) worker_.join();
}

void UpdateService::set(UpdateSnapshot next) {
    std::lock_guard lock(mutex_);
    state_ = std::move(next);
}

void UpdateService::apply(UpdateSnapshot next) {
    std::lock_guard lock(mutex_);
    state_ = std::move(next);
}

UpdateSnapshot UpdateService::snapshot() const {
    std::lock_guard lock(mutex_);
    return state_;
}

bool UpdateService::busy() const {
    std::lock_guard lock(mutex_);
    return state_.phase == UpdateSnapshot::Phase::Checking ||
           state_.phase == UpdateSnapshot::Phase::Downloading;
}

void UpdateService::check_now() {
    if (busy()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = false;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this] { check_worker(true); });
}

void UpdateService::check_background() {
    if (busy()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = false;
    }
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this] { check_worker(false); });
}

void UpdateService::download() {
    if (busy()) return;
    const UpdateSnapshot current = snapshot();
    if (current.phase != UpdateSnapshot::Phase::Available || current.release_url.empty()) return;
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this] { download_worker(); });
}

void UpdateService::check_worker(bool force) {
    UpdateSnapshot next = snapshot();
    next.installed = version();
    next.phase = UpdateSnapshot::Phase::Checking;
    next.error.clear();
    next.from_cache = false;
    set(next);

    // A staged update stays Ready when a later check still sees the same
    // release; otherwise a periodic check would drop the verified files and
    // the automatic install would never run.
    const auto settle = [](UpdateSnapshot& out, bool newer, bool keep_ready) {
        if (!newer) {
            out.staged_files.clear();
            out.phase = UpdateSnapshot::Phase::Current;
            return;
        }
        if (keep_ready && out.phase == UpdateSnapshot::Phase::Ready && !out.staged_files.empty()) {
            return;
        }
        out.staged_files.clear();
        out.phase = UpdateSnapshot::Phase::Available;
    };

    const std::wstring cache = cache_path();
    if (!force) {
        if (const auto text = paths::read_text(cache)) {
            std::string parse_error;
            if (const auto parsed = json::parse(*text, parse_error); parsed && parsed->is_object()) {
                const int64_t schema = parsed->find("schema")
                                           ? static_cast<int64_t>(parsed->find("schema")->as_number(0.0))
                                           : 0;
                const int64_t checked = parsed->find("checked_at")
                                            ? static_cast<int64_t>(parsed->find("checked_at")->as_number(0.0))
                                            : 0;
                const std::string latest = json_string(*parsed, "latest");
                const int64_t now = static_cast<int64_t>(std::time(nullptr));
                if (schema == kCacheSchema && checked > 0 && now - checked < kCacheSeconds &&
                    is_plain_semver(latest)) {
                    UpdateSnapshot cached = snapshot();
                    const bool keep_ready = update_schedule::keep_staged_ready(
                        cached.phase == UpdateSnapshot::Phase::Ready, !cached.staged_files.empty(),
                        cached.latest, latest, is_newer(latest, version()));
                    cached.installed = version();
                    cached.latest = latest;
                    cached.release_url = json_string(*parsed, "release_url");
                    cached.notes_url = json_string(*parsed, "notes_url");
                    cached.notes = json_string(*parsed, "notes");
                    cached.exe_url = json_string(*parsed, "exe_url");
                    cached.core_url = json_string(*parsed, "core_url");
                    cached.sandbox_url = json_string(*parsed, "sandbox_url");
                    cached.signatures_url = json_string(*parsed, "signatures_url");
                    cached.sums_url = json_string(*parsed, "sums_url");
                    cached.exe_digest = json_string(*parsed, "exe_digest");
                    cached.core_digest = json_string(*parsed, "core_digest");
                    cached.sandbox_digest = json_string(*parsed, "sandbox_digest");
                    cached.signatures_digest = json_string(*parsed, "signatures_digest");
                    cached.checked_at = time_text(checked);
                    cached.from_cache = true;
                    settle(cached, is_newer(latest, version()), keep_ready);
                    set(cached);
                    return;
                }
            }
        }
    }

    const auto response = http::get(kApiLatest, headers(), 2u * 1024u * 1024u);
    update_feed::Release release;
    if (response.ok) {
        release = update_feed::parse_release(response.body, version());
    }
    if (!response.ok || !release.ok) {
        // Fallback when api.github.com fails (rate limit, outage): the releases
        // page /releases/latest redirects to /releases/tag/vX.Y.Z and the final
        // page's canonical link carries the tag. Asset URLs follow from the tag.
        const std::string api_error =
            response.ok ? release.error : "check failed: " + response.error;
        const auto page = http::get(kLatestPage, headers(), 4u * 1024u * 1024u);
        update_feed::Release fallback;
        if (page.ok) fallback = update_feed::parse_latest_page(page.body, version());
        if (fallback.ok) {
            release = std::move(fallback);
        } else {
            release = update_feed::Release{};
            release.installed = std::string(version());
            release.error = api_error.empty() ? "check failed" : api_error;
        }
    }
    if (!release.ok) {
        UpdateSnapshot failed = snapshot();
        failed.installed = version();
        failed.phase = UpdateSnapshot::Phase::Error;
        failed.error = release.error.empty() ? "check failed" : release.error;
        set(failed);
        return;
    }

    UpdateSnapshot checked = snapshot();
    const bool keep_ready = update_schedule::keep_staged_ready(
        checked.phase == UpdateSnapshot::Phase::Ready, !checked.staged_files.empty(),
        checked.latest, release.version, release.newer);
    checked.installed = version();
    checked.latest = release.version;
    checked.release_url = release.release_url;
    checked.notes_url = checked.release_url;
    checked.notes = release.notes;
    checked.exe_url = release.exe_url;
    checked.core_url = release.core_url;
    checked.sandbox_url = release.sandbox_url;
    checked.signatures_url = release.signatures_url;
    checked.sums_url = release.sums_url;
    checked.exe_digest = release.exe_digest;
    checked.core_digest = release.core_digest;
    checked.sandbox_digest = release.sandbox_digest;
    checked.signatures_digest = release.signatures_digest;
    const std::string version_text = release.version;
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    checked.checked_at = time_text(now);
    checked.from_cache = false;
    settle(checked, release.newer, keep_ready);
    set(checked);

    json::Value cache_value = json::Value::object();
    cache_value["schema"] = static_cast<double>(kCacheSchema);
    cache_value["checked_at"] = static_cast<double>(now);
    cache_value["checked_at_ms"] = static_cast<double>(GetTickCount64());
    cache_value["latest"] = version_text;
    cache_value["release_url"] = checked.release_url;
    cache_value["notes_url"] = checked.notes_url;
    cache_value["notes"] = checked.notes;
    cache_value["exe_url"] = checked.exe_url;
    cache_value["core_url"] = checked.core_url;
    cache_value["sandbox_url"] = checked.sandbox_url;
    cache_value["signatures_url"] = checked.signatures_url;
    cache_value["sums_url"] = checked.sums_url;
    cache_value["exe_digest"] = checked.exe_digest;
    cache_value["core_digest"] = checked.core_digest;
    cache_value["sandbox_digest"] = checked.sandbox_digest;
    cache_value["signatures_digest"] = checked.signatures_digest;
    std::string write_error;
    const std::wstring temporary = cache + L".tmp";
    if (paths::write_text(temporary, json::dump(cache_value), write_error)) {
        MoveFileExW(temporary.c_str(), cache.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
}

void UpdateService::download_worker() {
    UpdateSnapshot next = snapshot();
    next.phase = UpdateSnapshot::Phase::Downloading;
    next.error.clear();
    next.staged_files.clear();
    set(next);

    const auto fail = [this](UpdateSnapshot& state, const std::string& message) {
        state.phase = UpdateSnapshot::Phase::Error;
        state.error = message;
        state.staged_files.clear();
        set(state);
    };

    if (next.sums_url.empty()) {
        fail(next, "the latest release has no SHA256SUMS.txt asset");
        return;
    }
    const auto sums = http::get(utf8_to_wide(next.sums_url), headers(), 256u * 1024u);
    if (!sums.ok) {
        fail(next, "checksum list unavailable: " + sums.error);
        return;
    }

    update_feed::Release release;
    release.ok = true;
    release.version = next.latest;
    release.exe_url = next.exe_url;
    release.core_url = next.core_url;
    release.sandbox_url = next.sandbox_url;
    release.signatures_url = next.signatures_url;
    release.sums_url = next.sums_url;
    release.exe_digest = next.exe_digest;
    release.core_digest = next.core_digest;
    release.sandbox_digest = next.sandbox_digest;
    release.signatures_digest = next.signatures_digest;
    const update_feed::UpdatePlan plan = update_feed::plan_update(release, sums.body);
    if (!plan.ok) {
        fail(next, plan.error.empty() ? "the release files are not valid" : plan.error);
        return;
    }

    const std::wstring stage = staging_dir(next.latest);
    std::error_code code;
    std::filesystem::create_directories(stage, code);
    if (code) {
        fail(next, "could not create the staging folder");
        return;
    }

    std::vector<StagedFile> staged;
    for (const auto& file : plan.files) {
        const std::wstring target = paths::join(stage, utf8_to_wide(file.name));
        std::string error;
        if (!http::download(utf8_to_wide(file.url), target, headers(), error)) {
            fail(next, "download failed (" + file.name + "): " + error);
            return;
        }
        const auto digest = sha256_file(target);
        if (!digest) {
            std::filesystem::remove(target);
            fail(next, "could not hash the downloaded " + file.name);
            return;
        }
        if (_stricmp(file.sha256.c_str(), digest->c_str()) != 0) {
            std::filesystem::remove(target);
            fail(next, "checksum mismatch for " + file.name + ": published " + file.sha256 +
                           ", downloaded " + *digest);
            return;
        }
        staged.push_back({file.name, wide_to_utf8(target), *digest});
    }

    next.staged_files = std::move(staged);
    next.phase = UpdateSnapshot::Phase::Ready;
    set(next);
}

} // namespace cae::ui
