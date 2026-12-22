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

std::wstring staging_path(std::string_view version) {
    return paths::join(paths::temp_directory(),
                       L"caesium-" + utf8_to_wide(version) + L".exe");
}

bool is_plain_semver(std::string_view text) {
    return parse_version(text).has_value();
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

    const std::wstring cache = cache_path();
    if (!force) {
        if (const auto text = paths::read_text(cache)) {
            std::string parse_error;
            if (const auto parsed = json::parse(*text, parse_error); parsed && parsed->is_object()) {
                const int64_t checked = parsed->find("checked_at")
                                            ? static_cast<int64_t>(parsed->find("checked_at")->as_number(0.0))
                                            : 0;
                const std::string latest =
                    parsed->find("latest") ? parsed->find("latest")->as_string() : "";
                const int64_t now = static_cast<int64_t>(std::time(nullptr));
                if (checked > 0 && now - checked < kCacheSeconds && is_plain_semver(latest)) {
                    UpdateSnapshot cached = snapshot();
                    cached.installed = version();
                    cached.latest = latest;
                    cached.release_url =
                        parsed->find("release_url") ? parsed->find("release_url")->as_string() : "";
                    cached.notes_url =
                        parsed->find("notes_url") ? parsed->find("notes_url")->as_string() : "";
                    cached.notes = parsed->find("notes") ? parsed->find("notes")->as_string() : "";
                    cached.exe_url =
                        parsed->find("exe_url") ? parsed->find("exe_url")->as_string() : "";
                    cached.sums_url =
                        parsed->find("sums_url") ? parsed->find("sums_url")->as_string() : "";
                    cached.checked_at = time_text(checked);
                    cached.from_cache = true;
                    cached.phase = is_newer(latest, version())
                                       ? UpdateSnapshot::Phase::Available
                                       : UpdateSnapshot::Phase::Current;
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
    checked.installed = version();
    checked.latest = release.version;
    checked.release_url = release.release_url;
    checked.notes_url = checked.release_url;
    checked.notes = release.notes;
    checked.exe_url = release.exe_url;
    checked.sums_url = release.sums_url;
    const std::string version_text = release.version;
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    checked.checked_at = time_text(now);
    checked.from_cache = false;
    checked.phase = release.newer ? UpdateSnapshot::Phase::Available
                                  : UpdateSnapshot::Phase::Current;
    set(checked);

    json::Value cache_value = json::Value::object();
    cache_value["checked_at"] = static_cast<double>(now);
    cache_value["checked_at_ms"] = static_cast<double>(GetTickCount64());
    cache_value["latest"] = version_text;
    cache_value["release_url"] = checked.release_url;
    cache_value["notes_url"] = checked.notes_url;
    cache_value["notes"] = checked.notes;
    cache_value["exe_url"] = checked.exe_url;
    cache_value["sums_url"] = checked.sums_url;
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
    set(next);

    if (next.exe_url.empty()) {
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "the latest release has no caesium.exe asset";
        set(next);
        return;
    }

    const std::wstring target = staging_path(next.latest);
    std::string error;
    if (!http::download(utf8_to_wide(next.exe_url), target, headers(), error)) {
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "download failed: " + error;
        set(next);
        return;
    }

    const auto digest = sha256_file(target);
    if (!digest) {
        std::filesystem::remove(target);
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "could not hash the downloaded file";
        set(next);
        return;
    }

    if (next.sums_url.empty()) {
        std::filesystem::remove(target);
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "the latest release has no SHA256SUMS.txt asset";
        set(next);
        return;
    }
    const auto sums = http::get(utf8_to_wide(next.sums_url), headers(), 256u * 1024u);
    if (!sums.ok) {
        std::filesystem::remove(target);
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "checksum list unavailable: " + sums.error;
        set(next);
        return;
    }

    const std::string expected = update_feed::checksum_for(sums.body, "caesium.exe");
    if (expected.empty()) {
        std::filesystem::remove(target);
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "SHA256SUMS.txt has no line for the executable";
        set(next);
        return;
    }
    if (_stricmp(expected.c_str(), digest->c_str()) != 0) {
        std::filesystem::remove(target);
        next.phase = UpdateSnapshot::Phase::Error;
        next.error = "checksum mismatch: published " + expected + ", downloaded " + *digest;
        set(next);
        return;
    }

    next.phase = UpdateSnapshot::Phase::Ready;
    next.staged_path = wide_to_utf8(target);
    next.staged_sha = *digest;
    set(next);
}

} // namespace cae::ui
