#pragma once

// Hyperion (Byfron) awareness helpers for the injector.
//
// Public research (thorioum.net/blog/robloxhyp1, wearedevs.net/forum/t/38040,
// zypherion.tech/blogs/isaeva, github wisnurafi/senator-exctr) describes the
// protection as user-mode code that hooks ~40 ntdll/KERNELBASE functions,
// keeps a per-page (0x1000) hash whitelist of executable memory and either
// marks non-whitelisted pages PAGE_NOACCESS or terminates the thread that runs
// on them. Two cheap, honest counter-measures live here:
//
//   1. A memory scan (VirtualQueryEx) that reports private executable pages
//      and guard/no-access pages, and a check that the image we mapped is
//      still readable/executable a moment after DllMain returned. If Hyperion
//      wiped it the attach fails with a precise message instead of a fake
//      success.
//   2. Watcher-thread suspension (the Charon / thorioum manual-map post):
//      while the image is mapped, threads whose start address lies inside the
//      client's own anti-tamper module (RobloxPlayerBeta.dll / Hyperion) are
//      suspended and resumed afterwards. It is a race, not a bypass.
//
// Pure rules (classify_region, add_region, scan_line, watcher_module_matches,
// inject_strategy_chain, strategy_name) run in the unit tests with synthetic
// data. The Win32 helpers only call documented APIs plus
// NtQueryInformationThread(ThreadQuerySetWin32StartAddress).

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject {

// Page protection constants (winnt.h values) kept local so the pure rules
// compile in the portable tests too.
inline constexpr uint32_t kProtNoAccess = 0x01;
inline constexpr uint32_t kProtExecute = 0x10;
inline constexpr uint32_t kProtExecuteRead = 0x20;
inline constexpr uint32_t kProtExecuteReadWrite = 0x40;
inline constexpr uint32_t kProtExecuteWriteCopy = 0x80;
inline constexpr uint32_t kProtGuard = 0x100;
inline constexpr uint32_t kMemPrivate = 0x20000;
inline constexpr uint32_t kMemMapped = 0x40000;
inline constexpr uint32_t kMemImage = 0x1000000;

enum class RegionKind {
    Free,              // MEM_FREE / PAGE_NOACCESS without guard
    Image,             // MEM_IMAGE (a loaded module)
    MappedData,        // MEM_MAPPED (file / shared sections)
    PrivateReadWrite,  // MEM_PRIVATE data
    PrivateExec,       // MEM_PRIVATE with execute permission (where an injector lives)
    GuardPage,         // PAGE_GUARD (stack guards, anti-tamper traps)
    NoAccess,          // PAGE_NOACCESS (Hyperion turns detected pages to this)
};

struct RegionFacts {
    uint64_t base = 0;
    uint64_t size = 0;
    uint32_t protect = 0;
    uint32_t type = 0;
};

RegionKind classify_region(const RegionFacts& region);

struct ScanSummary {
    int regions = 0;
    int images = 0;
    int private_exec = 0;
    int guard_pages = 0;
    int no_access = 0;
    uint64_t exec_bytes = 0;
    uint64_t guard_bytes = 0;
};

void add_region(ScanSummary& summary, const RegionFacts& region);

// One line for logs/diagnostics, e.g.
// "memory scan: 412 regions - 3 private exec (180 KB) - 2 no-access - 41 images".
std::string scan_line(const ScanSummary& summary);

// True for module names/paths that belong to the client's anti-tamper:
// RobloxPlayerBeta.dll (Hyperion ships inside it since the 2026 split) and
// anything whose name contains "hyperion".
bool watcher_module_matches(const std::wstring& name_or_path);

enum class InjectStrategy {
    LoadLibraryThread,           // CreateRemoteThread(LoadLibraryW)
    ManualMapImage,              // hand-mapped image, no loader entry
    ManualMapPaused,             // manual map while anti-tamper threads are paused
};

// Strategy chain for a CAESIUM_INJECT_MODE value. Empty/auto: LoadLibrary,
// ManualMap, ManualMapWatchersSuspended (first success wins). "loadlibrary":
// only LoadLibrary. "manual": only ManualMap. "manual-suspend": only
// ManualMapWatchersSuspended. Unknown values behave like auto.
// When `protected_target` is true (RobloxPlayerBeta.exe / RobloxPlayer.exe),
// LoadLibraryThread is dropped from an auto chain: Hyperion hooks
// NtCreateThread/NtCreateThreadEx and kills the thread with 0xC000071C
// (STATUS_INVALID_THREAD), so that attempt only adds noise. An explicit
// "loadlibrary" mode is still honoured.
std::vector<InjectStrategy> inject_strategy_chain(const std::string& mode_env,
                                                   bool protected_target = false);
const char* strategy_name(InjectStrategy strategy);

// Win32: scans the target address space with VirtualQueryEx (bounded to
// 200000 regions). Returns zeros when the process cannot be queried.
ScanSummary scan_process_memory(uint32_t pid);

// Win32: checks every page of the image [base, base + size) in `pid`.
// Returns false when any page is freed, PAGE_NOACCESS or PAGE_GUARD.
// `protect` gets the raw protection of the first bad page, or of the last
// readable page when all pages are readable.
bool image_still_readable(uint32_t pid, uint64_t base, uint64_t size,
                          uint32_t* protect = nullptr);

// Win32: handles of suspended watcher threads. Empty when the target has no
// anti-tamper module loaded (for example a plain test host).
struct SuspendedThreads {
    std::vector<void*> handles;
    int count = 0;
};

// Suspends every thread of `pid` whose start address falls inside a watcher
// module (see watcher_module_matches). Never touches this process. Requires
// THREAD_SUSPEND_RESUME on the target threads; failures are skipped silently
// and counted only when a thread was actually suspended.
SuspendedThreads suspend_watcher_threads(uint32_t pid);
void resume_watcher_threads(SuspendedThreads& threads);

}  // namespace cae::inject
