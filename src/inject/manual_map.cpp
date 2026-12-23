#include "inject/manual_map.hpp"

#include "inject/hyperion_guard.hpp"
#include "inject/inject.hpp"
#include "inject/pe_map.hpp"

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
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
    void reset(HANDLE handle) {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = handle;
    }
    HANDLE release() {
        HANDLE out = value;
        value = nullptr;
        return out;
    }
    HANDLE get() const { return value; }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

std::string step_error(const char* step) {
    return std::string(step) + " failed (GetLastError=" + std::to_string(GetLastError()) + ")";
}

// 0.109.0: executable regions of the mapped image(s) in the target. Hyperion
// turns non-whitelisted executable pages NO_ACCESS asynchronously, so every
// guarded call re-arms them before it runs.
struct MappedRegion {
    uint64_t base = 0;
    uint64_t size = 0;
    DWORD protect = 0;
};
std::vector<MappedRegion> g_mapped_regions;

void remember_mapped_region(uint64_t base, uint64_t size, DWORD protect) {
    if (base == 0 || size == 0) return;
    g_mapped_regions.push_back({base, size, protect});
}

void rearm_mapped_regions(HANDLE process) {
    for (const MappedRegion& region : g_mapped_regions) {
        DWORD previous = 0;
        VirtualProtectEx(process, reinterpret_cast<void*>(static_cast<uintptr_t>(region.base)),
                         static_cast<SIZE_T>(region.size), region.protect, &previous);
    }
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

// ---------------------------------------------------------------------------
// 1.53: Hyperion thread-start guard fallback.
//
// Roblox (Hyperion) kills any remote thread whose start address lives in
// private memory: CreateRemoteThread's thread exits immediately with
// 0xC000071C and the mapped core never runs. Teardowns of current Hyperion
// builds (thorioum.net/blog/robloxmmap, thorioum.net/blog/robloxhyp1) show
// the passable road: run the call on a hijacked thread of the game's own
// main module. The stub saves every register, the flags and xmm0-5, calls
// the target, stores the result and a done flag, restores everything and
// jumps back to the exact RIP the thread was parked on.

constexpr DWORD kHyperionThreadKill = 0xC000071C; // STATUS_INVALID_THREAD

// Suspend/resume storms are exactly what a game guard punishes: every
// hijacked call suspends a game thread. Imports resolve locally in the
// common case, so a normal inject spends only a handful of hijacks (TLS
// callbacks, DllMain, the odd missing-module thunk); the budget below keeps
// a pathological fan-out from hammering the target. When it runs out the
// inject fails with the reason instead of crashing the game.
std::atomic<int> g_hijack_budget{64};

// The emitter records the RIP-relative displacement fields and the trailing
// data slots as it goes: hand-computed offsets are how injectors brick games.
struct HijackStub {
    std::vector<uint8_t> code;
    size_t data_orig = 0;
    size_t data_result = 0;
    size_t data_done = 0;
    size_t data_rsp = 0;
};

HijackStub hijack_stub(uint64_t fn, uint64_t a, uint64_t b, uint64_t c) {
    HijackStub s;
    std::vector<uint8_t>& code = s.code;
    auto push8 = [&code](uint64_t v) {
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
    };
    auto emit = [&code](std::initializer_list<uint8_t> bytes) {
        code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x9C});                                     // pushfq
    emit({0x50, 0x51, 0x52, 0x53, 0x55, 0x56, 0x57}); // push rax,rcx,rdx,rbx,rbp,rsi,rdi
    for (int op : {0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57})
        emit({0x41, static_cast<uint8_t>(op)});       // push r8..r15
    emit({0x48, 0x83, 0xEC, 0x60});                   // sub rsp, 0x60
    emit({0xF3, 0x0F, 0x11, 0x04, 0x24});             // movdqu [rsp], xmm0
    emit({0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x10});       // xmm1
    emit({0xF3, 0x0F, 0x11, 0x54, 0x24, 0x20});       // xmm2
    emit({0xF3, 0x0F, 0x11, 0x5C, 0x24, 0x30});       // xmm3
    emit({0xF3, 0x0F, 0x11, 0x64, 0x24, 0x40});       // xmm4
    emit({0xF3, 0x0F, 0x11, 0x6C, 0x24, 0x50});       // xmm5
    // A thread suspended mid-function can have any RSP alignment; the Win64
    // ABI needs RSP 16-byte aligned before `call` or DllMain/CRT code faults
    // on movaps. Remember the save area, align down, and restore before the
    // epilogue.
    const size_t off_rsp_save_rel = code.size() + 3;
    emit({0x48, 0x89, 0x25}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0); // mov [rip+rel], rsp
    emit({0x48, 0x83, 0xE4, 0xF0});                   // and rsp, -16
    emit({0x48, 0x83, 0xEC, 0x20});                   // sub rsp, 0x20 (Win64 shadow space)
    emit({0x48, 0xB8}); push8(fn);                    // mov rax, fn
    emit({0x48, 0xB9}); push8(a);                     // mov rcx, a
    emit({0x48, 0xBA}); push8(b);                     // mov rdx, b
    emit({0x49, 0xB8}); push8(c);                     // mov r8, c
    emit({0xFF, 0xD0});                               // call rax
    const size_t off_result_rel = code.size() + 3;
    emit({0x48, 0x89, 0x05}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0); // mov [rip+rel], rax
    const size_t off_done_rel = code.size() + 2;
    emit({0xC7, 0x05}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0);       // mov dword [rip+rel], 1
    emit({0x01, 0x00, 0x00, 0x00});
    const size_t off_rsp_load_rel = code.size() + 3;
    emit({0x48, 0x8B, 0x25}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0); // mov rsp, [rip+rel]
    emit({0xF3, 0x0F, 0x10, 0x04, 0x24});             // movdqu xmm0, [rsp]
    emit({0xF3, 0x0F, 0x10, 0x4C, 0x24, 0x10});       // xmm1
    emit({0xF3, 0x0F, 0x10, 0x54, 0x24, 0x20});       // xmm2
    emit({0xF3, 0x0F, 0x10, 0x5C, 0x24, 0x30});       // xmm3
    emit({0xF3, 0x0F, 0x10, 0x64, 0x24, 0x40});       // xmm4
    emit({0xF3, 0x0F, 0x10, 0x6C, 0x24, 0x50});       // xmm5
    emit({0x48, 0x83, 0xC4, 0x60});                   // add rsp, 0x60
    for (int op : {0x5F, 0x5E, 0x5D, 0x5C, 0x5B, 0x5A, 0x59, 0x58})
        emit({0x41, static_cast<uint8_t>(op)});       // pop r15..r8
    emit({0x5F, 0x5E, 0x5D, 0x5B, 0x5A, 0x59, 0x58}); // pop rdi,rsi,rbp,rbx,rdx,rcx,rax
    emit({0x9D});                                     // popfq
    const size_t off_orig_rel = code.size() + 2;
    emit({0xFF, 0x25}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0); // jmp [rip+rel]
    s.data_orig = code.size();
    for (int i = 0; i < 8; ++i) code.push_back(0);    // orig rip
    s.data_result = code.size();
    for (int i = 0; i < 8; ++i) code.push_back(0);    // result
    s.data_done = code.size();
    for (int i = 0; i < 4; ++i) code.push_back(0);    // done
    while ((code.size() & 7u) != 0) code.push_back(0);
    s.data_rsp = code.size();
    for (int i = 0; i < 8; ++i) code.push_back(0);    // saved rsp

    // Patch the RIP-relative displacements.
    // `extra` counts bytes after the rel32 field before the next instruction
    // (4 for `mov dword [rip+rel], imm32`; 0 for instructions without an immediate).
    auto rel32 = [&](size_t at, size_t data_off, size_t extra = 0) {
        const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(data_off) - static_cast<int64_t>(at + 4 + extra));
        for (int i = 0; i < 4; ++i)
            code[at + i] = static_cast<uint8_t>((rel >> (8 * i)) & 0xff);
    };
    rel32(off_result_rel, s.data_result);
    rel32(off_done_rel, s.data_done, 4);  // C7 05 rel32 imm32: RIP is past the immediate
    rel32(off_orig_rel, s.data_orig);
    rel32(off_rsp_save_rel, s.data_rsp);
    rel32(off_rsp_load_rel, s.data_rsp);
    return s;
}

// ---------------------------------------------------------------------------
// 0.109.0: thread pool callback path (PoolParty variant 7, remote TP_DIRECT).
//
// Hyperion kills every new thread that starts in private memory with
// 0xC000071C, and the hijack path has to catch a game thread parked in the
// main executable (15 s poll, fails in menus and loading screens). A thread
// pool worker is already running inside the game and its start address is in
// ntdll, so the guard has nothing to kill: post a TP_DIRECT packet to the
// pool's completion port and the worker calls our stub with the packet as
// its argument. Sources: SafeBreach PoolParty variant 7 (TP_DIRECT
// insertion), Maldev TpDirectCallbackHijack, zypherion.tech/blogs/isaeva
// (uses the same variant on Roblox).
//
// TP_DIRECT (x64, 0x48 bytes): Task 0x00..0x1f, Lock 0x20, list 0x28..0x37,
// Callback 0x38, NumaNode 0x40, IdealProcessor 0x44. Everything is zero
// except Callback.
// WORKER_FACTORY_BASIC_INFORMATION (x64, 120 bytes): TotalWorkerCount 0x34,
// StartRoutine 0x48, StartParameter 0x50. StartParameter is FULL_TP_POOL and
// its CompletionPort handle is at 0x40.

