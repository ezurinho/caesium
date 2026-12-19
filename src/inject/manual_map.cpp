#include "inject/manual_map.hpp"

#include "inject/inject.hpp"
#include "inject/pe_map.hpp"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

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
    HANDLE get() const { return value; }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

std::string step_error(const char* step) {
    return std::string(step) + " failed (GetLastError=" + std::to_string(GetLastError()) + ")";
}

std::string read_file(const std::wstring& path, std::vector<uint8_t>& out) {
    std::error_code code;
    const auto size = std::filesystem::file_size(path, code);
    if (code || size < 0x200 || size > 256u * 1024u * 1024u) return "cannot read the DLL file size";
    out.resize(static_cast<size_t>(size));
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file) return "cannot open the DLL file";
    file.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (static_cast<size_t>(file.gcount()) != out.size()) return "short read on the DLL file";
    return {};
}

// Builds a stub that calls fn(a, b, c) and stores the 64-bit return value in
// a slot at the end of the stub, so handles above 4 GB come back intact
// (GetExitCodeThread only carries 32 bits).
std::vector<uint8_t> result_stub(uint64_t fn, uint64_t a, uint64_t b, uint64_t c) {
    std::vector<uint8_t> code = {0x48, 0x83, 0xEC, 0x28, 0x48, 0xB9};
    auto push64 = [&code](uint64_t v) {
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
    };
    push64(a);
    code.push_back(0x48);
    code.push_back(0xBA);
    push64(b);
    code.push_back(0x49);
    code.push_back(0xB8);
    push64(c);
    code.push_back(0x48);
    code.push_back(0xB8);
    push64(fn);
    const std::vector<uint8_t> call = {0xFF, 0xD0};
    code.insert(code.end(), call.begin(), call.end());
    // mov [rip+disp32], rax
    const size_t store_at = code.size();
    code.push_back(0x48);
    code.push_back(0x89);
    code.push_back(0x05);
    const size_t disp_at = code.size();
    for (int i = 0; i < 4; ++i) code.push_back(0);
    code.push_back(0x48);
    code.push_back(0x83);
    code.push_back(0xC4);
    code.push_back(0x28);
    code.push_back(0xC3);
    const size_t slot_at = code.size();
    const int32_t disp = static_cast<int32_t>(slot_at - (disp_at + 4));
    code[disp_at] = static_cast<uint8_t>(disp & 0xff);
    code[disp_at + 1] = static_cast<uint8_t>((disp >> 8) & 0xff);
    code[disp_at + 2] = static_cast<uint8_t>((disp >> 16) & 0xff);
    code[disp_at + 3] = static_cast<uint8_t>((disp >> 24) & 0xff);
    (void)store_at;
    for (int i = 0; i < 8; ++i) code.push_back(0);
    return code;
}

bool remote_call(HANDLE process, void* stub_memory, uint64_t fn, uint64_t a, uint64_t b,
                 uint64_t c, uint64_t* result, DWORD* exit_code, std::string& error) {
    const std::vector<uint8_t> code = result_stub(fn, a, b, c);
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, stub_memory, code.data(), code.size(), &written) ||
        written != code.size()) {
        error = step_error("WriteProcessMemory(stub)");
        return false;
    }
    FlushInstructionCache(process, stub_memory, code.size());
    Handle thread(CreateRemoteThread(process, nullptr, 0,
                                     reinterpret_cast<LPTHREAD_START_ROUTINE>(stub_memory),
                                     nullptr, 0, nullptr));
    if (!thread.valid()) {
        error = step_error("CreateRemoteThread");
        return false;
    }
    const DWORD wait = WaitForSingleObject(thread.get(), 20000);
    if (wait != WAIT_OBJECT_0) {
        error = wait == WAIT_TIMEOUT ? "remote call timed out after 20 s" : step_error("WaitForSingleObject");
        return false;
    }
    DWORD code_out = 0;
    if (!GetExitCodeThread(thread.get(), &code_out)) {
        error = step_error("GetExitCodeThread");
        return false;
    }
    if (exit_code) *exit_code = code_out;
    if (result) {
        uint64_t value = 0;
        const size_t slot = code.size() - 8;
        SIZE_T got = 0;
        if (!ReadProcessMemory(process, static_cast<uint8_t*>(stub_memory) + slot, &value,
                               sizeof(value), &got) || got != sizeof(value)) {
            error = step_error("ReadProcessMemory(result)");
            return false;
        }
        *result = value;
    }
    return true;
}

struct ImportContext {
    HANDLE process = nullptr;
    void* stub = nullptr;
    std::unordered_map<std::string, HMODULE> local_modules;
    std::unordered_map<std::string, int64_t> base_delta;  // remote base - local base
    std::string error;
};

std::wstring widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

