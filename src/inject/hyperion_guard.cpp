#include "inject/hyperion_guard.hpp"

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cwctype>
#include <string>

namespace cae::inject {

namespace {

bool has_execute_bit(uint32_t protect) {
    const uint32_t base = protect & 0xffu;
    return base == kProtExecute || base == kProtExecuteRead || base == kProtExecuteReadWrite ||
           base == kProtExecuteWriteCopy;
}

std::wstring lower_w(std::wstring text) {
    for (wchar_t& ch : text) ch = static_cast<wchar_t>(std::towlower(ch));
    return text;
}

}  // namespace

RegionKind classify_region(const RegionFacts& region) {
    if (region.size == 0) return RegionKind::Free;
    if (region.protect & kProtGuard) return RegionKind::GuardPage;
    if ((region.protect & 0xffu) == kProtNoAccess) {
        // MEM_FREE pages report PAGE_NOACCESS with type 0.
        return region.type == 0 ? RegionKind::Free : RegionKind::NoAccess;
    }
    if (region.type == kMemImage) return RegionKind::Image;
    if (region.type == kMemMapped) return RegionKind::MappedData;
    if (region.type == kMemPrivate) {
        return has_execute_bit(region.protect) ? RegionKind::PrivateExec : RegionKind::PrivateReadWrite;
    }
    return region.type == 0 ? RegionKind::Free : RegionKind::PrivateReadWrite;
}

void add_region(ScanSummary& summary, const RegionFacts& region) {
    const RegionKind kind = classify_region(region);
    if (kind == RegionKind::Free) return;
    ++summary.regions;
    switch (kind) {
        case RegionKind::Image:
            ++summary.images;
            break;
        case RegionKind::PrivateExec:
            ++summary.private_exec;
            summary.exec_bytes += region.size;
            break;
        case RegionKind::GuardPage:
            ++summary.guard_pages;
            summary.guard_bytes += region.size;
            break;
        case RegionKind::NoAccess:
            ++summary.no_access;
            summary.guard_bytes += region.size;
            break;
        default:
            break;
    }
}

std::string scan_line(const ScanSummary& summary) {
    auto kb = [](uint64_t bytes) {
        const uint64_t value = (bytes + 1023) / 1024;
        return std::to_string(value) + " KB";
    };
    std::string line = "memory scan: " + std::to_string(summary.regions) + " regions - " +
                       std::to_string(summary.private_exec) + " private exec (" +
                       kb(summary.exec_bytes) + ") - " + std::to_string(summary.no_access) +
                       " no-access - " + std::to_string(summary.guard_pages) + " guard - " +
                       std::to_string(summary.images) + " images";
    return line;
}

bool watcher_module_matches(const std::wstring& name_or_path) {
    if (name_or_path.empty()) return false;
    std::wstring text = name_or_path;
    const size_t slash = text.find_last_of(L"\\/");
    if (slash != std::wstring::npos) text = text.substr(slash + 1);
    text = lower_w(text);
    if (text == L"robloxplayerbeta.dll" || text == L"robloxplayerbeta.exe") return true;
    return lower_w(name_or_path).find(L"hyperion") != std::wstring::npos;
}

std::vector<InjectStrategy> inject_strategy_chain(const std::string& mode_env, bool protected_target) {
    std::string mode;
    mode.reserve(mode_env.size());
    for (char ch : mode_env) {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        mode.push_back(static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    if (mode == "loadlibrary") return {InjectStrategy::LoadLibraryThread};
    if (mode == "manual") return {InjectStrategy::ManualMapImage};
    if (mode == "manual-suspend") return {InjectStrategy::ManualMapPaused};
    if (mode == "manual+manual-suspend") {
        return {InjectStrategy::ManualMapImage, InjectStrategy::ManualMapPaused};
    }
    // auto and anything unknown: the historical order plus the watcher pause.
    // On a protected target the remote-thread LoadLibrary attempt is doomed
    // (Hyperion terminates it with 0xC000071C before any code runs), so the
    // chain starts at manual map instead of spending that failed attempt.
    if (protected_target) return {InjectStrategy::ManualMapImage, InjectStrategy::ManualMapPaused};
    return {InjectStrategy::LoadLibraryThread, InjectStrategy::ManualMapImage,
            InjectStrategy::ManualMapPaused};
}

const char* strategy_name(InjectStrategy strategy) {
    switch (strategy) {
        case InjectStrategy::LoadLibraryThread:
            return "loadlibrary";
        case InjectStrategy::ManualMapImage:
            return "manual";
        case InjectStrategy::ManualMapPaused:
            return "manual-suspend";
    }
    return "unknown";
}

ScanSummary scan_process_memory(uint32_t pid) {
    ScanSummary summary;
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) return summary;
    uintptr_t address = 0;
    const uintptr_t limit = static_cast<uintptr_t>(0x7ffffffeffffULL);
    int iterations = 0;
    while (address < limit && iterations < 200000) {
        MEMORY_BASIC_INFORMATION mbi{};
        const SIZE_T got = VirtualQueryEx(process, reinterpret_cast<LPCVOID>(address), &mbi,
                                          sizeof(mbi));
        if (got != sizeof(mbi) || mbi.RegionSize == 0) break;
        RegionFacts facts;
        facts.base = reinterpret_cast<uint64_t>(mbi.BaseAddress);
        facts.size = static_cast<uint64_t>(mbi.RegionSize);
        facts.protect = mbi.Protect;
        facts.type = mbi.Type;
        add_region(summary, facts);
        const uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) +
                               static_cast<uintptr_t>(mbi.RegionSize);
        if (next <= address) break;
        address = next;
        ++iterations;
    }
    CloseHandle(process);
    return summary;
}

bool image_still_readable(uint32_t pid, uint64_t base, uint64_t size, uint32_t* protect) {
    if (base == 0 || size == 0 || base > UINT64_MAX - size) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!process) return false;
    const uint64_t end = base + size;
    uint64_t cursor = base;
    uint32_t last_protect = 0;
    bool readable = true;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        const SIZE_T got =
            VirtualQueryEx(process, reinterpret_cast<LPCVOID>(cursor), &mbi, sizeof(mbi));
        if (got != sizeof(mbi)) {
            readable = false;
            break;
        }
        last_protect = mbi.Protect;
        if (mbi.State != MEM_COMMIT || (mbi.Protect & kProtGuard) ||
            (mbi.Protect & 0xffu) == kProtNoAccess) {
            readable = false;
            break;
        }
        const uint64_t next = reinterpret_cast<uint64_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= cursor) {
            readable = false;
            break;
        }
        cursor = next;
    }
    CloseHandle(process);
    if (protect) *protect = last_protect;
    return readable;
}

