#include "inject/manual_map.hpp"

#include "inject/inject.hpp"
#include "inject/pe_map.hpp"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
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
    uint32_t pid = 0;
    void* stub = nullptr;
    std::unordered_map<std::string, HMODULE> local_modules;
    std::unordered_map<std::string, uint64_t> remote_bases;  // module -> base in target
    std::unordered_map<std::string, uint64_t> stub_addresses;  // module!name -> remote stub
    std::unordered_set<std::string> reported;
    std::vector<std::string> trace;
    std::string error;
};

constexpr size_t kImportStubOffset = 0x800;  // no-op / fail stubs live after the call stub

std::wstring widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

std::string hex64(uint64_t value) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%llx", static_cast<unsigned long long>(value));
    return std::string(text);
}

std::string narrow_lower(const wchar_t* text) {
    std::string out;
    if (!text) return out;
    for (const wchar_t* p = text; *p && out.size() < 260; ++p) {
        const wchar_t c = *p;
        out.push_back(c < 0x80 ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '?');
    }
    return out;
}

bool read_remote(HANDLE process, uint64_t address, void* out, size_t size) {
    if (address == 0 || size == 0) return false;
    SIZE_T got = 0;
    return ReadProcessMemory(process, reinterpret_cast<const void*>(address), out, size, &got) &&
           got == size;
}

// Loads `module` in the target through a remote LoadLibraryW. Only used for
// non-system DLLs (CRT, C++ runtime) that are absent from the target: system
// DLLs go through remote_module_base() or a safe stub, because Hyperion hooks
// LdrLoadDll and refuses them.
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
    if (ctx.remote_bases.count(module)) return true;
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
    if (remote_handle == 0) {
        ctx.error = last_error.empty() ? "the target refused to load " + module : last_error;
        return false;
    }
    ctx.remote_bases[module] = remote_handle;
    ctx.trace.push_back(module + " loaded in target through remote LoadLibraryW");
    return true;
}

void note_trace(ImportContext& ctx, const std::string& module, const std::string& line) {
    if (!ctx.reported.insert(module).second) return;
    if (ctx.trace.size() < 12) ctx.trace.push_back(line);
    // Opt-in diagnostics: CAESIUM_MAP_TRACE=1 prints how each module resolved.
    static const bool trace_on = [] {
        char value[8] = {};
        const DWORD n = GetEnvironmentVariableA("CAESIUM_MAP_TRACE", value, sizeof(value));
        return n > 0 && value[0] == '1';
    }();
    if (trace_on) std::fprintf(stderr, "[map] %s\n", line.c_str());
}

uint64_t write_import_stub(ImportContext& ctx, const std::string& module, const std::string& name,
                           int kind) {
    const std::string key = module + "!" + name;
    auto it = ctx.stub_addresses.find(key);
    if (it != ctx.stub_addresses.end()) return it->second;
    const size_t index = ctx.stub_addresses.size();
    if (index >= 96) return 0;
    uint8_t code[8] = {};
    if (kind == 1) {
        // xor eax, eax; ret -> STATUS_SUCCESS
        code[0] = 0x31;
        code[1] = 0xC0;
        code[2] = 0xC3;
    } else {
        // mov eax, 0xC0000001; ret -> STATUS_UNSUCCESSFUL
        code[0] = 0xB8;
        code[1] = 0x01;
        code[2] = 0x00;
        code[3] = 0x00;
        code[4] = 0xC0;
        code[5] = 0xC3;
    }
    auto* at = static_cast<uint8_t*>(ctx.stub) + kImportStubOffset + index * 8;
    SIZE_T written = 0;
    if (!WriteProcessMemory(ctx.process, at, code, sizeof(code), &written) || written != sizeof(code)) {
        return 0;
    }
    FlushInstructionCache(ctx.process, at, sizeof(code));
    const uint64_t address = reinterpret_cast<uint64_t>(at);
    ctx.stub_addresses.emplace(key, address);
    note_trace(ctx, module + "!stub",
               key + " -> safe stub (" + (kind == 1 ? "no-op" : "fail closed") +
                   ", module not loaded in target)");
    return address;
}

