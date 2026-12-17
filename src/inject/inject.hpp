#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject {

struct Target {
    uint32_t pid = 0;
    std::wstring path;
    std::wstring name;
    // False when the process matched by name but its path could not be read
    // (usually ERROR_ACCESS_DENIED: the player is elevated or protected).
    bool accessible = true;
    std::string access_error;
};

// True when the executable name is a Roblox Player client. Both the classic
// RobloxPlayerBeta.exe and the shorter RobloxPlayer.exe name match, without
// regard to case.
bool is_roblox_process_name(const std::wstring& name);

// True when the path lives under a Roblox install: "\Roblox\Versions\...".
bool is_roblox_install_path(const std::wstring& path);

// Name or path match, so a renamed client inside the Roblox folder still counts.
bool is_roblox_target(const std::wstring& name, const std::wstring& path);

// "<step> failed (GetLastError=N)" plus a readable hint for access denied.
std::string last_error_hint(const char* step, unsigned long code);

// Enumerates Roblox Player processes. A process that matches by name is listed
// even when its path cannot be read; Target::accessible and access_error then
// say why, so the workspace can explain the problem instead of an empty list.
std::vector<Target> find_roblox();

// Standard LoadLibraryW remote thread. The DLL path must be absolute and the
// caller needs PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE
// on the target. Returns false with a readable error on any failed step and
// releases every handle it opened.
bool inject(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error);

bool is_elevated();

std::string wide_to_utf8(const std::wstring& text);

// Fixed text for the UI when no Roblox Player process exists. English and
// explicit: it names the executable the user has to open.
const char* const kNoRobloxHint = "Roblox Player is not running - open RobloxPlayerBeta.exe first";

} // namespace cae::inject
