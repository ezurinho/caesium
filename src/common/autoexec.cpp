#include "common/autoexec.hpp"

#include "common/paths.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace cae::autoexec {

namespace {

std::string lower_ascii_str(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

bool is_script(const std::wstring& filename) {
    const std::string lower = lower_ascii_str(std::filesystem::path(filename).extension().string());
    return lower == ".lua" || lower == ".luau";
}

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

bool entry_less(const ScriptEntry& a, const ScriptEntry& b) {
    const std::string la = lower_ascii_str(a.relative);
    const std::string lb = lower_ascii_str(b.relative);
    if (la != lb) return la < lb;
    return a.relative < b.relative;
}

} // namespace

std::wstring autoexec_folder(const std::wstring& data_root) {
    return paths::join(data_root, L"autoexec");
}

std::vector<ScriptEntry> scan_folder(const std::wstring& folder, size_t max_bytes, size_t max_files) {
    std::vector<ScriptEntry> out;
    if (folder.empty() || max_files == 0) return out;
    std::error_code code;
    std::filesystem::directory_iterator it(std::filesystem::path(folder), code);
    const std::filesystem::directory_iterator end;
    while (!code && it != end && out.size() < max_files) {
        std::error_code entry_code;
        const std::filesystem::directory_entry entry = *it;
        it.increment(code);
        if (!entry.is_regular_file(entry_code)) continue;
        const std::wstring filename = entry.path().filename().wstring();
        if (!is_script(filename)) continue;
        const auto bytes = entry.file_size(entry_code);
        if (entry_code || bytes > max_bytes) continue;
        ScriptEntry item;
        item.path = entry.path().wstring();
        item.name = utf8(filename);
        item.relative = item.name;
        item.bytes = static_cast<size_t>(bytes);
        out.push_back(std::move(item));
    }
    std::sort(out.begin(), out.end(), entry_less);
    return out;
}

std::vector<ScriptEntry> scan_workspace(const std::wstring& root, size_t max_bytes, size_t max_files) {
    std::vector<ScriptEntry> out;
    if (root.empty() || max_files == 0) return out;
    std::error_code code;
    std::filesystem::recursive_directory_iterator it(std::filesystem::path(root), code);
    const std::filesystem::recursive_directory_iterator end;
    while (!code && it != end && out.size() < max_files) {
        std::error_code entry_code;
        const std::filesystem::directory_entry entry = *it;
        it.increment(code);
        if (!entry.is_regular_file(entry_code)) continue;
        const std::wstring filename = entry.path().filename().wstring();
        if (!is_script(filename)) continue;
        const auto bytes = entry.file_size(entry_code);
        if (entry_code || bytes > max_bytes) continue;
        const auto rel = std::filesystem::relative(entry.path(), std::filesystem::path(root), entry_code);
        if (entry_code) continue;
        ScriptEntry item;
        item.path = entry.path().wstring();
        item.name = utf8(filename);
        item.relative = utf8(rel.generic_wstring());
        item.bytes = static_cast<size_t>(bytes);
        out.push_back(std::move(item));
    }
    std::sort(out.begin(), out.end(), entry_less);
    return out;
}

} // namespace cae::autoexec