HMODULE local_module(ImportContext& ctx, const std::string& module) {
    auto it = ctx.local_modules.find(module);
    if (it != ctx.local_modules.end()) return it->second;
    HMODULE local = LoadLibraryW(widen(module).c_str());
    if (local) ctx.local_modules.emplace(module, local);
    return local;
}

uint64_t target_module_base(ImportContext& ctx, const std::string& module) {
    auto it = ctx.remote_bases.find(module);
    if (it != ctx.remote_bases.end()) return it->second;
    const uint64_t base = remote_module_base(ctx.process, ctx.pid, module);
    if (base) ctx.remote_bases.emplace(module, base);
    return base;
}

// ---------------------------------------------------------------------------
// Missing system modules: map the DLL from System32 into the target.
//
// Hyperion refuses LdrLoadDll for system DLLs, so a module that is not loaded
// in the target (winhttp, advapi32, ...) cannot be brought in with
// LoadLibraryW. Instead the PE is mapped here like the main image: parse,
// layout, relocate, resolve its imports (recursively mapping any other missing
// module, up to a small depth), write the image, run its DllMain. Exports of a
// mapped module resolve by RVA from a local instance (base delta), so the
// mapped DLL behaves like a real loaded module.

uint64_t remote_export(ImportContext& ctx, const std::string& module, const std::string& name,
                       bool by_ordinal, uint16_t ordinal, int depth);

// Only DLLs whose DllMain is safe to run inside another process are mapped
// from System32. UI stacks (user32, gdi32, win32u, ole32) can block or attach
// to the window station in DllMain, so they keep the safe stub path.
bool is_map_candidate(const std::string& module) {
    static const char* const kCandidates[] = {
        "winhttp.dll", "advapi32.dll", "sechost.dll", "rpcrt4.dll", "bcrypt.dll",
        "bcryptprimitives.dll", "ncrypt.dll", "crypt32.dll", "sspicli.dll", "wintrust.dll",
        "msvcrt.dll",
    };
    const std::string name = module_name_lower(module);
    for (const char* entry : kCandidates) {
        if (name == entry) return true;
    }
    return false;
}

uint64_t map_missing_module(ImportContext& ctx, const std::string& module, int depth) {
    const std::string want = module_name_lower(module);
    if (!is_map_candidate(want)) return 0;
    auto known = ctx.remote_bases.find(want);
    if (known != ctx.remote_bases.end()) return known->second;
    if (depth > 3) return 0;
    HMODULE local = local_module(ctx, want);
    if (!local) return 0;
    wchar_t file_path[MAX_PATH] = {};
    if (GetModuleFileNameW(local, file_path, MAX_PATH) == 0) return 0;
    std::vector<uint8_t> file;
    std::string read_error = read_file(file_path, file);
    if (!read_error.empty()) return 0;
    pe::Image info;
    std::string error;
    if (!pe::parse(file.data(), file.size(), info, error)) return 0;
    std::vector<uint8_t> image;
    if (!pe::layout(file.data(), file.size(), info, image, error)) return 0;
    std::vector<pe::ImportRef> imports;
    if (!pe::collect_imports(image, info, imports, error)) return 0;
    const uint64_t preferred = info.image_base;
    void* base = VirtualAllocEx(ctx.process, reinterpret_cast<void*>(preferred), info.size_of_image,
                                MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!base) {
        base = VirtualAllocEx(ctx.process, nullptr, info.size_of_image, MEM_COMMIT | MEM_RESERVE,
                              PAGE_EXECUTE_READWRITE);
    }
    if (!base) return 0;
    const uint64_t remote_base = reinterpret_cast<uint64_t>(base);
    auto release = [&]() { VirtualFreeEx(ctx.process, base, 0, MEM_RELEASE); };
    int relocated = 0;
    if (!pe::relocate(image, info, remote_base, relocated, error)) {
        release();
        return 0;
    }
    struct ChildResolver {
        ImportContext* ctx = nullptr;
        int depth = 0;
    } child{&ctx, depth};
    const auto resolver = [](void* raw, const std::string& mod, const std::string& name,
                             bool by_ord, uint16_t ord) -> uint64_t {
        ChildResolver* self = static_cast<ChildResolver*>(raw);
        uint64_t address = remote_export(*self->ctx, mod, name, by_ord, ord, self->depth + 1);
        if (address != 0) return address;
        if (by_ord) return 0;
        return write_import_stub(*self->ctx, mod, name, generic_stub_kind(name));
    };
    if (!pe::resolve_imports(image, imports, resolver, &child, error)) {
        release();
        return 0;
    }
    SIZE_T written = 0;
    if (!WriteProcessMemory(ctx.process, base, image.data(), image.size(), &written) ||
        written != image.size()) {
        release();
        return 0;
    }
    FlushInstructionCache(ctx.process, base, image.size());
    // Run DllMain(base, DLL_PROCESS_ATTACH, nullptr) the same way the main
    // image is started. A DLL whose DllMain refuses is not usable.
    if (info.entry_rva != 0) {
        DWORD exit_code = 0;
        std::string call_error;
        if (!remote_call(ctx.process, ctx.stub, remote_base + info.entry_rva, remote_base, 1, 0,
                         nullptr, &exit_code, call_error) ||
            exit_code != 1) {
            release();
            return 0;
        }
    }
    ctx.remote_bases[want] = remote_base;
    note_trace(ctx, want, want + " mapped from System32 in target at base 0x" + hex64(remote_base));
    return remote_base;
}

