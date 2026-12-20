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
    std::string map_error;  // why the last map_missing_module() returned 0
    std::string last_mapped;
    size_t thunk_next = 0x31000;  // self-module thunks live after the stub slots
};

constexpr size_t kImportStubOffset = 0x800;  // last-resort stubs live after the call stub
constexpr int kMaxMapDepth = 8;
// How deep the mapper follows a missing module's own imports with real PE
// mappings. Depth 0 = a DLL the core imports; depth 1 = a DLL that DLL
// imports (MSVCP140 -> VCRUNTIME140, winhttp -> schannel, bcrypt ->
// bcryptprimitives). Deeper imports (wintrust -> wldp -> sxs -> ...) pull in
// hundreds of loader-only system DLLs on some Windows builds (Windows Server
// 2025), overflow the target and make the map die with a bare access denied.
// Past this depth a missing import gets the no-op or STATUS_UNSUCCESSFUL
// stub; it is only reached on optional code paths (proxy discovery, policy
// checks) of helper DLLs. A module that is already loaded in the target still
// resolves to its real export at any depth.
constexpr int kRealMapDepth = 2;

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
    // Every stub has one of two behaviours (success no-op or STATUS_UNSUCCESSFUL).
    // Both live at fixed slots in the stub page and are written once, so the pool
    // can never fill: a large module tree (winhttp + bcrypt + dependencies) can
    // ask for tens of thousands of stubs without a limit.
    const bool noop = kind == 1;
    const std::string slot_key = noop ? "!slot!noop" : "!slot!fail";
    uint64_t address = 0;
    auto slot = ctx.stub_addresses.find(slot_key);
    if (slot != ctx.stub_addresses.end()) {
        address = slot->second;
    } else {
        uint8_t code[8] = {};
        if (noop) {
            code[0] = 0x31;  // xor eax, eax; ret -> STATUS_SUCCESS
            code[1] = 0xC0;
            code[2] = 0xC3;
        } else {
            code[0] = 0xB8;  // mov eax, 0xC0000001; ret -> STATUS_UNSUCCESSFUL
            code[1] = 0x01;
            code[2] = 0x00;
            code[3] = 0x00;
            code[4] = 0xC0;
            code[5] = 0xC3;
        }
        auto* at = static_cast<uint8_t*>(ctx.stub) + kImportStubOffset + (noop ? 8 : 0);
        SIZE_T written = 0;
        if (!WriteProcessMemory(ctx.process, at, code, sizeof(code), &written) ||
            written != sizeof(code)) {
            return 0;
        }
        FlushInstructionCache(ctx.process, at, sizeof(code));
        address = reinterpret_cast<uint64_t>(at);
        ctx.stub_addresses.emplace(slot_key, address);
    }
    ctx.stub_addresses.emplace(key, address);
    note_trace(ctx, module + "!stub",
               key + " -> " + (noop ? "no-op" : "fail closed") + " stub");
    return address;
}

