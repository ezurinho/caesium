#include "common/paths.hpp"

#include <filesystem>
#include <fstream>

namespace cae::paths {

namespace {
std::wstring ensure_directory(std::wstring path) {
    std::error_code error;
    std::filesystem::create_directories(path, error);
    return path;
}
} // namespace

std::wstring executable_directory() { return module_directory(nullptr); }

std::wstring module_directory(HMODULE module) {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(module, buffer, static_cast<DWORD>(std::size(buffer)));
    if (size == 0) return {};
    std::filesystem::path path(std::wstring_view(buffer, size));
    return path.parent_path().wstring();
}

std::wstring app_data_directory() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetEnvironmentVariableW(L"APPDATA", buffer,
                                               static_cast<DWORD>(std::size(buffer)));
    std::filesystem::path root = size ? std::filesystem::path(std::wstring_view(buffer, size))
                                      : std::filesystem::temp_directory_path();
    return ensure_directory((root / L"Caesium").wstring());
}

std::wstring app_data_directory(std::wstring_view profile) {
    const std::wstring slug = profile_slug(profile);
    if (slug.empty()) return app_data_directory();
    return ensure_directory(join(join(app_data_directory(), L"profiles"), slug));
}

std::wstring profile_slug(std::wstring_view value) {
    std::wstring out;
    for (const wchar_t c : value) {
        if (out.size() >= 24) break;
        if (c >= L'A' && c <= L'Z') { out.push_back(static_cast<wchar_t>(c - L'A' + L'a')); continue; }
        if ((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_') {
            out.push_back(c);
            continue;
        }
        return {};
    }
    return out;
}

std::wstring arg_value(std::wstring_view command_line, std::wstring_view flag) {
    if (flag.empty()) return {};
    size_t search = 0;
    while (true) {
        const size_t at = command_line.find(flag, search);
        if (at == std::wstring_view::npos) return {};
        search = at + 1;
        // The flag must stand alone: not the tail of `--profile-x` or `x--profile`.
        if (at > 0) {
            const wchar_t before = command_line[at - 1];
            if (before != L' ' && before != L'\t' && before != L'"') continue;
        }
        size_t i = at + flag.size();
        if (i < command_line.size() && command_line[i] == L'=') {
            ++i;
        } else if (i < command_line.size() && command_line[i] != L' ' && command_line[i] != L'\t') {
            continue;
        }
        while (i < command_line.size() && (command_line[i] == L' ' || command_line[i] == L'\t')) ++i;
        if (i >= command_line.size()) return {};
        std::wstring value;
        const bool quoted = command_line[i] == L'"';
        if (quoted) ++i;
        while (i < command_line.size()) {
            const wchar_t c = command_line[i];
            if (quoted ? c == L'"' : (c == L' ' || c == L'\t')) break;
            value.push_back(c);
            ++i;
        }
        return value;
    }
}

std::wstring temp_directory() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetTempPathW(static_cast<DWORD>(std::size(buffer)), buffer);
    std::wstring path = size ? std::wstring(buffer, size) : L".\\";
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    return ensure_directory(join(path, L"caesium"));
}

std::wstring join(std::wstring_view directory, std::wstring_view leaf) {
    std::filesystem::path path(directory);
    path /= std::filesystem::path(leaf);
    return path.wstring();
}

std::wstring file_name(std::wstring_view path) {
    return std::filesystem::path(path).filename().wstring();
}

std::wstring stem(std::wstring_view path) {
    return std::filesystem::path(path).stem().wstring();
}

bool file_exists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::optional<std::string> read_text(const std::wstring& path) {
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) return std::nullopt;
    std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return data;
}

bool write_binary(const std::wstring& path, const void* data, size_t size, std::string& error) {
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
    std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open " + std::filesystem::path(path).string();
        return false;
    }
    if (size != 0) file.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!file) {
        error = "write failed";
        return false;
    }
    return true;
}

bool write_text(const std::wstring& path, std::string_view text, std::string& error) {
    return write_binary(path, text.data(), text.size(), error);
}

} // namespace cae::paths
