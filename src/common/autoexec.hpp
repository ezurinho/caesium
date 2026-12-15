#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cae::autoexec {

struct ScriptEntry {
    std::wstring path;
    std::string name;
    std::string relative;
    size_t bytes = 0;
};

// Scans a folder (not recursive) for .lua/.luau regular files, sorted by name
// (case-insensitive, then raw). Files bigger than max_bytes are skipped and the
// list is capped at max_files so a stray folder can never flood a session.
std::vector<ScriptEntry> scan_folder(const std::wstring& folder, size_t max_bytes, size_t max_files);

// Recursive scan for the workspace sidebar: .lua/.luau files under root,
// sorted by relative path, capped at max_files, skipping files over max_bytes.
std::vector<ScriptEntry> scan_workspace(const std::wstring& root, size_t max_bytes, size_t max_files);

// Default folder: <app_data>\autoexec (created on demand by the caller).
std::wstring autoexec_folder(const std::wstring& data_root);

} // namespace cae::autoexec