constexpr size_t kPoolStubOffset = 0x1000;
constexpr size_t kPoolDirectOffset = 0x2000;
constexpr size_t kTpDirectSize = 0x48;
constexpr size_t kTpDirectCallbackOffset = 0x38;
constexpr size_t kFullTpPoolCompletionPortOffset = 0x40;
constexpr size_t kWorkerFactoryBasicInformationSize = 120;
constexpr size_t kWorkerFactoryTotalWorkerCountOffset = 0x34;
constexpr size_t kWorkerFactoryStartParameterOffset = 0x50;
constexpr ULONG kProcessHandleInformation = 51;
constexpr ULONG kObjectTypeInformation = 2;
constexpr ULONG kWorkerFactoryBasicInformation = 7;
constexpr DWORD kIoCompletionAllAccess = 0x1F0003;

struct PoolStub {
    std::vector<uint8_t> code;
    size_t data_result = 0;
    size_t data_done = 0;
};

// The worker calls Callback(TP_DIRECT*) like a normal function: RSP is 8 mod
// 16 at entry, so sub rsp, 0x28 gives the callee its shadow space and keeps
// the call aligned. The stub stores the 64-bit result and a done flag, then
// returns to the worker loop (no registers to save: the ABI already lets the
// caller clobber rax, rcx, rdx, r8-r11).
PoolStub pool_stub(uint64_t fn, uint64_t a, uint64_t b, uint64_t c) {
    PoolStub s;
    std::vector<uint8_t>& code = s.code;
    auto push8 = [&code](uint64_t v) {
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
    };
    auto emit = [&code](std::initializer_list<uint8_t> bytes) {
        code.insert(code.end(), bytes.begin(), bytes.end());
    };
    emit({0x48, 0x83, 0xEC, 0x28});  // sub rsp, 0x28
    emit({0x48, 0xB9}); push8(a);    // mov rcx, a
    emit({0x48, 0xBA}); push8(b);    // mov rdx, b
    emit({0x49, 0xB8}); push8(c);    // mov r8, c
    emit({0x48, 0xB8}); push8(fn);   // mov rax, fn
    emit({0xFF, 0xD0});              // call rax
    const size_t off_result_rel = code.size() + 3;
    emit({0x48, 0x89, 0x05}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0); // mov [rip+rel], rax
    const size_t off_done_rel = code.size() + 2;
    emit({0xC7, 0x05}); code.push_back(0); code.push_back(0); code.push_back(0); code.push_back(0);       // mov dword [rip+rel], 1
    emit({0x01, 0x00, 0x00, 0x00});
    emit({0x48, 0x83, 0xC4, 0x28});  // add rsp, 0x28
    emit({0xC3});                    // ret
    s.data_result = code.size();
    for (int i = 0; i < 8; ++i) code.push_back(0);
    s.data_done = code.size();
    for (int i = 0; i < 4; ++i) code.push_back(0);
    auto rel32 = [&](size_t at, size_t data_off, size_t extra = 0) {
        const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(data_off) -
                                                 static_cast<int64_t>(at + 4 + extra));
        for (int i = 0; i < 4; ++i) code[at + i] = static_cast<uint8_t>((rel >> (8 * i)) & 0xff);
    };
    rel32(off_result_rel, s.data_result);
    rel32(off_done_rel, s.data_done, 4);
    return s;
}

// ---------------------------------------------------------------------------
// 0.88.0: Hyperion-aware thread hijack.
//
// Sources for this policy (docs/research/round-0.88.0.md):
//  - blog.nestra.tech "Reverse Engineering Hyperion: Selective Thread Spawning"
//    (Atrexus, 2025-04-08): Hyperion hooks NtCreateThread/NtCreateThreadEx and
//    runs an instrumentation callback in LdrInitializeThunk that looks every
//    new thread up in its own thread map and validates the start address;
//    unknown threads are terminated with 0xC000071C STATUS_INVALID_THREAD.
//  - unknowncheats.me thread 753379 (May 2026): CreateRemoteThread on manually
//    mapped code returns 0xC000071C every time; the working path is manual map
//    + thread hijack, and only threads whose suspended RIP is inside the
//    game's own executable are safe. Most of the ~150 threads sit in ntdll and
//    are skipped, and a single sample can miss while the game is in a menu,
//    so the injector polls for a few seconds instead.
//  - thorioum.net/blog/robloxmmap (Charon): hijack a game thread, never an
//    ntdll wait stub.

bool lower_has(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

// Modules whose RIP means "waiting in a system, syscall or CRT stub": hijacking
// one of those throws away the thread's wait state and strands the caller.
bool system_thread_module(const std::string& name) {
    static const char* const kSystemModules[] = {
        "ntdll.dll", "win32u.dll", "kernel32.dll", "kernelbase.dll", "wow64.dll",
        "wow64win.dll", "wow64cpu.dll", "combase.dll", "rpcrt4.dll", "sechost.dll",
        "ucrtbase.dll", "msvcrt.dll", "vcruntime140.dll", "vcruntime140_1.dll",
        "user32.dll", "gdi32.dll", "advapi32.dll", "ole32.dll", "oleaut32.dll",
        "imm32.dll", "msctf.dll", "d3d11.dll", "dxgi.dll", "d3d9.dll", "opengl32.dll",
        "vulkan-1.dll", "winhttp.dll", "ws2_32.dll",
    };
    for (const char* entry : kSystemModules) {
        if (name == entry) return true;
    }
    return false;
}

bool engine_module_name(const std::string& name) {
    return name == "robloxplayerbeta.dll" || name == "robloxplayerbeta.exe" ||
           name == "robloxplayer.exe" || lower_has(name, "roblox") ||
           lower_has(name, "hyperion") || lower_has(name, "byfron");
}

// Loaded modules of the target in EnumProcessModulesEx order (index 0 = main
// executable, lowercased base names). Returns false when the list is unreadable.
bool list_target_modules(HANDLE process, std::vector<TargetModuleInfo>& out) {
    out.clear();
    HMODULE modules[1024] = {};
    DWORD needed = 0;
    if (!EnumProcessModulesEx(process, modules, sizeof(modules), &needed, LIST_MODULES_ALL))
        return false;
    const size_t count = std::min<size_t>(needed / sizeof(HMODULE), 1024);
    if (count == 0) return false;
    for (size_t i = 0; i < count; ++i) {
        MODULEINFO info{};
        if (!GetModuleInformation(process, modules[i], &info, sizeof(info))) {
            if (i == 0) return false;
            continue;
        }
        wchar_t base_name[MAX_PATH] = {};
        const DWORD length = GetModuleBaseNameW(process, modules[i], base_name, MAX_PATH);
        TargetModuleInfo item;
        for (DWORD k = 0; k < length && k < 260; ++k) {
            const wchar_t ch = base_name[k];
            item.name.push_back(ch < 0x80
                                    ? static_cast<char>(std::tolower(static_cast<unsigned char>(ch)))
                                    : '?');
        }
        item.base = reinterpret_cast<uint64_t>(info.lpBaseOfDll);
        item.size = static_cast<uint64_t>(info.SizeOfImage);
        if (item.base == 0 || item.size == 0) {
            if (i == 0) return false;
            continue;
        }
        out.push_back(item);
    }
    return !out.empty();
}

// True for RobloxPlayerBeta.exe / RobloxPlayer.exe: Hyperion is loaded and a
// remote thread that starts in private memory is always killed with 0xC000071C.
// CAESIUM_HIJACK_ONLY=1 forces the same hijack-only path for any target (used by
// the protected-target test and available as a manual override).
bool is_protected_target(HANDLE process) {
    {
        char value[8] = {};
        const DWORD n = GetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", value, sizeof(value));
        if (n > 0 && value[0] == '1') return true;
    }
    HMODULE first = nullptr;
    DWORD needed = 0;
    if (!EnumProcessModulesEx(process, &first, sizeof(first), &needed, LIST_MODULES_ALL) || !first)
        return false;
    wchar_t base_name[MAX_PATH] = {};
    const DWORD length = GetModuleBaseNameW(process, first, base_name, MAX_PATH);
    std::string name;
    for (DWORD k = 0; k < length && k < 260; ++k) {
        const wchar_t ch = base_name[k];
        name.push_back(ch < 0x80 ? static_cast<char>(std::tolower(static_cast<unsigned char>(ch)))
                                 : '?');
    }
    return name == "robloxplayerbeta.exe" || name == "robloxplayer.exe";
}

// Runs fn(a, b, c) on a hijacked game thread of the target. Polls for up to
// kHijackDefaultWaitMs (CAESIUM_HIJACK_WAIT_MS overrides it) because at any
// instant most game threads sit in ntdll waits; a single sample fails
// whenever the game is in a menu or loading screen, and a 5 s window is
// short for a client that is still loading. The first 500 ms poll every
// 10 ms so a short main-module window is not missed between samples.
constexpr uint64_t kHijackDefaultWaitMs = 15000;
constexpr uint64_t kHijackMinWaitMs = 1000;
constexpr uint64_t kHijackMaxWaitMs = 60000;
constexpr DWORD kHijackPollMs = 40;
constexpr DWORD kHijackFastPollMs = 10;

// The hijacked thread is still inside a call after the wait window.
// Keep the watcher threads paused until the stub's done flag is set or the
// thread exits. Then resume them. If we resume early, the guard can
// re-protect the stub page under the returning thread. The process and
// thread handles are duplicated because manual_inject closes its own
// handles on the way out.
void watch_in_flight_call(HANDLE process, HANDLE thread, SuspendedThreads watchers,
                          uintptr_t data_done) {
    HANDLE process_copy = nullptr;
    HANDLE thread_copy = nullptr;
    const bool duplicated =
        DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(), &process_copy, 0, FALSE,
                        DUPLICATE_SAME_ACCESS) &&
        DuplicateHandle(GetCurrentProcess(), thread, GetCurrentProcess(), &thread_copy, 0, FALSE,
                        DUPLICATE_SAME_ACCESS);
    CloseHandle(thread);
    if (!duplicated) {
        if (process_copy) CloseHandle(process_copy);
        if (thread_copy) CloseHandle(thread_copy);
        resume_watcher_threads(watchers);
        return;
    }
    std::thread([process_copy, thread_copy, watchers = std::move(watchers), data_done]() mutable {
        const uint64_t deadline = GetTickCount64() + 120000;
        while (GetTickCount64() < deadline) {
            if (WaitForSingleObject(thread_copy, 0) == WAIT_OBJECT_0) break;
            DWORD done = 0;
            SIZE_T got = 0;
            if (ReadProcessMemory(process_copy, reinterpret_cast<void*>(data_done), &done,
                                  sizeof(done), &got) &&
                got == sizeof(done) && done == 1) {
                break;
            }
            Sleep(20);
        }
        resume_watcher_threads(watchers);
        CloseHandle(thread_copy);
        CloseHandle(process_copy);
    }).detach();
}

