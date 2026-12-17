#include "inject/inject.hpp"

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <filesystem>

namespace cae::inject {

namespace {

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(other.value) { other.value = nullptr; }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
    HANDLE get() const { return value; }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

std::string last_error_text(const char* step) {
    return std::string(step) + " failed (GetLastError=" + std::to_string(GetLastError()) + ")";
}

std::wstring lower_ascii_w(std::wstring text) {
    for (wchar_t& ch : text) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return text;
}

std::wstring process_path(DWORD pid, DWORD* error = nullptr) {
    if (error) *error = 0;
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) {
        if (error) *error = GetLastError();
        return {};
    }
    wchar_t buffer[MAX_PATH * 2] = {};
    DWORD size = static_cast<DWORD>(std::size(buffer));
    if (!QueryFullProcessImageNameW(process.get(), 0, buffer, &size)) {
        if (error) *error = GetLastError();
        return {};
    }
    return std::wstring(buffer, size);
}

bool same_module(const std::wstring& left, const std::wstring& right) {
    return _wcsicmp(std::filesystem::path(left).filename().c_str(),
                    std::filesystem::path(right).filename().c_str()) == 0;
}

} // namespace

std::string wide_to_utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

bool is_roblox_process_name(const std::wstring& name) {
    // The player ships as RobloxPlayerBeta.exe; newer installers also use the
    // shorter RobloxPlayer.exe name. Compare the file name only, case-folded.
    const std::wstring file = lower_ascii_w(std::filesystem::path(name).filename().wstring());
    return file == L"robloxplayerbeta.exe" || file == L"robloxplayer.exe";
}

bool is_roblox_install_path(const std::wstring& path) {
    if (path.empty()) return false;
    return lower_ascii_w(path).find(L"\\roblox\\versions\\") != std::wstring::npos;
}

bool is_roblox_target(const std::wstring& name, const std::wstring& path) {
    return is_roblox_process_name(name) || is_roblox_install_path(path);
}

std::string last_error_hint(const char* step, unsigned long code) {
    std::string text = std::string(step) + " failed (GetLastError=" + std::to_string(code) + ")";
    if (code == ERROR_ACCESS_DENIED) {
        text += ": access denied. Roblox Player may be elevated or protected; run Caesium as "
                "administrator";
    }
    return text;
}

std::vector<Target> find_roblox() {
    std::vector<Target> targets;
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return targets;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.get(), &entry)) return targets;
    do {
        if (!is_roblox_process_name(entry.szExeFile)) continue;
        Target target;
        target.pid = entry.th32ProcessID;
        target.name = entry.szExeFile;
        DWORD path_error = 0;
        target.path = process_path(entry.th32ProcessID, &path_error);
        if (target.path.empty()) {
            // Still listed: the name matched, so the user has the player open.
            // The workspace explains the access problem instead of hiding it.
            target.accessible = false;
            target.access_error = path_error ? last_error_hint("reading the player path", path_error)
                                             : "the player path could not be read";
        } else if (!is_roblox_target(target.name, target.path)) {
            continue;
        }
        targets.push_back(std::move(target));
    } while (Process32NextW(snapshot.get(), &entry));
    return targets;
}

bool module_loaded(uint32_t pid, const std::wstring& dll_path, std::string& error) {
    error.clear();
    Handle process(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid));
    if (!process.valid()) {
        error = last_error_text("OpenProcess");
        return false;
    }
    HMODULE modules[1024];
    DWORD needed = 0;
    if (!EnumProcessModulesEx(process.get(), modules, sizeof(modules), &needed, LIST_MODULES_ALL)) {
        error = last_error_text("EnumProcessModulesEx");
        return false;
    }
    const DWORD count = needed / sizeof(HMODULE);
    for (DWORD i = 0; i < count && i < 1024; ++i) {
        wchar_t name[MAX_PATH] = {};
        if (!GetModuleFileNameExW(process.get(), modules[i], name, MAX_PATH)) continue;
        if (same_module(name, dll_path)) return true;
    }
    return false;
}

bool inject(uint32_t pid, const std::wstring& dll_path, std::string& error) {
    error.clear();
    if (pid == 0 || pid == GetCurrentProcessId()) {
        error = "refusing to inject into pid 0 or the workspace itself";
        return false;
    }
    if (dll_path.empty() || !std::filesystem::path(dll_path).is_absolute()) {
        error = "the DLL path must be absolute";
        return false;
    }
    if (GetFileAttributesW(dll_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        error = "the DLL does not exist: " + wide_to_utf8(dll_path);
        return false;
    }

    std::string module_error;
    if (module_loaded(pid, dll_path, module_error)) {
        error = "the core is already loaded in the target";
        return false;
    }

    Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                               FALSE, pid));
    if (!process.valid()) {
        error = last_error_hint("OpenProcess", GetLastError());
        return false;
    }

    const SIZE_T bytes = (dll_path.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process.get(), nullptr, bytes, MEM_COMMIT | MEM_RESERVE,
                                  PAGE_READWRITE);
    if (!remote) {
        error = last_error_text("VirtualAllocEx");
        return false;
    }

    bool ok = false;
    do {
        SIZE_T written = 0;
        if (!WriteProcessMemory(process.get(), remote, dll_path.c_str(), bytes, &written) ||
            written != bytes) {
            error = last_error_text("WriteProcessMemory");
            break;
        }

        const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        const auto load_library =
            reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel, "LoadLibraryW"));
        if (!load_library) {
            error = last_error_text("GetProcAddress(LoadLibraryW)");
            break;
        }

        Handle thread(CreateRemoteThread(process.get(), nullptr, 0, load_library, remote, 0,
                                         nullptr));
        if (!thread.valid()) {
            error = last_error_text("CreateRemoteThread");
            break;
        }

        const DWORD wait = WaitForSingleObject(thread.get(), 15000);
        if (wait != WAIT_OBJECT_0) {
            error = wait == WAIT_TIMEOUT ? "LoadLibraryW timed out after 15 s"
                                         : last_error_text("WaitForSingleObject");
            break;
        }

        DWORD exit_code = 0;
        if (!GetExitCodeThread(thread.get(), &exit_code)) {
            error = last_error_text("GetExitCodeThread");
            break;
        }
        if (exit_code == 0) {
            error = "LoadLibraryW returned NULL; the DLL failed to load or a dependency is missing";
            break;
        }
        ok = true;
    } while (false);

    VirtualFreeEx(process.get(), remote, 0, MEM_RELEASE);
    return ok;
}

bool is_elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const bool elevated =
        GetTokenInformation(token, TokenElevation, &elevation, size, &size) && elevation.TokenIsElevated;
    CloseHandle(token);
    return elevated;
}

} // namespace cae::inject
