#include "ui/updates.hpp"

#include "common/http.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/sha256.hpp"
#include "common/version.hpp"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <vector>

namespace cae::ui {

namespace {

constexpr int64_t kCacheSeconds = 6 * 60 * 60;
constexpr const wchar_t* kApiLatest =
    L"https://api.github.com/repos/ezurinho/caesium/releases/latest";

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
                const int64_t checked =
                    static_cast<int64_t>(parsed->find("checked_at")->as_number(0.0));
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
    if (!response.ok) {
        UpdateSnapshot failed = snapshot();
        failed.installed = version();
        failed.phase = UpdateSnapshot::Phase::Error;
        failed.error = "check failed: " + response.error;
        set(failed);
        return;
    }

    std::string parse_error;
    const auto release = json::parse(response.body, parse_error);
    if (!release || !release->is_object()) {
        UpdateSnapshot failed = snapshot();
        failed.phase = UpdateSnapshot::Phase::Error;
        failed.error = "release feed is not valid JSON: " + parse_error;
        set(failed);
        return;
    }

    const std::string tag = release->find("tag_name") ? release->find("tag_name")->as_string() : "";
    const std::string version_text = tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V')
                                         ? tag.substr(1)
                                         : tag;
    if (!is_plain_semver(version_text)) {
        UpdateSnapshot failed = snapshot();
        failed.phase = UpdateSnapshot::Phase::Error;
        failed.error = "latest release tag is not a version: " + tag;
        set(failed);
        return;
    }

    UpdateSnapshot checked = snapshot();
    checked.installed = version();
    checked.latest = version_text;
    checked.release_url =
        release->find("html_url") ? release->find("html_url")->as_string() : "";
    checked.notes_url = checked.release_url;
    checked.notes = release->find("body") ? release->find("body")->as_string() : "";
    if (const auto* assets = release->find("assets"); assets && assets->is_array()) {
        for (const auto& asset : assets->items()) {
            const std::string name =
                asset.find("name") ? asset.find("name")->as_string() : "";
            const std::string url =
                asset.find("browser_download_url")
                    ? asset.find("browser_download_url")->as_string()
                    : "";
            if (name == "caesium.exe") checked.exe_url = url;
            if (name == "SHA256SUMS.txt") checked.sums_url = url;
        }
    }
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    checked.checked_at = time_text(now);
    checked.from_cache = false;
    checked.phase =
        is_newer(version_text, version()) ? UpdateSnapshot::Phase::Available
                                          : UpdateSnapshot::Phase::Current;
    set(checked);

    json::Value cache_value = json::Value::object();
    cache_value["checked_at"] = static_cast<double>(now);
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

    std::string expected;
    size_t position = 0;
    while (position < sums.body.size()) {
        const size_t end = sums.body.find('\n', position);
        const std::string line = sums.body.substr(
            position, end == std::string::npos ? std::string::npos : end - position);
        position = end == std::string::npos ? sums.body.size() : end + 1;
        if (line.find("caesium.exe") == std::string::npos) continue;
        if (line.size() >= 64) {
            const std::string candidate = line.substr(0, 64);
            bool hex = true;
            for (const char c : candidate) {
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                    hex = false;
                    break;
                }
            }
            if (hex) {
                expected = candidate;
                break;
            }
        }
    }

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
    set(next);
}

} // namespace cae::ui