uint64_t remote_export(ImportContext& ctx, const std::string& raw_module, const std::string& name,
                       bool by_ordinal, uint16_t ordinal, int depth) {
    const std::string module = module_name_lower(raw_module);
    HMODULE local = local_module(ctx, module);
    if (!local) return 0;
    const auto address = reinterpret_cast<uint64_t>(GetProcAddress(
        local, by_ordinal ? reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(ordinal)) : name.c_str()));
    if (!address) return 0;
    // Forwarded exports live in another module: find the owner of the address
    // and correlate that module with the target instead of the module we asked.
    std::string owner_name = module;
    uint64_t owner_local = reinterpret_cast<uint64_t>(local);
    HMODULE owner = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(address), &owner) &&
        owner) {
        wchar_t owner_path[MAX_PATH] = {};
        if (GetModuleFileNameW(owner, owner_path, MAX_PATH) > 0) {
            std::wstring path(owner_path);
            const size_t slash = path.find_last_of(L"\\/");
            if (slash != std::wstring::npos) path = path.substr(slash + 1);
            const std::string lower = narrow_lower(path.c_str());
            if (!lower.empty()) {
                owner_name = lower;
                owner_local = reinterpret_cast<uint64_t>(owner);
            }
        }
    }
    uint64_t remote_base = target_module_base(ctx, owner_name);
    if (remote_base == 0 && is_map_candidate(owner_name)) remote_base = map_missing_module(ctx, owner_name, depth);
    if (remote_base == 0) return 0;
    return address - owner_local + remote_base;
}