bool hijacked_call(HANDLE process, void* stub_memory, uint64_t fn, uint64_t a,
                   uint64_t b, uint64_t c, uint64_t* result, std::string& error,
                   bool* call_in_flight = nullptr) {
    if (call_in_flight) *call_in_flight = false;
    if (g_hijack_budget.fetch_sub(1) <= 0) {
        error = "hijack: budget spent (too many guarded calls for one inject)";
        return false;
    }
    std::vector<TargetModuleInfo> modules;
    if (!list_target_modules(process, modules)) {
        error = "hijack: cannot read the target's module list";
        return false;
    }
    // 0.96.0: the watcher re-protects non-whitelisted executable pages
    // asynchronously; a stub page flipped to NO_ACCESS between the
    // VirtualProtectEx re-arm and the hijacked RIP is exactly the
    // "the call never finished" failure. Pause the watchers for the whole
    // hijack window and resume them on every way out. Nested with the
    // strategy-level pause is fine: Suspend/Resume are counted pairs.
    const DWORD pid = GetProcessId(process);
    SuspendedThreads watchers;
    if (pid != GetCurrentProcessId()) watchers = suspend_watcher_threads(pid);
    const HijackStub stub = hijack_stub(fn, a, b, c);
    const std::vector<uint8_t>& code = stub.code;
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, stub_memory, code.data(), code.size(), &written) ||
        written != code.size()) {
        error = step_error("hijack: WriteProcessMemory(stub)");
        resume_watcher_threads(watchers);
        return false;
    }
    FlushInstructionCache(process, stub_memory, code.size());

    // Hyperion turns non-whitelisted private executable pages NO_ACCESS
    // asynchronously; re-arm the stub page before every hijacked call. If the
    // protect call fails the page was kernel-locked and the call will fault
    // with a precise reason instead of silently corrupting the target.
    DWORD stub_prev = 0;
    VirtualProtectEx(process, stub_memory, code.size(), PAGE_EXECUTE_READWRITE, &stub_prev);
    rearm_mapped_regions(process);

    const uintptr_t stub_addr = reinterpret_cast<uintptr_t>(stub_memory);
    const uintptr_t data_orig = stub_addr + stub.data_orig;
    const uintptr_t data_done = stub_addr + stub.data_done;
    const uintptr_t data_result = stub_addr + stub.data_result;

    Handle chosen;
    CONTEXT chosen_ctx{};
    const uint64_t wait_budget_ms = hijack_wait_budget_ms();
    const uint64_t started_ms = GetTickCount64();
    int passes = 0;
    int threads_seen = 0;
    int system_seen = 0;
    int other_seen = 0;
    int not_image_seen = 0;
    while (!chosen.valid()) {
        ++passes;
        if (passes > 1) {
            // Refresh the module ranges: modules can load while we poll.
            std::vector<TargetModuleInfo> refreshed;
            if (list_target_modules(process, refreshed)) modules = std::move(refreshed);
        }
        Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
        if (!snapshot.valid()) {
            error = step_error("hijack: CreateToolhelp32Snapshot");
            resume_watcher_threads(watchers);
            return false;
        }
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(snapshot.get(), &te)) {
            do {
                if (te.th32OwnerProcessID != pid) continue;
                ++threads_seen;
                Handle thread(OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                                             THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION |
                                             SYNCHRONIZE,
                                         FALSE, te.th32ThreadID));
                if (!thread.valid()) continue;
                const DWORD previous_suspend = SuspendThread(thread.get());
                if (previous_suspend == static_cast<DWORD>(-1)) continue;
                if (previous_suspend > 0) {
                    // Already suspended by someone else. Our single
                    // ResumeThread would leave it suspended, so the stub would
                    // never run. Undo our extra suspend and skip this thread.
                    ResumeThread(thread.get());
                    continue;
                }
                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_INTEGER | CONTEXT_CONTROL;
                if (!GetThreadContext(thread.get(), &ctx)) {
                    ResumeThread(thread.get());
                    continue;
                }
                const ThreadPickKind kind = classify_thread_rip(modules, ctx.Rip);
                if (!thread_pick_acceptable(kind)) {
                    // ntdll/wow64/CRT waits, non-game modules and private
                    // memory (including our own stub) are never hijacked.
                    if (kind == ThreadPickKind::System) ++system_seen;
                    else if (kind == ThreadPickKind::Other || kind == ThreadPickKind::Engine) ++other_seen;
                    else ++not_image_seen;
                    ResumeThread(thread.get());
                    continue;
                }
                chosen.reset(thread.release());
                chosen_ctx = ctx;
                {
                    char trace[8] = {};
                    const DWORD n = GetEnvironmentVariableA("CAESIUM_MAP_TRACE", trace, sizeof(trace));
                    if (n > 0 && trace[0] == '1') {
                        std::fprintf(stderr, "[hijack] pass=%d tid=%lu rip=0x%llx kind=%d fn=0x%llx\n",
                                     passes, static_cast<unsigned long>(te.th32ThreadID),
                                     static_cast<unsigned long long>(ctx.Rip),
                                     static_cast<int>(kind), static_cast<unsigned long long>(fn));
                    }
                }
                break;
            } while (Thread32Next(snapshot.get(), &te));
        }
        if (chosen.valid()) break;
        const uint64_t elapsed = GetTickCount64() - started_ms;
        if (elapsed >= wait_budget_ms) {
            error = hijack_no_thread_error(passes, threads_seen, system_seen, other_seen,
                                           not_image_seen, elapsed);
            resume_watcher_threads(watchers);
            return false;
        }
        Sleep(elapsed < 500 ? kHijackFastPollMs : kHijackPollMs);
    }

    SIZE_T got = 0;
    uint64_t orig = chosen_ctx.Rip;
    if (!WriteProcessMemory(process, reinterpret_cast<void*>(data_orig), &orig,
                            sizeof(orig), &got) ||
        got != sizeof(orig)) {
        error = step_error("hijack: WriteProcessMemory(orig)");
        ResumeThread(chosen.get());
        resume_watcher_threads(watchers);
        return false;
    }
    chosen_ctx.ContextFlags = CONTEXT_CONTROL;
    chosen_ctx.Rip = stub_addr;
    if (!SetThreadContext(chosen.get(), &chosen_ctx)) {
        error = step_error("hijack: SetThreadContext");
        ResumeThread(chosen.get());
        resume_watcher_threads(watchers);
        return false;
    }
    ResumeThread(chosen.get());

    // Poll for the stub's done flag; the hijacked thread jumps straight back
    // to its parked RIP once the call lands. 6 s: the thread is already
    // running again, but a DllMain or LoadLibrary on a busy game thread can
    // take longer than a bare arithmetic stub.
    DWORD done = 0;
    for (int spins = 0; spins < 600; ++spins) {
        if (ReadProcessMemory(process, reinterpret_cast<void*>(data_done), &done,
                              sizeof(done), &got) &&
            got == sizeof(done) && done == 1)
            break;
        Sleep(10);
    }
    if (done != 1) {
        // One last read: the flag can be set between the last poll and here.
        if (!(ReadProcessMemory(process, reinterpret_cast<void*>(data_done), &done,
                                sizeof(done), &got) &&
              got == sizeof(done) && done == 1)) {
            // The hijacked thread may still be inside the call (a slow DllMain
            // or LoadLibrary). Say so clearly: the caller must not free the
            // image or map the core again while this thread can still return
            // into the stub.
            if (WaitForSingleObject(chosen.get(), 0) != WAIT_OBJECT_0) {
                if (call_in_flight) *call_in_flight = true;
                error = "hijack: the call is still running on the hijacked thread after 6 s";
                watch_in_flight_call(process, chosen.release(), std::move(watchers), data_done);
                return false;
            }
            MEMORY_BASIC_INFORMATION mbi{};
            const SIZE_T probe = VirtualQueryEx(process, stub_memory, &mbi, sizeof(mbi));
            std::string why = "hijack: the call never finished (6 s)";
            if (probe == sizeof(mbi) && (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
                why += "; the guard re-protected the stub page mid-call";
            }
            error = why;
            resume_watcher_threads(watchers);
            return false;
        }
    }
    uint64_t value = 0;
    if (!ReadProcessMemory(process, reinterpret_cast<void*>(data_result), &value,
                           sizeof(value), &got) ||
        got != sizeof(value)) {
        error = step_error("hijack: ReadProcessMemory(result)");
        resume_watcher_threads(watchers);
        return false;
    }
    if (result) *result = value;
    resume_watcher_threads(watchers);
    return true;
}