HMODULE local_module(ImportContext& ctx, const std::string& module) {
    auto it = ctx.local_modules.find(module);
    if (it != ctx.local_modules.end()) return it->second;
    HMODULE local = LoadLibraryW(widen(module).c_str());
    if (!local) {
        // Not on the default search path: load the System32 copy by full path.
        wchar_t sysdir[MAX_PATH] = {};
        const UINT n = GetSystemDirectoryW(sysdir, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            const std::wstring full = std::wstring(sysdir) + L"\\" + widen(module);
            local = LoadLibraryW(full.c_str());
        }
    }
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
DWORD section_protection(uint32_t characteristics);

// GetModuleHandleExW thunk for a manually mapped module: a mapped DLL is not
// in the loader list, so GetModuleHandleExW(FROM_ADDRESS, self, &hmod) fails
// (bcrypt's DllMain refuses to init because of it). The thunk answers the
// FROM_ADDRESS / UNCHANGED_REFCOUNT forms with the mapped base and forwards
// every other call to the real kernelbase export.
uint64_t write_self_module_thunk(ImportContext& ctx, uint64_t self_base, uint64_t real_fn) {
    constexpr size_t kSize = 48;
    if (ctx.thunk_next + kSize > 0x40000) return 0;
    auto* at = static_cast<uint8_t*>(ctx.stub) + ctx.thunk_next;
    uint8_t code[kSize] = {};
    size_t n = 0;
    code[n++] = 0x4C; code[n++] = 0x8B; code[n++] = 0xC8;              // mov r9, r8
    code[n++] = 0xF7; code[n++] = 0xC1; code[n++] = 0x06; code[n++] = 0; code[n++] = 0; code[n++] = 0;  // test ecx, 6
    code[n++] = 0x74; code[n++] = 0x13;                               // jz passthrough (+19)
    code[n++] = 0x48; code[n++] = 0xB8;                               // mov rax, self_base
    for (int i = 0; i < 8; ++i) code[n++] = static_cast<uint8_t>((self_base >> (8 * i)) & 0xff);
    code[n++] = 0x49; code[n++] = 0x89; code[n++] = 0x00;             // mov [r8], rax
    code[n++] = 0xB8; code[n++] = 1; code[n++] = 0; code[n++] = 0; code[n++] = 0;  // mov eax, 1
    code[n++] = 0xC3;                                                 // ret
    code[n++] = 0x48; code[n++] = 0xB8;                               // mov rax, real_fn
    for (int i = 0; i < 8; ++i) code[n++] = static_cast<uint8_t>((real_fn >> (8 * i)) & 0xff);
    code[n++] = 0xFF; code[n++] = 0xE0;                               // jmp rax
    SIZE_T written = 0;
    if (!WriteProcessMemory(ctx.process, at, code, n, &written) || written != n) return 0;
    FlushInstructionCache(ctx.process, at, n);
    const uint64_t address = reinterpret_cast<uint64_t>(at);
    ctx.thunk_next += kSize;
    return address;
}

uint64_t map_missing_module(ImportContext& ctx, const std::string& module, int depth) {
    const std::string want = module_name_lower(module);
    if (!is_map_candidate(want)) {
        ctx.map_error = want + " is not a module that can be mapped from System32";
        return 0;
    }
    auto known = ctx.remote_bases.find(want);
    if (known != ctx.remote_bases.end()) return known->second;
    // A dependency can already be loaded in the target (for example the host
    // DLL of an API-set contract): use its real base, never a second copy.
    if (depth > 0) {
        if (const uint64_t present = remote_module_base(ctx.process, ctx.pid, want)) {
            ctx.remote_bases[want] = present;
            return present;
        }
    }
    if (depth > kMaxMapDepth) {
        ctx.map_error = want + ": import depth limit " + std::to_string(kMaxMapDepth) + " reached";
        return 0;
    }
    HMODULE local = local_module(ctx, want);
    if (!local) {
        ctx.map_error = want + ": cannot load the local copy from System32";
        return 0;
    }
    wchar_t file_path[MAX_PATH] = {};
    if (GetModuleFileNameW(local, file_path, MAX_PATH) == 0) {
        ctx.map_error = want + ": cannot read the local module path";
        return 0;
    }
    std::vector<uint8_t> file;
    std::string read_error = read_file(file_path, file);
    if (!read_error.empty()) {
        ctx.map_error = want + ": " + read_error;
        return 0;
    }
    pe::Image info;
    std::string error;
    if (!pe::parse(file.data(), file.size(), info, error)) {
        ctx.map_error = want + ": PE parse failed: " + error;
        return 0;
    }
    std::vector<uint8_t> image;
    if (!pe::layout(file.data(), file.size(), info, image, error)) {
        ctx.map_error = want + ": PE layout failed: " + error;
        return 0;
    }
    std::vector<pe::ImportRef> imports;
    if (!pe::collect_imports(image, info, imports, error)) {
        ctx.map_error = want + ": import directory failed: " + error;
        return 0;
    }
    std::vector<pe::ImportRef> delay_imports;
    if (!pe::collect_delay_imports(image, info, delay_imports, error)) {
        ctx.map_error = want + ": delay import directory failed: " + error;
        return 0;
    }
    imports.insert(imports.end(), delay_imports.begin(), delay_imports.end());
    const uint64_t preferred = info.image_base;
    SetLastError(0);
    // Allocate read/write first: the image is written before any page becomes
    // executable, the same order the core image uses. Writing straight into an
    // RWX page trips endpoint policies on locked-down machines (GitHub Windows
    // runners answer ERROR_ACCESS_DENIED to WriteProcessMemory there).
    void* base = VirtualAllocEx(ctx.process, reinterpret_cast<void*>(preferred), info.size_of_image,
                                MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD first_error = base ? 0 : GetLastError();
    if (!base) {
        SetLastError(0);
        base = VirtualAllocEx(ctx.process, nullptr, info.size_of_image, MEM_COMMIT | MEM_RESERVE,
                              PAGE_READWRITE);
        if (!base) {
            const DWORD anywhere_error = GetLastError();
            SetLastError(0);
            void* probe = VirtualAllocEx(ctx.process, nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            const DWORD probe_error = probe ? 0 : GetLastError();
            if (probe) VirtualFreeEx(ctx.process, probe, 0, MEM_RELEASE);
            DWORD alive_code = 0;
            const bool alive = GetExitCodeProcess(ctx.process, &alive_code) && alive_code == STILL_ACTIVE;
            ctx.map_error = want + ": VirtualAllocEx failed (preferred 0x" + hex64(preferred) +
                            " error " + std::to_string(first_error) + ", anywhere error " +
                            std::to_string(anywhere_error) + ", size 0x" + hex64(info.size_of_image) +
                            ", probe(RW 4K) error " + std::to_string(probe_error) +
                            ", target pid " + std::to_string(ctx.pid) + " alive=" + std::to_string(alive ? 1 : 0) +
                            " exit=0x" + hex64(alive_code) + " last=" + ctx.last_mapped + ")";
            return 0;
        }
    }
    const uint64_t remote_base = reinterpret_cast<uint64_t>(base);
    // Reserve the base before resolving imports so a circular import
    // (bcrypt -> bcryptprimitives) resolves against the mapped image.
    ctx.remote_bases[want] = remote_base;
    auto fail = [&](const std::string& why) -> uint64_t {
        ctx.remote_bases.erase(want);
        ctx.map_error = want + ": " + why;
        VirtualFreeEx(ctx.process, base, 0, MEM_RELEASE);
        return 0;
    };
    int relocated = 0;
    if (!pe::relocate(image, info, remote_base, relocated, error)) {
        return fail("relocate failed: " + error);
    }
    struct ChildResolver {
        ImportContext* ctx = nullptr;
        int depth = 0;
        uint64_t self_base = 0;
    } child{&ctx, depth, remote_base};
    const auto resolver = [](void* raw, const std::string& mod, const std::string& name,
                             bool by_ord, uint16_t ord) -> uint64_t {
        ChildResolver* self = static_cast<ChildResolver*>(raw);
        ImportContext* ctx = self->ctx;
        // System DLLs call LdrDisableThreadCalloutsForDll(hinstDLL) in DllMain
        // and refuse to load when the module is not in the loader list. For a
        // manually mapped module the call is a no-op that must succeed.
        if (!by_ord && name == "LdrDisableThreadCalloutsForDll") {
            return write_import_stub(*ctx, "ntdll.dll", name, 1);
        }
        if (!by_ord && name == "GetModuleHandleExW") {
            std::string saved = ctx->map_error;
            const uint64_t real = remote_export(*ctx, mod, name, false, 0, self->depth + 1);
            ctx->map_error = saved;
            if (real != 0) {
                const uint64_t thunk = write_self_module_thunk(*ctx, self->self_base, real);
                if (thunk != 0) return thunk;
            }
        }
        std::string saved_map_error = ctx->map_error;
        ctx->map_error.clear();
        uint64_t address = remote_export(*ctx, mod, name, by_ord, ord, self->depth + 1);
        if (address != 0) {
            ctx->map_error = saved_map_error;
            return address;
        }
        // remote_export already maps a missing owner module; try one explicit
        // map for the requested module too (forwarder chain).
        if (self->depth + 2 <= kRealMapDepth && map_missing_module(*ctx, mod, self->depth + 2) != 0) {
            address = remote_export(*ctx, mod, name, by_ord, ord, self->depth + 3);
            if (address != 0) {
                ctx->map_error = saved_map_error;
                return address;
            }
        }
        // Keep the reason the child could not be resolved so the map error
        // names the real cause instead of only the outer import.
        const std::string why = ctx->map_error;
        ctx->map_error = why.empty() ? saved_map_error : why;
        if (by_ord) {
            // An ordinal of a module past the real-map depth (or one that
            // cannot be loaded locally): fail-closed stub instead of aborting
            // the whole map for an optional helper DLL.
            if (self->depth + 1 <= kRealMapDepth) return 0;
            const std::string ord_key = "#" + std::to_string(ord);
            return write_import_stub(*ctx, mod, ord_key, 2);
        }
        // ProcessPrng is the OS random source VCRUNTIME/MSVCP call for
        // security cookies and std::thread state. A fail-closed stub there
        // stops the core's worker thread before it opens its pipe (seen on
        // Windows Server 2025 CI). Forward it to the real SystemFunction036
        // (RtlGenRandom) in the target's advapi32 instead:
        // BOOL ProcessPrng(BYTE*, SIZE_T) and BOOLEAN SystemFunction036(PVOID, ULONG)
        // share the first two arguments and both return success as non-zero.
        if (!by_ord && (name == "ProcessPrng" || name == "ProcessPrng2")) {
            std::string saved = ctx->map_error;
            const uint64_t prng = remote_export(*ctx, "advapi32.dll", "SystemFunction036", false, 0,
                                                self->depth + 1);
            ctx->map_error = saved;
            if (prng != 0) {
                note_trace(*ctx, mod + "!stub", mod + "!" + name +
                                               " -> advapi32.dll!SystemFunction036 (real RNG fallback)");
                return prng;
            }
        }
        return write_import_stub(*ctx, mod, name, generic_stub_kind(name));
    };
    std::string saved_map_error = ctx.map_error;
    if (!pe::resolve_imports(image, imports, resolver, &child, error)) {
        const std::string why = ctx.map_error;
        ctx.map_error = saved_map_error;
        return fail(error + (why.empty() ? "" : " (" + why + ")"));
    }
    ctx.map_error = saved_map_error;
    // Write the image in 64 KB chunks with a short retry: a security product
    // scanning a freshly written system DLL can refuse one write with
    // ERROR_ACCESS_DENIED (5) and accept the next one a moment later.
    {
        SIZE_T done = 0;
        DWORD write_error = 0;
        const SIZE_T total = image.size();
        while (done < total) {
            const SIZE_T chunk = (total - done) > 0x10000 ? 0x10000 : (total - done);
            bool ok = false;
            for (int attempt = 0; attempt < 6 && !ok; ++attempt) {
                SIZE_T written = 0;
                SetLastError(0);
                ok = WriteProcessMemory(ctx.process,
                                        static_cast<uint8_t*>(base) + done,
                                        image.data() + done, chunk, &written) &&
                     written == chunk;
                if (!ok) {
                    write_error = GetLastError();
                    Sleep(40 * (attempt + 1));
                }
            }
            if (!ok) {
                DWORD code = 0;
                GetExitCodeProcess(ctx.process, &code);
                const std::string why = "WriteProcessMemory failed (GetLastError=" +
                                        std::to_string(write_error) + ", offset 0x" +
                                        hex64(done) + " of 0x" + hex64(total) + ", base 0x" +
                                        hex64(remote_base) + ", target pid " +
                                        std::to_string(ctx.pid) + ", exit 0x" + hex64(code) + ")";
                return fail(why);
            }
            done += chunk;
        }
    }
    FlushInstructionCache(ctx.process, base, image.size());
    // Now give every section the protection its characteristics ask for.
    for (const auto& sec : info.sections) {
        const uint32_t extent = sec.virtual_size > 0 ? sec.virtual_size : sec.raw_size;
        if (extent == 0) continue;
        DWORD previous = 0;
        if (!VirtualProtectEx(ctx.process, static_cast<uint8_t*>(base) + sec.virtual_address,
                              extent, section_protection(sec.characteristics), &previous)) {
            return fail("VirtualProtectEx(section) failed (GetLastError=" +
                        std::to_string(GetLastError()) + ")");
        }
    }
    // Run DllMain(base, DLL_PROCESS_ATTACH, nullptr) the same way the main
    // image is started. A DLL whose DllMain refuses is not usable.
    // Only the modules the core talks to directly (depth 0: ucrtbase,
    // msvcp140, vcruntime140, winhttp, bcrypt) and their CRT/CNG family run
    // DllMain. Deeper dependencies of winhttp (dnsapi, nsi, ws2_32,
    // usermgrcli, ...) are mapped for their exports only: several loader-only
    // system DLLs terminate the whole process from DllMain when they are not
    // in the loader list, and a plain HTTP request never reaches them.
    const bool crt_family = want.rfind("msvcp140", 0) == 0 || want.rfind("vcruntime140", 0) == 0 ||
                            want == "ucrtbase.dll" || want == "msvcrt.dll" ||
                            want == "concrt140.dll" || want == "vccorlib140.dll" ||
                            want == "bcryptprimitives.dll" || want == "bcrypt.dll" ||
                            want == "winhttp.dll";
    static const char* const kNoEntry[] = {
        "combase.dll", "ole32.dll", "oleaut32.dll", "shlwapi.dll", "shcore.dll",
        "shell32.dll", "user32.dll", "gdi32.dll", "win32u.dll", "uxtheme.dll",
        "imm32.dll", "msctf.dll", "dwmapi.dll",
    };
    bool desktop_host = false;
    for (const char* entry : kNoEntry) desktop_host = desktop_host || want == entry;
    // The CRT/CNG family (ucrtbase, vcruntime140, msvcp140, bcryptprimitives,
    // winhttp) needs its DllMain so the core's calls work (ProcessPrng, the
    // CRT state). The legacy msvcrt.dll is the exception: mapped as a child of
    // winhttp's tree outside the loader list its DllMain crashes the target
    // with 0xC0000005 on Windows Server 2025 (CI showed exit 0xc0000005 right
    // while winhttp was mapped). It is only pulled in for _amsg_exit and
    // friends on failure paths, so it is mapped for its exports only.
    const bool crt_entry = crt_family && !(depth > 0 && want == "msvcrt.dll");
    const bool run_entry = info.entry_rva != 0 && (crt_entry || (depth == 0 && !desktop_host));
    if (run_entry) {
        DWORD exit_code = 0;
        std::string call_error;
        if (!remote_call(ctx.process, ctx.stub, remote_base + info.entry_rva, remote_base, 1, 0,
                         nullptr, &exit_code, call_error)) {
            return fail("DllMain call failed: " + call_error);
        }
        if (exit_code != 1) {
            return fail("DllMain returned " + std::to_string(exit_code) + " (refused)");
        }
    }
    // A mapped DllMain can start a worker thread that crashes a moment later:
    // give it a beat and fail with the module name instead of letting the next
    // allocation fail with a bare access denied.
    ctx.last_mapped = want;
    for (int beat = 0; beat < 4; ++beat) {
        if (WaitForSingleObject(ctx.process, 15) == WAIT_OBJECT_0) {
            DWORD exit_code = 0;
            GetExitCodeProcess(ctx.process, &exit_code);
            ctx.last_mapped = want;
            return fail("the target process exited after mapping " + want + " (exit code " +
                        std::to_string(exit_code) + ")");
        }
    }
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
    if (remote_base == 0 && depth <= kRealMapDepth && is_map_candidate(owner_name)) {
        const std::string saved = ctx.map_error;
        remote_base = map_missing_module(ctx, owner_name, depth);
        if (remote_base == 0) ctx.map_error = saved.empty() ? ctx.map_error : saved;
    }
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
    if (module.rfind("api-ms-win-", 0) == 0 || module.rfind("ext-ms-win-", 0) == 0) {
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

    // 2. Module absent from the target (MSVCP140, VCRUNTIME140, ucrtbase,
    // winhttp, bcrypt, ...): map its PE from System32 into the target and
    // resolve the export by RVA. Hyperion refuses LdrLoadDll for these, so
    // the target is never asked to load them and no fail-closed stub is used
    // for any import the core actually needs.
    if (!is_map_candidate(module)) {
        ctx->error = "cannot resolve " + module + "!" + name +
                     " (the module is not loaded in the target and cannot be mapped from System32)";
        return 0;
    }
    if (!local) local = local_module(*ctx, module);
    if (!local) {
        ctx->error = "cannot resolve " + module + "!" + name +
                     " (the module is not loaded in the target and has no local copy on disk)";
        return 0;
    }
    ctx->map_error.clear();
    const uint64_t mapped = map_missing_module(*ctx, module, 0);
    if (mapped == 0) {
        ctx->error = "cannot resolve " + module + "!" + name + " (map " + module +
                     " from System32 failed: " +
                     (ctx->map_error.empty() ? std::string("unknown reason") : ctx->map_error) + ")";
        return 0;
    }
    const uint64_t resolved = remote_export(*ctx, module, name, by_ordinal, ordinal, 1);
    if (resolved == 0) {
        ctx->error = "cannot resolve " + module + "!" + name + " (not exported by the mapped " +
                     module + " at base 0x" + hex64(mapped) + ")";
        return 0;
    }
    return resolved;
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

// Any DLL that exists in System32 can be mapped into the target as a real PE
// (imports, relocations, DllMain) except the desktop/UI stacks and the core
// loader modules: those either are always loaded in a game process or attach
// to the window station in DllMain. The old fixed allow-list missed the C++
// runtime (MSVCP140, VCRUNTIME140, ucrtbase) that Roblox does not load.
bool is_map_candidate(const std::string& module) {
    const std::string name = module_name_lower(module);
    if (name.size() < 5 || name.find(".dll") == std::string::npos) return false;
    if (name.rfind("api-ms-win-", 0) == 0 || name.rfind("ext-ms-win-", 0) == 0) return false;
    static const char* const kDenied[] = {
        "kernel32.dll", "kernelbase.dll", "ntdll.dll",
        "dwmapi.dll", "uxtheme.dll", "imm32.dll", "msctf.dll", "dxgi.dll",
        "d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll", "d3dcompiler_47.dll",
        "opengl32.dll", "vulkan-1.dll", "kernel.appcore.dll", "windows.storage.dll",
        "wintypes.dll", "coremessaging.dll", "rtworkq.dll", "mfplat.dll", "winmm.dll",
        "dsound.dll", "xinput1_4.dll", "setupapi.dll", "cfgmgr32.dll", "hid.dll",
        "inputhost.dll", "textinputframework.dll", "msctfime.ime", "oleacc.dll",
        // State repository / WMI / WPAD stacks: their DllMain terminates the
        // process with STATUS_UNSUCCESSFUL when mapped outside the loader.
        // WinHTTP imports them for proxy auto-discovery only, not for a plain
        // request, so a child stub is enough there.
        "windows.staterepositorycore.dll", "windows.staterepository.dll",
        "windows.staterepositoryclient.dll", "winsqlite3.dll", "wmiclnt.dll",
        "wmiutils.dll", "dhcpcsvc.dll", "dhcpcsvc6.dll", "wcmsvc.dll",
    };
    for (const char* entry : kDenied) {
        if (name == entry) return false;
    }
    wchar_t sysdir[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    const std::wstring full = std::wstring(sysdir) + L"\\" + std::wstring(name.begin(), name.end());
    return GetFileAttributesW(full.c_str()) != INVALID_FILE_ATTRIBUTES;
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
    if (name.rfind("api-ms-win-", 0) != 0 && name.rfind("ext-ms-win-", 0) != 0) return std::string();
    // The local loader knows the exact host file of every contract on this
    // Windows build (shcore, shlwapi, ucrtbase, sechost, ...), so ask it
    // first: the contract name itself is never loaded in the target.
    HMODULE probe = LoadLibraryExW(widen(name).c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (probe) {
        wchar_t probe_path[MAX_PATH] = {};
        if (GetModuleFileNameW(probe, probe_path, MAX_PATH) > 0) {
            const std::string host = module_name_lower(narrow_lower(probe_path));
            if (!host.empty()) return host;
        }
    }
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

    void* stub = VirtualAllocEx(process.get(), nullptr, 0x40000, MEM_COMMIT | MEM_RESERVE,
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
    if (dll_main_result != 1) {
        char code[32] = {};
        std::snprintf(code, sizeof(code), "0x%08lx", static_cast<unsigned long>(dll_main_result));
        error = std::string("manual map: DllMain failed (exit code ") + code +
                (dll_main_result == 0 ? ", returned FALSE" : ", exception or crash") + ")";
        release_stub();
        release();
        return false;
    }
    // The stub/thunk page stays allocated in the target on purpose: mapped
    // system DLLs keep pointers to no-op helpers and self-module thunks there.
    if (mapped_base_out) *mapped_base_out = mapped_base;
    return true;
}

}  // namespace cae::inject