uint64_t resolve_in_target(void* raw, const std::string& raw_module, const std::string& name,
                           bool by_ordinal, uint16_t ordinal) {
    auto* ctx = static_cast<ImportContext*>(raw);
    const std::string module = module_name_lower(raw_module);
    HMODULE local = local_module(*ctx, module);

    // API-set imports (api-ms-win-*) have no file of their own on disk for the
    // loader: they forward to a host DLL (api-ms-win-crt-* -> ucrtbase,
    // api-ms-win-core-* -> kernelbase, ...). Resolve through the host that is
    // already loaded in the target (or map the host from System32), and only
    // fall back to a safe stub if no host can be found. Never LoadLibraryW the
    // API-set name in the target.
    if (module.rfind("api-ms-win-", 0) == 0) {
        const std::string host = api_set_host(module);
        if (!host.empty() && host != module) {
            std::string saved = ctx->error;
            const uint64_t resolved = resolve_in_target(raw, host, name, by_ordinal, ordinal);
            if (resolved != 0) {
                note_trace(*ctx, module, module + " -> " + host + " (API set, resolved in target)");
                return resolved;
            }
            ctx->error = saved;
        }
        ctx->error.clear();
        const uint64_t stub =
            write_import_stub(*ctx, module, name, by_ordinal ? 2 : generic_stub_kind(name));
        if (stub != 0) return stub;
        ctx->error = module + "!" + name + " cannot be resolved: no host DLL in the target";
        return 0;
    }

    // 1. The target already has the module (PEB loader list or module
    // snapshot): apply the base delta to the local export. No LoadLibraryW.
    const uint64_t remote = target_module_base(*ctx, module);
    if (remote != 0 && local) {
        const uint64_t resolved = remote_export(*ctx, module, name, by_ordinal, ordinal, 1);
        if (resolved == 0) return 0;
        note_trace(*ctx, module,
                   module + " from target module list, base 0x" + hex64(remote));
        return resolved;
    }

    // 2. bcrypt.dll is not loaded in the target. Hyperion refuses
    // LoadLibraryW("bcrypt.dll") through its LdrLoadDll hook, so the CNG
    // imports get safe stubs: cleanup calls are no-ops that return
    // STATUS_SUCCESS, hashing calls fail closed with STATUS_UNSUCCESSFUL so
    // the Luau caller reports an error instead of hashing zeros.
    if (module == "bcrypt.dll") {
        const int kind = by_ordinal ? 0 : bcrypt_stub_kind(name);
        if (kind != 0) {
            const uint64_t stub = write_import_stub(*ctx, module, name, kind);
            if (stub == 0) ctx->error = "cannot write a bcrypt stub for " + name + " in the target";
            return stub;
        }
        ctx->error = "bcrypt.dll!" + name + " is not loaded in the target and has no safe stub";
        return 0;
    }

    // 3. Any other module that is not loaded in the target: system DLLs
    // (winhttp, ncrypt, sechost, ...) are NEVER loaded through LoadLibraryW
    // because Hyperion hooks LdrLoadDll and refuses them. The mapper must
    // not abort for a refused load: resolve the export from the local copy
    // and hand back a safe stub (no-op for cleanup calls, fail closed for
    // everything else) so the map completes and reports the next real error.
    if (is_protected_system_module(module)) {
        // Map the DLL from System32 into the target first (real exports, by
        // RVA from a local instance). If that fails (the target refuses the
        // mapping or its DllMain), fall back to a safe stub instead of
        // aborting.
        if (local != nullptr && map_missing_module(*ctx, module, 0) != 0) {
            const uint64_t resolved = remote_export(*ctx, module, name, by_ordinal, ordinal, 1);
            if (resolved != 0) return resolved;
        }
        const int kind = by_ordinal ? 2 : generic_stub_kind(name);
        const uint64_t stub = write_import_stub(*ctx, module, name, kind);
        if (stub == 0) ctx->error = "cannot write a stub for " + module + "!" + name + " in the target";
        return stub;
    }

    // 4. Non-system runtime DLLs (MSVCP140, VCRUNTIME140...): try a remote
    // load in the target; if the target refuses it, use a safe stub instead
    // of aborting the whole map.
    if (!local) {
        const uint64_t stub = write_import_stub(*ctx, module, name, by_ordinal ? 2 : generic_stub_kind(name));
        if (stub == 0) ctx->error = "cannot resolve " + module + "!" + name + " and cannot write a stub";
        return stub;
    }
    if (!ensure_remote_module(*ctx, module, local)) {
        ctx->error.clear();
        const uint64_t stub = write_import_stub(*ctx, module, name, by_ordinal ? 2 : generic_stub_kind(name));
        if (stub == 0) ctx->error = "cannot resolve " + module + "!" + name + " and cannot write a stub";
        return stub;
    }
    const auto address = reinterpret_cast<uint64_t>(GetProcAddress(
        local, by_ordinal ? reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(ordinal)) : name.c_str()));
    if (!address) return 0;
    const uint64_t remote_base = ctx->remote_bases[module];
    return static_cast<uint64_t>(static_cast<int64_t>(address) +
                                 (static_cast<int64_t>(remote_base) -
                                  static_cast<int64_t>(reinterpret_cast<uint64_t>(local))));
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