// Makes sure `module` is loaded in the target as well: a CRT DLL such as
// MSVCP140.dll may be absent from a small host process even though the
// workspace has it, and an address resolved only locally would point into an
// unmapped page there. LoadLibraryW runs in the target through a stub; when
// the DLL lands at the same base in both processes (shared sections), local
// GetProcAddress is valid. If ASLR gave a different base, the delta is applied.
bool remote_load_library(ImportContext& ctx, uint64_t load_library, const std::wstring& name,
                         uint64_t& handle, std::string& error) {
    const SIZE_T bytes = (name.size() + 1) * sizeof(wchar_t);
    void* remote_name = VirtualAllocEx(ctx.process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE,
                                       PAGE_READWRITE);
    if (!remote_name) {
        error = step_error("VirtualAllocEx(module name)");
        return false;
    }
    SIZE_T written = 0;
    bool ok = WriteProcessMemory(ctx.process, remote_name, name.c_str(), bytes, &written) &&
              written == bytes;
    handle = 0;
    if (ok) {
        ok = remote_call(ctx.process, ctx.stub, load_library,
                         reinterpret_cast<uint64_t>(remote_name), 0, 0, &handle, nullptr, error);
        if (!ok) error = "remote LoadLibraryW: " + error;
    } else {
        error = step_error("WriteProcessMemory(module name)");
    }
    VirtualFreeEx(ctx.process, remote_name, 0, MEM_RELEASE);
    return ok;
}

bool ensure_remote_module(ImportContext& ctx, const std::string& module, HMODULE local) {
    if (ctx.base_delta.count(module)) return true;
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto load_library =
        reinterpret_cast<uint64_t>(GetProcAddress(kernel, "LoadLibraryW"));
    if (!load_library) {
        ctx.error = "GetProcAddress(LoadLibraryW) failed";
        return false;
    }
    // Try the bare name first, then the exact path the workspace loaded
    // (System32crypt.dll and friends): some protected targets refuse a bare
    // LoadLibraryW of a system DLL because the search path is restricted.
    std::vector<std::wstring> candidates;
    candidates.push_back(widen(module));
    wchar_t full[MAX_PATH] = {};
    if (local && GetModuleFileNameW(local, full, MAX_PATH) > 0 &&
        std::wstring(full) != candidates.front()) {
        candidates.insert(candidates.begin() + 1, std::wstring(full));
    }
    wchar_t sysdir[MAX_PATH] = {};
    const UINT sys_len = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (sys_len > 0 && sys_len < MAX_PATH) {
        std::wstring sys_path = std::wstring(sysdir) + L"\\" + widen(module);
        bool known = false;
        for (const auto& existing : candidates) known = known || existing == sys_path;
        if (!known) candidates.push_back(sys_path);
    }
    uint64_t remote_handle = 0;
    std::string last_error;
    for (const auto& name : candidates) {
        std::string error;
        if (!remote_load_library(ctx, load_library, name, remote_handle, error)) {
            ctx.error = error;
            return false;
        }
        if (remote_handle != 0) break;
        last_error = "the target refused to load " + module;
    }
    const uint64_t local_base = reinterpret_cast<uint64_t>(local);
    if (remote_handle == 0) {
        ctx.error = last_error.empty() ? "the target refused to load " + module : last_error;
        return false;
    }
    ctx.base_delta[module] = static_cast<int64_t>(remote_handle) - static_cast<int64_t>(local_base);
    return true;
}

uint64_t resolve_in_target(void* raw, const std::string& module, const std::string& name,
                           bool by_ordinal, uint16_t ordinal) {
    auto* ctx = static_cast<ImportContext*>(raw);
    HMODULE local = nullptr;
    auto it = ctx->local_modules.find(module);
    if (it != ctx->local_modules.end()) {
        local = it->second;
    } else {
        local = LoadLibraryW(widen(module).c_str());
        if (!local) return 0;
        ctx->local_modules.emplace(module, local);
    }
    if (!ensure_remote_module(*ctx, module, local)) return 0;
    const auto address = reinterpret_cast<uint64_t>(
        GetProcAddress(local, by_ordinal ? reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(ordinal))
                                         : name.c_str()));
    if (!address) return 0;
    const int64_t delta = ctx->base_delta[module];
    return static_cast<uint64_t>(static_cast<int64_t>(address) + delta);
}

DWORD section_protection(uint32_t characteristics) {
    const bool exec = (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
    const bool read = (characteristics & IMAGE_SCN_MEM_READ) != 0;
    const bool write = (characteristics & IMAGE_SCN_MEM_WRITE) != 0;
    if (exec) {
        if (write) return PAGE_EXECUTE_READWRITE;
        if (read) return PAGE_EXECUTE_READ;
        return PAGE_EXECUTE;
    }
    if (write) return PAGE_READWRITE;
    if (read) return PAGE_READONLY;
    return PAGE_NOACCESS;
}

}  // namespace

bool manual_map_allowed() {
    char value[32] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_INJECT_MODE", value, sizeof(value));
    if (n == 0 || n >= sizeof(value)) return true;
    return _stricmp(value, "loadlibrary") != 0;
}

