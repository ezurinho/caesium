#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject {

struct Target {
    uint32_t pid = 0;
    std::wstring path;
    std::wstring name;
};

// Enumerates processes whose executable is RobloxPlayerBeta.exe.
std::vector<Target> find_roblox();

// Standard LoadLibraryW remote thread. The DLL path must be absolute and the
// caller needs PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE
// on the target. Returns false with a readable error on any failed step and
// releases every handle it opened.
bool inject(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool is_elevated();

std::string wide_to_utf8(const std::wstring& text);

} // namespace cae::inject