bool pool_call(HANDLE process, void* stub_memory, uint64_t fn, uint64_t a, uint64_t b, uint64_t c,
               uint64_t* result, std::string& error, bool* call_in_flight);
bool pool_path_disabled();
bool pool_path_only();

bool remote_call(HANDLE process, void* stub_memory, uint64_t fn, uint64_t a, uint64_t b,
                 uint64_t c, uint64_t* result, DWORD* exit_code, std::string& error,
                 bool* call_in_flight = nullptr) {
    if (call_in_flight) *call_in_flight = false;
    // 0.88.0: on a protected client (RobloxPlayerBeta.exe) Hyperion terminates
    // every remote thread that starts in private memory with 0xC000071C
    // (STATUS_INVALID_THREAD), so trying CreateRemoteThread first only adds
    // noise and time. Public teardowns agree: "remove CreateRemoteThread,
    // Hyperion kills it instantly" (unknowncheats 753379). Go straight to the
    // hijacked game thread there; keep the remote-thread fast path for plain
    // host processes (tests, other apps).
    const std::vector<uint8_t> code = result_stub(fn, a, b, c);
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, stub_memory, code.data(), code.size(), &written) ||
        written != code.size()) {
        error = step_error("WriteProcessMemory(stub)");
        return false;
    }
    FlushInstructionCache(process, stub_memory, code.size());
    const bool protected_target = is_protected_target(process);
    const bool pool_only = pool_path_only();
    const bool pool_off = pool_path_disabled();
    bool killed_by_guard = false;
    std::string create_error;
    if (!protected_target && !pool_only) {
        Handle thread(CreateRemoteThread(process, nullptr, 0,
                                         reinterpret_cast<LPTHREAD_START_ROUTINE>(stub_memory),
                                         nullptr, 0, nullptr));
        if (!thread.valid()) {
            create_error = step_error("CreateRemoteThread");
        } else {
            const DWORD wait = WaitForSingleObject(thread.get(), 20000);
            if (wait != WAIT_OBJECT_0) {
                // The remote thread can still be running the call inside the
                // mapped image. The caller must not free the image under it.
                if (call_in_flight) *call_in_flight = true;
                error = wait == WAIT_TIMEOUT ? "remote call is still running after 20 s"
                                             : step_error("WaitForSingleObject");
                return false;
            }
            DWORD code_out = 0;
            if (!GetExitCodeThread(thread.get(), &code_out)) {
                error = step_error("GetExitCodeThread");
                return false;
            }
            if (exit_code) *exit_code = code_out;
            if (code_out != kHyperionThreadKill) {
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
            killed_by_guard = true;
        }
    }
    // 0.109.0: thread pool callback path. No new thread and no hijack: a
    // TP_DIRECT packet on the target's pool completion port runs the call on
    // an existing pool worker. Tried before the hijack because it does not
    // need a game thread parked in the main executable and never suspends a
    // game thread. CAESIUM_POOL_OFF=1 skips it, CAESIUM_POOL_ONLY=1 uses only
    // this path (both for tests).
    std::string pool_error;
    if (!pool_off) {
        if (pool_call(process, stub_memory, fn, a, b, c, result, pool_error, call_in_flight)) {
            if (exit_code) *exit_code = 1;
            error.clear();
            return true;
        }
    } else {
        pool_error = "pool: off";
    }
    // A hijacked game thread (0.88.0: polls up to 5 s for a RIP parked in a
    // Roblox/Hyperion module instead of sampling once).
    std::string hijack_error;
    if (!pool_only) {
        if (hijacked_call(process, stub_memory, fn, a, b, c, result, hijack_error, call_in_flight)) {
            if (exit_code) *exit_code = 1;
            error.clear();
            return true;
        }
    } else {
        hijack_error = "hijack: off";
    }
    if (protected_target) {
        error = hijack_error + " [pool: " + pool_error +
                "] [Hyperion rejects threads started in private memory with 0xc000071c "
                "STATUS_INVALID_THREAD, so mapped code can only run on an existing game thread]";
    } else if (killed_by_guard) {
        error = "remote thread was killed by the game (exit 0xc000071c, STATUS_INVALID_THREAD); pool: " +
                pool_error + "; " + hijack_error;
    } else {
        error = create_error + "; pool: " + pool_error + "; " + hijack_error;
    }
    return false;
}

// 1.93: modules whose DllMain touches the network stack or COM. Mapping
// these into a guarded target kills it (firewallapi.dll's DllMain took a
// Roblox process down with exit 0xc0000005 mid-inject). A copy loaded by the
// game itself is fine; a manual copy never is.
bool is_network_stack_module(const std::string& module_lower) {
    static const char* const kNames[] = {
        "winhttp.dll", "wininet.dll", "firewallapi.dll", "webio.dll",
        "urlmon.dll", "fwpuclnt.dll", "ondemandconnroutehelper.dll",
        "rasapi32.dll", "winrnr.dll", "pnrpnsp.dll", "napinsp.dll",
    };
    for (const char* name : kNames) {
        if (module_lower == name) return true;
    }
    return false;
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

// ---------------------------------------------------------------------------
// 0.109.0: find the target's thread pool completion port and queue a
// TP_DIRECT packet on it (PoolParty variant 7). The target's handles are
// listed with NtQueryInformationProcess(ProcessHandleInformation), each
// TpWorkerFactory handle is duplicated locally, NtQueryInformationWorkerFactory
// gives the pool pointer (StartParameter) and FULL_TP_POOL.CompletionPort is
// duplicated into a local IoCompletion handle the injector can post to.

struct NtdllPoolApi {
    LONG (NTAPI* query_process)(HANDLE, ULONG, PVOID, ULONG, PULONG) = nullptr;
    LONG (NTAPI* query_object)(HANDLE, ULONG, PVOID, ULONG, PULONG) = nullptr;
    LONG (NTAPI* query_worker_factory)(HANDLE, ULONG, PVOID, ULONG, PULONG) = nullptr;
    LONG (NTAPI* set_io_completion)(HANDLE, PVOID, PVOID, LONG, ULONG_PTR) = nullptr;
};

NtdllPoolApi pool_api() {
    static const NtdllPoolApi api = [] {
        NtdllPoolApi out;
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return out;
        out.query_process = reinterpret_cast<decltype(out.query_process)>(
            GetProcAddress(ntdll, "NtQueryInformationProcess"));
        out.query_object =
            reinterpret_cast<decltype(out.query_object)>(GetProcAddress(ntdll, "NtQueryObject"));
        out.query_worker_factory = reinterpret_cast<decltype(out.query_worker_factory)>(
            GetProcAddress(ntdll, "NtQueryInformationWorkerFactory"));
        out.set_io_completion = reinterpret_cast<decltype(out.set_io_completion)>(
            GetProcAddress(ntdll, "NtSetIoCompletion"));
        return out;
    }();
    return api;
}

struct ProcessHandleEntry {
    uint64_t handle_value = 0;
    uint64_t handle_count = 0;
    uint64_t pointer_count = 0;
    uint32_t granted_access = 0;
    uint32_t object_type_index = 0;
    uint32_t handle_attributes = 0;
    uint32_t reserved = 0;
};
static_assert(sizeof(ProcessHandleEntry) == 0x28, "PROCESS_HANDLE_TABLE_ENTRY_INFO is 0x28 bytes on x64");

struct PublicObjectTypeInformation {
    uint16_t length = 0;
    uint16_t maximum_length = 0;
    uint32_t padding = 0;
    uint64_t buffer = 0;
};

bool query_pool_iocp(HANDLE process, const NtdllPoolApi& api, HANDLE* iocp_out,
                     uint32_t* workers_out, std::string& error) {
    *iocp_out = nullptr;
    if (workers_out) *workers_out = 0;
    std::vector<uint8_t> buffer(0x10000);
    ULONG needed = 0;
    LONG status = 0;
    for (int attempt = 0; attempt < 8; ++attempt) {
        status = api.query_process(process, kProcessHandleInformation, buffer.data(),
                                   static_cast<ULONG>(buffer.size()), &needed);
        if (status == 0) break;
        if (needed <= buffer.size()) break;
        if (needed > 16u * 1024u * 1024u) {
            error = "pool: the target's handle list is too big";
            return false;
        }
        buffer.resize(needed + 0x1000);
    }
    if (status != 0) {
        error = "pool: cannot list the target's handles (status 0x" +
                hex64(static_cast<uint32_t>(status)) + ")";
        return false;
    }
    uint64_t count = 0;
    std::memcpy(&count, buffer.data(), sizeof(count));
    const size_t max_entries = (buffer.size() - 16) / sizeof(ProcessHandleEntry);
    const uint64_t entries = std::min<uint64_t>(count, max_entries);
    HANDLE best = nullptr;
    uint32_t best_workers = 0;
    int factories = 0;
    for (uint64_t i = 0; i < entries; ++i) {
        ProcessHandleEntry entry{};
        std::memcpy(&entry, buffer.data() + 16 + i * sizeof(ProcessHandleEntry), sizeof(entry));
        if (entry.handle_value == 0) continue;
        HANDLE raw = nullptr;
        if (!DuplicateHandle(process,
                             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(entry.handle_value)),
                             GetCurrentProcess(), &raw, 0, FALSE, DUPLICATE_SAME_ACCESS))
            continue;
        Handle dup(raw);
        uint8_t type_buffer[1024] = {};
        ULONG type_needed = 0;
        if (api.query_object(dup.get(), kObjectTypeInformation, type_buffer, sizeof(type_buffer),
                             &type_needed) != 0)
            continue;
        PublicObjectTypeInformation type{};
        std::memcpy(&type, type_buffer, sizeof(type));
        if (type.buffer == 0 || type.length != 15u * 2u) continue;
        const auto* type_name = reinterpret_cast<const wchar_t*>(static_cast<uintptr_t>(type.buffer));
        if (std::wmemcmp(type_name, L"TpWorkerFactory", 15) != 0) continue;
        ++factories;
        uint8_t info[kWorkerFactoryBasicInformationSize] = {};
        if (api.query_worker_factory(dup.get(), kWorkerFactoryBasicInformation, info, sizeof(info),
                                     nullptr) != 0)
            continue;
        uint32_t total_workers = 0;
        uint64_t start_parameter = 0;
        std::memcpy(&total_workers, info + kWorkerFactoryTotalWorkerCountOffset, sizeof(total_workers));
        std::memcpy(&start_parameter, info + kWorkerFactoryStartParameterOffset,
                    sizeof(start_parameter));
        if (start_parameter == 0) continue;
        uint64_t completion_port = 0;
        SIZE_T port_got = 0;
        if (!ReadProcessMemory(process,
                               reinterpret_cast<const void*>(static_cast<uintptr_t>(
                                   start_parameter + kFullTpPoolCompletionPortOffset)),
                               &completion_port, sizeof(completion_port), &port_got) ||
            port_got != sizeof(completion_port) || completion_port == 0)
            continue;
        HANDLE raw_iocp = nullptr;
        if (!DuplicateHandle(process,
                             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(completion_port)),
                             GetCurrentProcess(), &raw_iocp, kIoCompletionAllAccess, FALSE, 0) &&
            !DuplicateHandle(process,
                             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(completion_port)),
                             GetCurrentProcess(), &raw_iocp, 0, FALSE, DUPLICATE_SAME_ACCESS))
            continue;
        if (best == nullptr || (best_workers == 0 && total_workers > 0)) {
            if (best) CloseHandle(best);
            best = raw_iocp;
            best_workers = total_workers;
            if (best_workers > 0) break;
        } else {
            CloseHandle(raw_iocp);
        }
    }
    if (best == nullptr) {
        error = factories == 0 ? "pool: the target has no TpWorkerFactory handle"
                               : "pool: no thread pool completion port could be duplicated";
        return false;
    }
    if (best_workers == 0) {
        CloseHandle(best);
        error = "pool: the target's thread pool has no workers";
        return false;
    }
    *iocp_out = best;
    if (workers_out) *workers_out = best_workers;
    return true;
}