std::string module_name_lower(const std::string& path) {
    const size_t cut = path.find_last_of("\\/");
    std::string name = cut == std::string::npos ? path : path.substr(cut + 1);
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}

bool is_protected_system_module(const std::string& module) {
    static const char* const kProtected[] = {
        "bcrypt.dll", "ncrypt.dll", "ntdll.dll", "kernel32.dll", "kernelbase.dll",
        "user32.dll", "gdi32.dll", "advapi32.dll", "winhttp.dll", "ucrtbase.dll",
        "sechost.dll", "rpcrt4.dll", "ole32.dll", "oleaut32.dll", "combase.dll",
        "shlwapi.dll", "shell32.dll", "ws2_32.dll", "crypt32.dll", "msvcrt.dll",
        "bcryptprimitives.dll", "win32u.dll", "wldp.dll",
    };
    const std::string name = module_name_lower(module);
    if (name.rfind("api-ms-win-crt-", 0) == 0) return true;
    for (const char* entry : kProtected) {
        if (name == entry) return true;
    }
    return false;
}

int bcrypt_stub_kind(const std::string& name) {
    // Cleanup calls: success no-op is a valid implementation.
    static const char* const kNoOp[] = {
        "BCryptDestroyHash", "BCryptCloseAlgorithmProvider", "BCryptFreeBuffer",
        "BCryptDestroyKey", "BCryptDestroySecret",
    };
    for (const char* entry : kNoOp) {
        if (name == entry) return 1;
    }
    // Everything else under BCrypt* fails closed: the caller sees an error
    // instead of a silently wrong hash or key.
    if (name.rfind("BCrypt", 0) == 0) return 2;
    return 0;
}