bool manual_map_forced() {
    char value[32] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_INJECT_MODE", value, sizeof(value));
    if (n == 0 || n >= sizeof(value)) return false;
    return _stricmp(value, "manual") == 0;
}

bool manual_inject(uint32_t pid, const std::wstring& dll_path, std::string& error,
                   uint64_t* mapped_base_out) {
    error.clear();
    if (mapped_base_out) *mapped_base_out = 0;
    if (pid == 0 || pid == GetCurrentProcessId()) {
        error = "refusing to inject into pid 0 or the workspace itself";
        return false;
    }
    if (dll_path.empty() || !std::filesystem::path(dll_path).is_absolute()) {
        error = "the DLL path must be absolute";
        return false;
    }
    std::vector<uint8_t> file;
    error = read_file(dll_path, file);
    if (!error.empty()) return false;

    pe::Image info;
    if (!pe::parse(file.data(), file.size(), info, error)) return false;
    std::vector<uint8_t> image;
    if (!pe::layout(file.data(), file.size(), info, image, error)) return false;
    std::vector<pe::ImportRef> imports;
    if (!pe::collect_imports(image, info, imports, error)) return false;
    if (imports.size() > 8192) {
        error = "too many imports to map safely";
        return false;
    }

    Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                               FALSE, pid));
    if (!process.valid()) {
        error = last_error_hint("OpenProcess", GetLastError());
        return false;
    }

    void* base = VirtualAllocEx(process.get(), reinterpret_cast<void*>(info.image_base),
                                info.size_of_image, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!base) {
        base = VirtualAllocEx(process.get(), nullptr, info.size_of_image,
                              MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    }
    if (!base) {
        error = step_error("VirtualAllocEx(image)");
        return false;
    }
    const uint64_t mapped_base = reinterpret_cast<uint64_t>(base);
    auto release = [&]() { VirtualFreeEx(process.get(), base, 0, MEM_RELEASE); };

    int relocated = 0;
    if (!pe::relocate(image, info, mapped_base, relocated, error)) {
        release();
        return false;
    }

    void* stub = VirtualAllocEx(process.get(), nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE,
                                PAGE_EXECUTE_READWRITE);
    if (!stub) {
        error = step_error("VirtualAllocEx(stub)");
        release();
        return false;
    }
    auto release_stub = [&]() { VirtualFreeEx(process.get(), stub, 0, MEM_RELEASE); };

    ImportContext context;
    context.process = process.get();
    context.stub = stub;
    if (!pe::resolve_imports(image, imports, &resolve_in_target, &context, error)) {
        if (!context.error.empty()) error += " (" + context.error + ")";
        release_stub();
        release();
        return false;
    }
    std::vector<uint32_t> tls;
    if (!pe::tls_callbacks(image, info, mapped_base, tls, error)) {
        release_stub();
        release();
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(process.get(), base, image.data(), image.size(), &written) ||
        written != image.size()) {
        error = step_error("WriteProcessMemory(image)");
        release_stub();
        release();
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtectEx(process.get(), base, info.size_of_headers, PAGE_READONLY, &old)) {
        error = step_error("VirtualProtectEx(headers)");
        release_stub();
        release();
        return false;
    }
    for (const auto& sec : info.sections) {
        const uint32_t extent = sec.virtual_size > 0 ? sec.virtual_size : sec.raw_size;
        if (extent == 0) continue;
        DWORD prev = 0;
        if (!VirtualProtectEx(process.get(),
                              static_cast<uint8_t*>(base) + sec.virtual_address, extent,
                              section_protection(sec.characteristics), &prev)) {
            error = step_error("VirtualProtectEx(section)");
            release_stub();
            release();
            return false;
        }
    }

    for (const uint32_t cb_rva : tls) {
        DWORD exit_code = 0;
        if (!remote_call(process.get(), stub, mapped_base + cb_rva, mapped_base, 1, 0, nullptr,
                         &exit_code, error)) {
            release_stub();
            release();
            return false;
        }
    }

    if (info.entry_rva == 0) {
        error = "the DLL has no entry point";
        release_stub();
        release();
        return false;
    }
    DWORD dll_main_result = 0;
    if (!remote_call(process.get(), stub, mapped_base + info.entry_rva, mapped_base, 1, 0,
                     nullptr, &dll_main_result, error)) {
        release_stub();
        release();
        return false;
    }
    release_stub();
    if (dll_main_result != 1) {
        char code[32] = {};
        std::snprintf(code, sizeof(code), "0x%08lx", static_cast<unsigned long>(dll_main_result));
        error = std::string("manual map: DllMain failed (exit code ") + code +
                (dll_main_result == 0 ? ", returned FALSE" : ", exception or crash") + ")";
        release();
        return false;
    }
    if (mapped_base_out) *mapped_base_out = mapped_base;
    return true;
}

}  // namespace cae::inject