namespace {

// ThreadQuerySetWin32StartAddress = 9 (ntdll).
using NtQueryInformationThreadFn = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);

struct WatcherRanges {
    uint64_t low = 0;
    uint64_t high = 0;
};

std::vector<WatcherRanges> watcher_ranges(uint32_t pid) {
    std::vector<WatcherRanges> ranges;
    HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!process) return ranges;
    HMODULE modules[1024] = {};
    DWORD needed = 0;
    if (EnumProcessModules(process, modules, sizeof(modules), &needed)) {
        const size_t count = std::min<size_t>(needed / sizeof(HMODULE), 1024);
        for (size_t i = 0; i < count; ++i) {
            wchar_t name[MAX_PATH] = {};
            if (GetModuleFileNameExW(process, modules[i], name, MAX_PATH) == 0) continue;
            if (!watcher_module_matches(name)) continue;
            MODULEINFO info{};
            if (!GetModuleInformation(process, modules[i], &info, sizeof(info))) continue;
            WatcherRanges range;
            range.low = reinterpret_cast<uint64_t>(info.lpBaseOfDll);
            range.high = range.low + info.SizeOfImage;
            if (range.high > range.low) ranges.push_back(range);
        }
    }
    CloseHandle(process);
    return ranges;
}

}  // namespace

SuspendedThreads suspend_watcher_threads(uint32_t pid) {
    SuspendedThreads out;
    if (pid == 0 || pid == GetCurrentProcessId()) return out;
    const std::vector<WatcherRanges> ranges = watcher_ranges(pid);
    if (ranges.empty()) return out;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto query = ntdll ? reinterpret_cast<NtQueryInformationThreadFn>(
                                   GetProcAddress(ntdll, "NtQueryInformationThread"))
                             : nullptr;
    if (!query) return out;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return out;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID != pid) continue;
            HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_QUERY_INFORMATION, FALSE,
                                       entry.th32ThreadID);
            if (!thread) continue;
            uint64_t start = 0;
            ULONG returned = 0;
            const LONG status = query(thread, 9, &start, sizeof(start), &returned);
            bool inside = false;
            if (status == 0) {
                for (const auto& range : ranges) {
                    if (start >= range.low && start < range.high) {
                        inside = true;
                        break;
                    }
                }
            }
            // Each SuspendThread has one ResumeThread in
            // resume_watcher_threads. Nested pauses (strategy pause plus
            // hijack pause) undo cleanly. A thread suspended by someone else
            // stays suspended.
            if (inside && SuspendThread(thread) != static_cast<DWORD>(-1)) {
                out.handles.push_back(thread);
                ++out.count;
            } else {
                CloseHandle(thread);
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return out;
}

void resume_watcher_threads(SuspendedThreads& threads) {
    for (void* handle : threads.handles) {
        HANDLE thread = static_cast<HANDLE>(handle);
        ResumeThread(thread);
        CloseHandle(thread);
    }
    threads.handles.clear();
    threads.count = 0;
}

}  // namespace cae::inject