std::string api_set_host(const std::string& module) {
    const std::string name = module_name_lower(module);
    if (name.rfind("api-ms-win-", 0) != 0) return std::string();
    // Contract names are stable per family; the direct table covers every
    // family the runtime and common game libraries import.
    static const struct {
        const char* prefix;
        const char* host;
    } kHosts[] = {
        {"api-ms-win-crt-", "ucrtbase.dll"},
        {"api-ms-win-core-winrt", "combase.dll"},
        {"api-ms-win-core-com", "combase.dll"},
        {"api-ms-win-core-", "kernelbase.dll"},
        {"api-ms-win-security-", "advapi32.dll"},
        {"api-ms-win-service-", "advapi32.dll"},
        {"api-ms-win-shcore", "shcore.dll"},
        {"api-ms-win-shell", "shlwapi.dll"},
        {"api-ms-win-eventing", "sechost.dll"},
        {"api-ms-win-appmodel", "kernelbase.dll"},
        {"api-ms-win-devices", "kernelbase.dll"},
    };
    for (const auto& entry : kHosts) {
        if (name.rfind(entry.prefix, 0) == 0) return entry.host;
    }
    // Unknown family: the local loader resolves the API-set contract to its
    // real host file, which gives us the host name without a table entry.
    HMODULE local = LoadLibraryExW(widen(name).c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (local) {
        wchar_t path[MAX_PATH] = {};
        if (GetModuleFileNameW(local, path, MAX_PATH) > 0) {
            return module_name_lower(narrow_lower(path).c_str());
        }
    }
    return "kernelbase.dll";
}

int generic_stub_kind(const std::string& name) {
    // Cleanup / release calls: a success no-op is a valid implementation.
    static const char* const kNoOpPrefix[] = {
        "Destroy", "Free", "Close", "Release", "Delete", "Uninitialize", "Remove",
        "Reset", "Unlock", "Clear",
    };
    for (const char* prefix : kNoOpPrefix) {
        if (name.rfind(prefix, 0) == 0) return 1;
    }
    // WinHttpCloseHandle and friends: a handle release, success no-op.
    if (name.size() > 11 && name.compare(name.size() - 11, 11, "CloseHandle") == 0) return 1;
    // Anything that opens, sends, queries or allocates fails closed.
    return 2;
}

uint64_t remote_module_base(void* process, uint32_t pid, const std::string& module) {
    const std::string want = module_name_lower(module);
    if (!process || want.empty()) return 0;
    // 1. Toolhelp module snapshot (works for any process of the same or lower
    // privilege; a protected game may refuse it, then the PEB walk runs).
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Module32FirstW(snapshot, &entry)) {
            do {
                if (narrow_lower(entry.szModule) == want) {
                    const uint64_t base = reinterpret_cast<uint64_t>(entry.modBaseAddr);
                    CloseHandle(snapshot);
                    return base;
                }
            } while (Module32NextW(snapshot, &entry));
        }
        CloseHandle(snapshot);
    }
    // 2. PEB loader list walk with ReadProcessMemory.
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto query = ntdll ? reinterpret_cast<LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG)>(
                                   GetProcAddress(ntdll, "NtQueryInformationProcess"))
                             : nullptr;
    if (!query) return 0;
    struct ProcessBasicInformation {
        LONG exit_status;
        uint64_t peb_base;
        uint64_t affinity_mask;
        LONG base_priority;
        uint64_t unique_process_id;
        uint64_t inherited_from;
    } basic{};
    ULONG returned = 0;
    if (query(process, 0 /*ProcessBasicInformation*/, &basic, sizeof(basic), &returned) < 0 ||
        basic.peb_base == 0) {
        return 0;
    }
    uint64_t ldr = 0;
    if (!read_remote(process, basic.peb_base + PebOffsets::kPebLdr, &ldr, sizeof(ldr)) || !ldr) return 0;
    struct ListEntry {
        uint64_t flink;
        uint64_t blink;
    } head{};
    if (!read_remote(process, ldr + PebOffsets::kLdrInLoadOrder, &head, sizeof(head)) || !head.flink) {
        return 0;
    }
    const uint64_t head_address = ldr + PebOffsets::kLdrInLoadOrder;
    uint64_t current = head.flink;
    for (int index = 0; index < 2048 && current != 0 && current != head_address; ++index) {
        ListEntry links{};
        if (!read_remote(process, current, &links, sizeof(links)) || !links.flink) break;
        uint64_t dll_base = 0;
        uint16_t length = 0;
        uint64_t buffer = 0;
        if (read_remote(process, current + PebOffsets::kEntryDllBase, &dll_base, sizeof(dll_base)) &&
            read_remote(process, current + PebOffsets::kEntryBaseName, &length, sizeof(length)) &&
            read_remote(process, current + PebOffsets::kEntryBaseName + PebOffsets::kUnicodeBuffer,
                        &buffer, sizeof(buffer)) &&
            length > 0 && length <= 520 && buffer != 0) {
            wchar_t name[261] = {};
            if (read_remote(process, buffer, name, length)) {
                if (narrow_lower(name) == want) return dll_base;
            }
        }
        current = links.flink;
    }
    return 0;
}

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

    void* stub = VirtualAllocEx(process.get(), nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE,
                                PAGE_EXECUTE_READWRITE);
    if (!stub) {
        error = step_error("VirtualAllocEx(stub)");
        release();
        return false;
    }
    auto release_stub = [&]() { VirtualFreeEx(process.get(), stub, 0, MEM_RELEASE); };

    ImportContext context;
    context.process = process.get();
    context.pid = pid;
    context.stub = stub;
    if (!pe::resolve_imports(image, imports, &resolve_in_target, &context, error)) {
        if (!context.error.empty()) error += " (" + context.error + ")";
        if (!context.trace.empty()) {
            std::string joined;
            for (const auto& line : context.trace) {
                if (!joined.empty()) joined += "; ";
                joined += line;
            }
            error += " [" + joined + "]";
        }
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