bool pool_path_disabled() {
    char value[8] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_POOL_OFF", value, sizeof(value));
    return n > 0 && value[0] == '1';
}

bool pool_path_only() {
    char value[8] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_POOL_ONLY", value, sizeof(value));
    return n > 0 && value[0] == '1';
}

// The pool call is still inside DllMain after the wait window: keep the
// watcher threads paused until the stub's done flag is set, then resume them.
void watch_pool_call(HANDLE process, SuspendedThreads watchers, uintptr_t data_done) {
    HANDLE process_copy = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(), &process_copy, 0, FALSE,
                         DUPLICATE_SAME_ACCESS)) {
        resume_watcher_threads(watchers);
        return;
    }
    std::thread([process_copy, watchers = std::move(watchers), data_done]() mutable {
        const uint64_t deadline = GetTickCount64() + 120000;
        while (GetTickCount64() < deadline) {
            DWORD done = 0;
            SIZE_T got = 0;
            if (ReadProcessMemory(process_copy, reinterpret_cast<void*>(data_done), &done,
                                  sizeof(done), &got) &&
                got == sizeof(done) && done == 1) {
                break;
            }
            Sleep(20);
        }
        resume_watcher_threads(watchers);
        CloseHandle(process_copy);
    }).detach();
}

bool pool_call(HANDLE process, void* stub_memory, uint64_t fn, uint64_t a, uint64_t b,
               uint64_t c, uint64_t* result, std::string& error,
               bool* call_in_flight = nullptr) {
    if (call_in_flight) *call_in_flight = false;
    const NtdllPoolApi api = pool_api();
    if (!api.query_process || !api.query_object || !api.query_worker_factory ||
        !api.set_io_completion) {
        error = "pool: ntdll thread pool functions are not available";
        return false;
    }
    HANDLE raw_iocp = nullptr;
    uint32_t workers = 0;
    if (!query_pool_iocp(process, api, &raw_iocp, &workers, error)) return false;
    Handle iocp(raw_iocp);

    const PoolStub stub = pool_stub(fn, a, b, c);
    auto* stub_base = static_cast<uint8_t*>(stub_memory);
    void* stub_at = stub_base + kPoolStubOffset;
    void* direct_at = stub_base + kPoolDirectOffset;
    SIZE_T written = 0;
    if (!WriteProcessMemory(process, stub_at, stub.code.data(), stub.code.size(), &written) ||
        written != stub.code.size()) {
        error = step_error("pool: WriteProcessMemory(stub)");
        return false;
    }
    uint8_t direct[kTpDirectSize] = {};
    const uint64_t callback = reinterpret_cast<uint64_t>(stub_at);
    std::memcpy(direct + kTpDirectCallbackOffset, &callback, sizeof(callback));
    if (!WriteProcessMemory(process, direct_at, direct, sizeof(direct), &written) ||
        written != sizeof(direct)) {
        error = step_error("pool: WriteProcessMemory(TP_DIRECT)");
        return false;
    }
    FlushInstructionCache(process, stub_at, stub.code.size());

    DWORD previous = 0;
    VirtualProtectEx(process, stub_at, stub.code.size(), PAGE_EXECUTE_READWRITE, &previous);
    rearm_mapped_regions(process);

    const DWORD pid = GetProcessId(process);
    SuspendedThreads watchers;
    if (pid != GetCurrentProcessId()) watchers = suspend_watcher_threads(pid);

    const LONG posted = api.set_io_completion(iocp.get(), direct_at, nullptr, 0, 0);
    if (posted != 0) {
        resume_watcher_threads(watchers);
        error = "pool: NtSetIoCompletion failed (status 0x" +
                hex64(static_cast<uint32_t>(posted)) + ")";
        return false;
    }

    const uintptr_t stub_addr = reinterpret_cast<uintptr_t>(stub_at);
    const uintptr_t data_done = stub_addr + stub.data_done;
    const uintptr_t data_result = stub_addr + stub.data_result;
    DWORD done = 0;
    SIZE_T got = 0;
    for (int spins = 0; spins < 600; ++spins) {
        if (ReadProcessMemory(process, reinterpret_cast<void*>(data_done), &done, sizeof(done),
                              &got) &&
            got == sizeof(done) && done == 1)
            break;
        Sleep(10);
    }
    if (done != 1) {
        if (!(ReadProcessMemory(process, reinterpret_cast<void*>(data_done), &done, sizeof(done),
                                &got) &&
              got == sizeof(done) && done == 1)) {
            if (call_in_flight) *call_in_flight = true;
            error = "pool: the call is still running on a thread pool worker after 6 s";
            watch_pool_call(process, std::move(watchers), data_done);
            return false;
        }
    }
    uint64_t value = 0;
    if (!ReadProcessMemory(process, reinterpret_cast<void*>(data_result), &value, sizeof(value),
                           &got) ||
        got != sizeof(value)) {
        resume_watcher_threads(watchers);
        error = step_error("pool: ReadProcessMemory(result)");
        return false;
    }
    if (result) *result = value;
    resume_watcher_threads(watchers);
    return true;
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
// Loaded-module export resolution.
//
// A target that already has the DLL an import names is the only source used
// for it: the export table of that loaded module is parsed inside the target
// process and the real address returned. Forwarded exports ("HOST.Func",
// including API-set forwarders) are followed inside the target. A second copy
// of a loaded DLL is never mapped.

void add_remote_module(std::vector<std::pair<std::string, uint64_t>>& out, const std::string& raw_name,
                       uint64_t base) {
    const std::string lower = module_name_lower(raw_name);
    if (lower.empty() || base == 0) return;
    for (const auto& item : out) {
        if (item.first == lower) return;
    }
    out.emplace_back(lower, base);
}

// Every module the target has loaded, lowercased name -> base. Merges the
// Toolhelp snapshot, the PEB loader lists (InLoadOrder, InMemoryOrder,
// InInitializationOrder) and the Psapi list.
void list_remote_modules(HANDLE process, uint32_t pid, std::vector<std::pair<std::string, uint64_t>>& out) {
    out.clear();
    if (!process || pid == 0) return;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (Module32FirstW(snapshot, &entry)) {
            do {
                add_remote_module(out, narrow_lower(entry.szModule),
                                  reinterpret_cast<uint64_t>(entry.modBaseAddr));
            } while (Module32NextW(snapshot, &entry));
        }
        CloseHandle(snapshot);
    }
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto query = ntdll ? reinterpret_cast<LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG)>(
                                   GetProcAddress(ntdll, "NtQueryInformationProcess"))
                             : nullptr;
    if (query) {
        struct ProcessBasicInformation {
            LONG exit_status;
            uint64_t peb_base;
            uint64_t affinity_mask;
            LONG base_priority;
            uint64_t unique_process_id;
            uint64_t inherited_from;
        } basic{};
        ULONG returned = 0;
        if (query(process, 0, &basic, sizeof(basic), &returned) >= 0 && basic.peb_base != 0) {
            uint64_t ldr = 0;
            if (read_remote(process, basic.peb_base + PebOffsets::kPebLdr, &ldr, sizeof(ldr)) && ldr) {
                struct ListEntry {
                    uint64_t flink;
                    uint64_t blink;
                };
                struct Walk {
                    uint64_t head_offset;
                    uint64_t link_offset;
                };
                // LDR_DATA_TABLE_ENTRY: InLoadOrderLinks at 0x00, InMemoryOrderLinks at
                // 0x10, InInitializationOrderLinks at 0x20; the list heads sit at
                // ldr+0x10, ldr+0x20 and ldr+0x30.
                const Walk walks[] = {{PebOffsets::kLdrInLoadOrder, 0x00},
                                      {PebOffsets::kLdrInLoadOrder + 0x10, 0x10},
                                      {PebOffsets::kLdrInLoadOrder + 0x20, 0x18}};
                for (const Walk& walk : walks) {
                    ListEntry head{};
                    const uint64_t head_address = ldr + walk.head_offset;
                    if (!read_remote(process, head_address, &head, sizeof(head)) || !head.flink) continue;
                    uint64_t current = head.flink;
                    for (int index = 0; index < 2048 && current != 0 && current != head_address; ++index) {
                        ListEntry links{};
                        if (!read_remote(process, current, &links, sizeof(links)) || !links.flink) break;
                        const uint64_t entry = current - walk.link_offset;
                        uint64_t dll_base = 0;
                        uint16_t length = 0;
                        uint64_t buffer = 0;
                        if (read_remote(process, entry + PebOffsets::kEntryDllBase, &dll_base,
                                        sizeof(dll_base)) &&
                            read_remote(process, entry + PebOffsets::kEntryBaseName, &length,
                                        sizeof(length)) &&
                            read_remote(process,
                                        entry + PebOffsets::kEntryBaseName + PebOffsets::kUnicodeBuffer,
                                        &buffer, sizeof(buffer)) &&
                            length > 0 && length <= 520 && buffer != 0) {
                            wchar_t name[261] = {};
                            if (read_remote(process, buffer, name, length)) {
                                add_remote_module(out, narrow_lower(name), dll_base);
                            }
                        }
                        current = links.flink;
                    }
                }
            }
        }
    }
    {
        // 1.93: merged unconditionally. Under Hyperion the Toolhelp snapshot
        // and the PEB walk return partial lists, and the old out.size() < 8
        // guard skipped the one enumeration that still works — winhttp.dll is
        // loaded in Roblox, the resolver could not see it, and fell through to
        // manual-mapping the network stack into the game, whose DllMain
        // (firewallapi) crashed the process. Late-loaded modules (winhttp
        // loads on first HTTP use) are missed by a one-shot snapshot too.
        HMODULE modules[1024] = {};
        DWORD needed = 0;
        if (EnumProcessModulesEx(process, modules, sizeof(modules), &needed, LIST_MODULES_ALL)) {
            const size_t count = std::min<size_t>(needed / sizeof(HMODULE), 1024);
            for (size_t i = 0; i < count; ++i) {
                wchar_t base_name[MAX_PATH] = {};
                if (GetModuleBaseNameW(process, modules[i], base_name, MAX_PATH) > 0) {
                    add_remote_module(out, narrow_lower(base_name),
                                      reinterpret_cast<uint64_t>(modules[i]));
                }
            }
        }
    }
}

std::string read_remote_string(HANDLE process, uint64_t address, size_t max_len) {
    std::string out;
    if (address == 0 || max_len == 0) return out;
    while (out.size() < max_len) {
        size_t chunk = 32;
        const size_t page_left = 0x1000 - static_cast<size_t>((address + out.size()) & 0xFFF);
        if (chunk > page_left) chunk = page_left;
        if (chunk > max_len - out.size()) chunk = max_len - out.size();
        char buffer[32] = {};
        SIZE_T got = 0;
        if (!ReadProcessMemory(process, reinterpret_cast<const void*>(address + out.size()), buffer,
                               chunk, &got) || got == 0) {
            break;
        }
        const void* nul = std::memchr(buffer, 0, got);
        if (nul) {
            out.append(buffer, static_cast<const char*>(nul) - buffer);
            return out;
        }
        out.append(buffer, got);
    }
    return out;
}

// Export address inside a module already mapped in the target at `base`.
uint64_t remote_loaded_export_depth(HANDLE process, uint32_t pid, uint64_t base,
                                    const std::string& name, bool by_ordinal, uint16_t ordinal,
                                    int depth) {
    if (!process || base == 0 || depth > 6) return 0;
    uint8_t dos[0x40] = {};
    if (!read_remote(process, base, dos, sizeof(dos)) || dos[0] != 'M' || dos[1] != 'Z') return 0;
    uint32_t nt_offset = 0;
    std::memcpy(&nt_offset, dos + 0x3c, 4);
    if (nt_offset < 0x40 || nt_offset > 0x10000) return 0;
    uint8_t nt[0x18 + 112 + 8] = {};
    if (!read_remote(process, base + nt_offset, nt, sizeof(nt))) return 0;
    if (nt[0] != 'P' || nt[1] != 'E' || nt[2] != 0 || nt[3] != 0) return 0;
    uint16_t magic = 0;
    std::memcpy(&magic, nt + 24, 2);
    if (magic != 0x20b) return 0;
    uint32_t export_rva = 0;
    uint32_t export_size = 0;
    std::memcpy(&export_rva, nt + 24 + 112, 4);
    std::memcpy(&export_size, nt + 24 + 116, 4);
    if (export_rva == 0 || export_size < 40 || export_size > 32u * 1024u * 1024u) return 0;
    uint8_t dir[40] = {};
    if (!read_remote(process, base + export_rva, dir, sizeof(dir))) return 0;
    uint32_t ordinal_base = 0;
    uint32_t num_functions = 0;
    uint32_t num_names = 0;
    uint32_t funcs_rva = 0;
    uint32_t names_rva = 0;
    uint32_t ords_rva = 0;
    std::memcpy(&ordinal_base, dir + 16, 4);
    std::memcpy(&num_functions, dir + 20, 4);
    std::memcpy(&num_names, dir + 24, 4);
    std::memcpy(&funcs_rva, dir + 28, 4);
    std::memcpy(&names_rva, dir + 32, 4);
    std::memcpy(&ords_rva, dir + 36, 4);
    if (num_functions == 0 || num_functions > 200000 || funcs_rva == 0) return 0;
    uint32_t function_rva = 0;
    if (by_ordinal) {
        if (ordinal < ordinal_base || ordinal - ordinal_base >= num_functions) return 0;
        const uint64_t index = ordinal - ordinal_base;
        if (!read_remote(process, base + funcs_rva + index * 4, &function_rva, 4)) return 0;
    } else {
        if (num_names == 0 || num_names > 200000 || names_rva == 0 || ords_rva == 0) return 0;
        uint32_t lo = 0;
        uint32_t hi = num_names;
        while (lo < hi) {
            const uint32_t mid = lo + (hi - lo) / 2;
            uint32_t name_rva = 0;
            uint16_t ord_index = 0;
            if (!read_remote(process, base + names_rva + static_cast<uint64_t>(mid) * 4, &name_rva, 4) ||
                !read_remote(process, base + ords_rva + static_cast<uint64_t>(mid) * 2, &ord_index, 2)) {
                break;
            }
            const std::string candidate = read_remote_string(process, base + name_rva, 512);
            if (candidate == name) {
                if (ord_index < num_functions) {
                    read_remote(process, base + funcs_rva + static_cast<uint64_t>(ord_index) * 4,
                                &function_rva, 4);
                }
                break;
            }
            if (candidate < name) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
    }
    if (function_rva == 0) return 0;
    if (function_rva >= export_rva && function_rva < export_rva + export_size) {
        const std::string forward = read_remote_string(process, base + function_rva, 256);
        const size_t dot = forward.rfind('.');
        if (dot == std::string::npos || dot == 0 || dot + 1 >= forward.size()) return 0;
        std::string host = forward.substr(0, dot);
        const std::string target_name = forward.substr(dot + 1);
        if (host.find('.') == std::string::npos) host += ".dll";
        host = module_name_lower(host);
        if (host.rfind("api-ms-win-", 0) == 0 || host.rfind("ext-ms-win-", 0) == 0) {
            const std::string real = api_set_host(host);
            if (!real.empty()) host = real;
        }
        const uint64_t host_base = remote_module_base(process, pid, host);
        if (host_base != 0) {
            return remote_loaded_export_depth(process, pid, host_base, target_name, false, 0,
                                               depth + 1);
        }
        return 0;
    }
    return base + function_rva;
}

// Scans every module loaded in the target for an export with this exact name
// (or ordinal). Used when the import names a module the target does not list
// but one of its loaded modules already exports the function.
uint64_t scan_loaded_export_target(HANDLE process, uint32_t pid, const std::string& name,
                                   bool by_ordinal, uint16_t ordinal, std::string& found_in) {
    found_in.clear();
    std::vector<std::pair<std::string, uint64_t>> modules;
    list_remote_modules(process, pid, modules);
    for (const auto& item : modules) {
        const uint64_t hit = remote_loaded_export_depth(process, pid, item.second, name, by_ordinal,
                                                        ordinal, 0);
        if (hit != 0) {
            found_in = item.first;
            return hit;
        }
    }
    return 0;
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
    // A module already loaded in the target is always used as is, at any
    // depth: mapping a second copy of a DLL the target has loaded is what
    // made winhttp.dll's DllMain refuse (0xC000071C). Only a module that is
    // genuinely absent from the target is ever mapped from System32.
    if (const uint64_t present = remote_module_base(ctx.process, ctx.pid, want)) {
        ctx.remote_bases[want] = present;
        return present;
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
        const bool prng_name = !by_ord && (name == "ProcessPrng" || name == "ProcessPrng2");
        bool force_prng_fallback = false;
        if (prng_name) {
            // Test hook: force the fallback below even when bcryptprimitives
            // can be mapped. On Windows 11 the CRT does not import ProcessPrng.
            char value[8] = {};
            const DWORD n = GetEnvironmentVariableA("CAESIUM_PRNG_FALLBACK", value, sizeof(value));
            force_prng_fallback = n > 0 && value[0] == '1';
        }
        std::string saved_map_error = ctx->map_error;
        ctx->map_error.clear();
        uint64_t address = 0;
        if (!force_prng_fallback) {
            address = remote_export(*ctx, mod, name, by_ord, ord, self->depth + 1);
            if (address != 0) {
                ctx->map_error = saved_map_error;
                return address;
            }
            // remote_export already maps a missing owner module. Try one
            // explicit map for the requested module too (forwarder chain).
            if (self->depth + 2 <= kRealMapDepth && map_missing_module(*ctx, mod, self->depth + 2) != 0) {
                address = remote_export(*ctx, mod, name, by_ord, ord, self->depth + 3);
                if (address != 0) {
                    ctx->map_error = saved_map_error;
                    return address;
                }
            }
        }
        // The real export was not found in a loaded module and mapping a
        // missing one failed (winhttp.dll refuses to run its DllMain when a
        // copy is mapped into a target that keeps it unloaded, 0xC000071C):
        // a fail-closed (or no-op release) stub keeps the rest of the map
        // alive instead of aborting the whole inject for one helper import.
        const std::string why = ctx->map_error;
        ctx->map_error = saved_map_error;
        if (by_ord) {
            const std::string ord_key = "#" + std::to_string(ord);
            const uint64_t stub = write_import_stub(*ctx, mod, ord_key, 2);
            if (stub != 0) {
                note_trace(*ctx, mod + "!stub", mod + "!#" + std::to_string(ord) +
                               " -> fail closed stub (ordinal unresolved" +
                               (why.empty() ? "" : ": " + why) + ")");
                return stub;
            }
            if (!why.empty()) ctx->map_error = why;
            return 0;
        }
        // ProcessPrng is the OS random source VCRUNTIME/MSVCP call for
        // security cookies and std::thread state. A fail-closed stub there
        // stops the core's worker thread before it opens its pipe (seen on
        // Windows Server 2025 CI). Forward it to the real SystemFunction036
        // (RtlGenRandom) in the target's advapi32 instead:
        // BOOL ProcessPrng(BYTE*, SIZE_T) and BOOLEAN SystemFunction036(PVOID, ULONG)
        // share the first two arguments and both return success as non-zero.
        if (prng_name) {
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
        const int stub_kind = generic_stub_kind(name);
        const uint64_t child_stub = write_import_stub(*ctx, mod, name, stub_kind);
        if (child_stub != 0) {
            note_trace(*ctx, mod + "!stub",
                       mod + "!" + name + " -> " + (stub_kind == 1 ? "no-op" : "fail closed") +
                           " stub (not resolvable in the target" + (why.empty() ? "" : ": " + why) + ")");
            return child_stub;
        }
        if (!why.empty()) ctx->map_error = why;
        return 0;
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
        const DWORD protect = section_protection(sec.characteristics);
        DWORD previous = 0;
        if (!VirtualProtectEx(ctx.process, static_cast<uint8_t*>(base) + sec.virtual_address,
                              extent, protect, &previous)) {
            return fail("VirtualProtectEx(section) failed (GetLastError=" +
                        std::to_string(GetLastError()) + ")");
        }
        if (protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ ||
            protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY) {
            remember_mapped_region(reinterpret_cast<uint64_t>(static_cast<uint8_t*>(base) +
                                                              sec.virtual_address),
                                   extent, protect);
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
    // The owner module is loaded (or mapped) in the target at remote_base:
    // read its export table there and return the real address.
    if (const uint64_t parsed = remote_loaded_export_depth(ctx.process, ctx.pid, remote_base, name,
                                                           by_ordinal, ordinal, 1)) {
        return parsed;
    }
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

    // 1. The target already has the module: parse its export table inside the
    // target and return the real address. A loaded module is the only source
    // ever used for it; a second copy is never mapped.
    uint64_t remote = target_module_base(*ctx, module);
    if (remote == 0) remote = remote_module_base(ctx->process, ctx->pid, module);
    if (remote != 0) {
        const uint64_t direct =
            remote_loaded_export_depth(ctx->process, ctx->pid, remote, name, by_ordinal, ordinal, 0);
        if (direct != 0) {
            ctx->remote_bases.emplace(module, remote);
            note_trace(*ctx, module, module + " from target module list, base 0x" + hex64(remote) +
                                       " (export table parsed in target)");
            return direct;
        }
        if (local) {
            const uint64_t delta = remote_export(*ctx, module, name, by_ordinal, ordinal, 1);
            if (delta != 0) {
                note_trace(*ctx, module,
                           module + " from target module list, base 0x" + hex64(remote));
                return delta;
            }
        }
        ctx->error = "cannot resolve " + module + "!" + name + " (the module is loaded at 0x" +
                     hex64(remote) + " but does not export it)";
        return 0;
    }

    // 1b. The module name is not in the target's module list, but a loaded
    // module may already export the function (re-export, host of a contract,
    // forwarder). Scan every loaded module's export table in the target
    // before mapping anything.
    {
        std::string found_in;
        const uint64_t hit = scan_loaded_export_target(ctx->process, ctx->pid, name, by_ordinal,
                                                       ordinal, found_in);
        if (hit != 0) {
            note_trace(*ctx, module, module + "!" + name + " -> " + found_in +
                                       " (loaded in target, resolved from its export table at 0x" +
                                       hex64(hit) + ")");
            return hit;
        }
    }

    // 2. Module absent from the target (MSVCP140, VCRUNTIME140, ucrtbase,
    // winhttp, bcrypt, ...): map its PE from System32 into the target and
    // resolve the export by RVA. Hyperion refuses LdrLoadDll for these, so
    // the target is never asked to load them. If the map or its DllMain
    // fails (winhttp.dll refuses with 0xC000071C when mapped into a target
    // that does not have it loaded), the import gets a fail-closed stub (a
    // no-op for release calls) instead of aborting the whole inject.
    if (!local) local = local_module(*ctx, module);
    if (!local) {
        ctx->error = "cannot resolve " + module + "!" + name +
                     " (the module is not loaded in the target and has no local copy on disk)";
        return 0;
    }
    ctx->map_error.clear();
    // 1.93: a network-stack module that is not loaded in the target is never
    // mapped — its DllMain crashes guarded processes (firewallapi.dll's DllMain
    // took a Roblox process down with exit 0xc0000005). The fail-closed stub
    // below makes the feature that needed it fail at runtime (an HttpGet
    // returns empty with an error) while the game lives.
    const bool no_map = !is_map_candidate(module) || is_network_stack_module(module);
    const uint64_t mapped = no_map ? 0 : map_missing_module(*ctx, module, 0);
    if (mapped == 0) {
        const std::string why = no_map
            ? std::string("(the module is not loaded in the target and cannot be mapped from System32)")
            : (ctx->map_error.empty() ? std::string("unknown reason") : ctx->map_error);
        const int stub_kind = by_ordinal ? 2 : generic_stub_kind(name);
        const uint64_t stub = write_import_stub(*ctx, module, name, stub_kind);
        if (stub != 0) {
            note_trace(*ctx, module + "!stub",
                       module + "!" + name + " -> " + (stub_kind == 1 ? "no-op" : "fail closed") +
                           " stub (module not loaded in target, map from System32 failed: " + why + ")");
            ctx->map_error.clear();
            ctx->error.clear();
            return stub;
        }
        ctx->error = "cannot resolve " + module + "!" + name + " (map " + module +
                     " from System32 failed: " + why + ")";
        return 0;
    }
    const uint64_t resolved =
        remote_loaded_export_depth(ctx->process, ctx->pid, mapped, name, by_ordinal, ordinal, 0);
    if (resolved == 0) {
        std::string found_in;
        const uint64_t found = scan_loaded_export_target(ctx->process, ctx->pid, name, by_ordinal,
                                                         ordinal, found_in);
        if (found != 0) return found;
        const int stub_kind = by_ordinal ? 2 : generic_stub_kind(name);
        const uint64_t stub = write_import_stub(*ctx, module, name, stub_kind);
        if (stub != 0) {
            note_trace(*ctx, module + "!stub",
                       module + "!" + name + " -> " + (stub_kind == 1 ? "no-op" : "fail closed") +
                           " stub (not exported by the mapped " + module + " at base 0x" +
                           hex64(mapped) + ")");
            ctx->error.clear();
            return stub;
        }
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

// ---------------------------------------------------------------------------
// 0.88.0: SEH / unwind registration for the manually mapped image.
//
// A manual-mapped image is not in the loader's module list, so the system
// unwinder has no RUNTIME_FUNCTION entries for its code unless the injector
// registers the image's .pdata directory with RtlAddFunctionTable. Without
// it, any C++ exception or SEH unwind inside mapped code fails fast and takes
// the game down (unknowncheats 753379 reply: "ur injector should have TLS and
// SEH support, otherwise u will just crash").

uint64_t remote_export_address(HANDLE process, uint32_t pid, const char* name) {
    std::string found_in;
    return scan_loaded_export_target(process, pid, name, false, 0, found_in);
}

bool register_image_unwind(HANDLE process, void* stub, uint32_t pid, uint64_t mapped_base,
                           const pe::Image& info, uint64_t* table_out, std::string& error) {
    *table_out = 0;
    const pe::DataDir exc = info.dirs[pe::kException];
    if (exc.rva == 0 || exc.size == 0) return true;
    if ((exc.size % 12) != 0 || exc.rva > info.size_of_image ||
        exc.size > info.size_of_image - exc.rva) {
        error = "manual map: malformed .pdata exception directory";
        return false;
    }
    const uint32_t entries = exc.size / 12;
    const uint64_t add_fn = remote_export_address(process, pid, "RtlAddFunctionTable");
    if (add_fn == 0) {
        error = "manual map: RtlAddFunctionTable is not reachable in the target";
        return false;
    }
    uint64_t ret = 0;
    DWORD exit_code = 0;
    std::string call_error;
    const uint64_t table = mapped_base + exc.rva;
    if (!remote_call(process, stub, add_fn, table, entries, mapped_base, &ret, &exit_code,
                     call_error)) {
        error = "manual map: RtlAddFunctionTable failed: " + call_error;
        return false;
    }
    // BOOLEAN return: only AL is defined, so test the low byte.
    if ((ret & 0xffu) == 0) {
        error = "manual map: RtlAddFunctionTable refused the exception directory";
        return false;
    }
    // CAESIUM_MAP_TRACE=1 prints how each module resolved; include the unwind
    // table here so a failed exception test shows what the target accepted.
    { char value[8] = {}; const DWORD n = GetEnvironmentVariableA("CAESIUM_MAP_TRACE", value, sizeof(value));
      if (n > 0 && value[0] == '1')
          std::fprintf(stderr, "[map] unwind table 0x%llx entries=%u add=0x%llx registered in target\n",
                       static_cast<unsigned long long>(table), entries,
                       static_cast<unsigned long long>(add_fn)); }
    *table_out = table;
    return true;
}

void unregister_image_unwind(HANDLE process, void* stub, uint32_t pid, uint64_t table) {
    if (table == 0) return;
    const uint64_t del_fn = remote_export_address(process, pid, "RtlDeleteFunctionTable");
    if (del_fn == 0) return;
    uint64_t ret = 0;
    DWORD exit_code = 0;
    std::string ignored;
    remote_call(process, stub, del_fn, table, 0, 0, &ret, &exit_code, ignored);
}

}  // namespace

ThreadPickKind classify_thread_rip(const std::vector<TargetModuleInfo>& modules, uint64_t rip) {
    for (size_t i = 0; i < modules.size(); ++i) {
        const TargetModuleInfo& module = modules[i];
        if (rip < module.base || rip >= module.base + module.size) continue;
        if (i == 0) return ThreadPickKind::MainExe;
        if (system_thread_module(module.name)) return ThreadPickKind::System;
        if (engine_module_name(module.name)) return ThreadPickKind::Engine;
        return ThreadPickKind::Other;
    }
    return ThreadPickKind::NotImage;
}

uint64_t hijack_wait_budget_ms() {
    char value[16] = {};
    const DWORD n = GetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", value, sizeof(value));
    if (n == 0 || n >= sizeof(value)) return kHijackDefaultWaitMs;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(value, &end, 10);
    if (end == value) return kHijackDefaultWaitMs;
    if (parsed < kHijackMinWaitMs) return kHijackMinWaitMs;
    if (parsed > kHijackMaxWaitMs) return kHijackMaxWaitMs;
    return static_cast<uint64_t>(parsed);
}

bool protected_target_pid(uint32_t pid) {
    if (pid == 0 || pid == GetCurrentProcessId()) return false;
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, pid));
    if (!process.valid()) return false;
    return is_protected_target(process.get());
}

bool thread_pick_acceptable(ThreadPickKind kind) {
    // 0.100.0: main executable only. RobloxPlayerBeta.dll/Hyperion threads
    // run the guard itself and ntdll/kernelbase threads are wait stubs;
    // hijacking either crashes or freezes the client.
    return kind == ThreadPickKind::MainExe;
}

std::string hijack_no_thread_error(int passes, int threads_seen, int system_seen, int other_seen,
                                   int not_image_seen, uint64_t waited_ms) {
    return "hijack: no game thread was parked in the main executable after " +
           std::to_string(waited_ms) + " ms (" + std::to_string(passes) + " passes, " +
           std::to_string(threads_seen) + " thread samples: " + std::to_string(system_seen) +
           " in system/wait modules, " + std::to_string(other_seen) + " in other modules, " +
           std::to_string(not_image_seen) + " not in an image)";
}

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
    std::vector<std::pair<std::string, uint64_t>> modules;
    list_remote_modules(static_cast<HANDLE>(process), pid, modules);
    for (const auto& item : modules) {
        if (item.first == want) return item.second;
    }
    return 0;
}

uint64_t remote_loaded_export(void* process, uint32_t pid, uint64_t base, const std::string& name,
                              bool by_ordinal, uint16_t ordinal) {
    return remote_loaded_export_depth(static_cast<HANDLE>(process), pid, base, name, by_ordinal,
                                      ordinal, 0);
}

uint64_t scan_loaded_export_in_target(void* process, uint32_t pid, const std::string& name,
                                      bool by_ordinal, uint16_t ordinal, std::string& found_in) {
    return scan_loaded_export_target(static_cast<HANDLE>(process), pid, name, by_ordinal, ordinal,
                                     found_in);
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
                   uint64_t* mapped_base_out, uint64_t* mapped_size_out,
                   bool* call_in_flight) {
    error.clear();
    g_hijack_budget.store(64);  // one budget per inject, not per process
    g_mapped_regions.clear();
    if (mapped_base_out) *mapped_base_out = 0;
    if (mapped_size_out) *mapped_size_out = 0;
    if (call_in_flight) *call_in_flight = false;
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
                                   PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ |
                                   PROCESS_DUP_HANDLE,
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
    {
        DWORD state = 0;
        if (!GetExitCodeProcess(process.get(), &state) || state != STILL_ACTIVE) {
            error = "the target process exited while imports were being resolved (exit 0x" +
                    hex64(state) + ")";
            release_stub();
            release();
            return false;
        }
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
        DWORD first_error = GetLastError();
        DWORD target_code = 0;
        const bool alive = GetExitCodeProcess(process.get(), &target_code) && target_code == STILL_ACTIVE;
        error = "WriteProcessMemory(image) failed (GetLastError=" + std::to_string(first_error) +
                ", written=" + std::to_string(written) + "/" + std::to_string(image.size()) +
                ", target alive=" + (alive ? "1" : "0") + ", exit=0x" + hex64(target_code) + ")";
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
        const DWORD protect = section_protection(sec.characteristics);
        DWORD prev = 0;
        if (!VirtualProtectEx(process.get(),
                              static_cast<uint8_t*>(base) + sec.virtual_address, extent,
                              protect, &prev)) {
            error = step_error("VirtualProtectEx(section)");
            release_stub();
            release();
            return false;
        }
        if (protect == PAGE_EXECUTE || protect == PAGE_EXECUTE_READ ||
            protect == PAGE_EXECUTE_READWRITE || protect == PAGE_EXECUTE_WRITECOPY) {
            remember_mapped_region(mapped_base + sec.virtual_address, extent, protect);
        }
    }

    // 0.88.0: register the image's .pdata with the system unwinder before any
    // mapped code runs (TLS callbacks and DllMain included). Without it an
    // exception or SEH unwind inside mapped code fails fast and kills the game.
    uint64_t unwind_table = 0;
    if (!register_image_unwind(process.get(), stub, pid, mapped_base, info, &unwind_table, error)) {
        release_stub();
        release();
        return false;
    }
    auto cleanup = [&]() {
        unregister_image_unwind(process.get(), stub, pid, unwind_table);
        release_stub();
        release();
    };

    for (const uint32_t cb_rva : tls) {
        DWORD exit_code = 0;
        bool in_flight = false;
        if (!remote_call(process.get(), stub, mapped_base + cb_rva, mapped_base, 1, 0, nullptr,
                         &exit_code, error, &in_flight)) {
            if (in_flight) {
                // The call can still return into the mapped image and the
                // stub. Freeing either would crash the target. Leak them on
                // purpose and let the caller stop the strategy chain.
                if (call_in_flight) *call_in_flight = true;
                return false;
            }
            cleanup();
            return false;
        }
    }

    if (info.entry_rva == 0) {
        error = "the DLL has no entry point";
        cleanup();
        return false;
    }
    DWORD dll_main_result = 0;
    bool in_flight = false;
    if (!remote_call(process.get(), stub, mapped_base + info.entry_rva, mapped_base, 1, 0,
                     nullptr, &dll_main_result, error, &in_flight)) {
        if (in_flight) {
            if (call_in_flight) *call_in_flight = true;
            return false;
        }
        cleanup();
        return false;
    }
    if (dll_main_result != 1) {
        char code[32] = {};
        std::snprintf(code, sizeof(code), "0x%08lx", static_cast<unsigned long>(dll_main_result));
        error = std::string("manual map: DllMain failed (exit code ") + code +
                (dll_main_result == 0 ? ", returned FALSE" : ", exception or crash") + ")";
        cleanup();
        return false;
    }
    // The stub/thunk page stays allocated in the target on purpose: mapped
    // system DLLs keep pointers to no-op helpers and self-module thunks there.
    if (mapped_base_out) *mapped_base_out = mapped_base;
    if (mapped_size_out) *mapped_size_out = static_cast<uint64_t>(info.size_of_image);
    return true;
}

}  // namespace cae::inject
