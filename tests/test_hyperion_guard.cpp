#include "harness.hpp"

#include "inject/hyperion_guard.hpp"
#include "inject/manual_map.hpp"

#include <windows.h>

#include <string>
#include <vector>

using namespace cae;

namespace {
cae::inject::RegionFacts region(uint32_t protect, uint32_t type, uint64_t size = 0x1000) {
    cae::inject::RegionFacts facts;
    facts.base = 0x10000;
    facts.size = size;
    facts.protect = protect;
    facts.type = type;
    return facts;
}
}  // namespace

TEST(hyperion_region_classification) {
    using namespace cae::inject;
    CHECK(classify_region(region(0x20, kMemImage, 0x10000)) == RegionKind::Image);
    CHECK(classify_region(region(0x40, kMemPrivate)) == RegionKind::PrivateExec);
    CHECK(classify_region(region(0x04, kMemPrivate)) == RegionKind::PrivateReadWrite);
    CHECK(classify_region(region(0x02, kMemMapped)) == RegionKind::MappedData);
    // Hyperion turns a detected page to PAGE_NOACCESS (MEM_PRIVATE): NoAccess.
    CHECK(classify_region(region(kProtNoAccess, kMemPrivate)) == RegionKind::NoAccess);
    // PAGE_NOACCESS with type 0 is plain free memory, not a guard.
    CHECK(classify_region(region(kProtNoAccess, 0)) == RegionKind::Free);
    CHECK(classify_region(region(0x04 | kProtGuard, kMemPrivate)) == RegionKind::GuardPage);
    CHECK(classify_region(region(0x20, kMemImage, 0)) == RegionKind::Free);
}

TEST(hyperion_scan_summary_line) {
    using namespace cae::inject;
    ScanSummary summary;
    add_region(summary, region(0x20, kMemImage, 0x20000));
    add_region(summary, region(0x40, kMemPrivate));
    add_region(summary, region(0x04 | kProtGuard, kMemPrivate));
    add_region(summary, region(kProtNoAccess, kMemPrivate));
    add_region(summary, region(kProtNoAccess, 0, 0x8000));
    CHECK(summary.regions == 4);
    CHECK(summary.images == 1);
    CHECK(summary.private_exec == 1);
    CHECK(summary.exec_bytes == 0x1000);
    CHECK(summary.guard_pages == 1);
    CHECK(summary.no_access == 1);
    CHECK(summary.guard_bytes == 0x2000);
    const std::string line = scan_line(summary);
    CHECK(line.find("4 regions") != std::string::npos);
    CHECK(line.find("1 private exec (4 KB)") != std::string::npos);
    CHECK(line.find("1 no-access") != std::string::npos);
    CHECK(line.find("1 images") != std::string::npos);
}

TEST(hyperion_watcher_module_names) {
    using namespace cae::inject;
    CHECK(watcher_module_matches(L"C:\\Users\\x\\AppData\\Local\\Roblox\\Versions\\version-c1f9d027352b4852\\RobloxPlayerBeta.dll"));
    CHECK(watcher_module_matches(L"ROBLOXPLAYERBETA.EXE"));
    CHECK(watcher_module_matches(L"C:\\x\\Hyperion.dll"));
    CHECK(!watcher_module_matches(L"C:\\Windows\\System32\\ntdll.dll"));
    CHECK(!watcher_module_matches(L"C:\\x\\RobloxPlayerBeta.exe.bak"));
    CHECK(!watcher_module_matches(L""));
}

TEST(hyperion_strategy_chain) {
    using namespace cae::inject;
    using S = InjectStrategy;
    auto auto_chain = inject_strategy_chain("");
    CHECK(auto_chain.size() == 3);
    CHECK(auto_chain[0] == S::LoadLibraryThread);
    CHECK(auto_chain[1] == S::ManualMapImage);
    CHECK(auto_chain[2] == S::ManualMapPaused);
    // On a protected target (RobloxPlayerBeta.exe) the doomed LoadLibrary
    // remote thread is skipped; an explicit mode still runs.
    const auto guarded = inject_strategy_chain("", true);
    CHECK(guarded.size() == 2);
    CHECK(guarded[0] == S::ManualMapImage);
    CHECK(guarded[1] == S::ManualMapPaused);
    const auto forced_load = inject_strategy_chain("loadlibrary", true);
    CHECK(forced_load.size() == 1 && forced_load[0] == S::LoadLibraryThread);
    CHECK(inject_strategy_chain("auto") == auto_chain);
    CHECK(inject_strategy_chain("nonsense") == auto_chain);
    const auto load = inject_strategy_chain("loadlibrary");
    CHECK(load.size() == 1 && load[0] == S::LoadLibraryThread);
    const auto manual = inject_strategy_chain("manual");
    CHECK(manual.size() == 1 && manual[0] == S::ManualMapImage);
    const auto manual_suspend = inject_strategy_chain("  Manual-Suspend ");
    CHECK(manual_suspend.size() == 1 && manual_suspend[0] == S::ManualMapPaused);
    CHECK(std::string(strategy_name(S::LoadLibraryThread)) == "loadlibrary");
    CHECK(std::string(strategy_name(S::ManualMapImage)) == "manual");
    CHECK(std::string(strategy_name(S::ManualMapPaused)) == "manual-suspend");
}

TEST(hijack_thread_policy_accepts_only_game_modules) {
    using namespace cae::inject;
    const std::vector<TargetModuleInfo> modules = {
        {"robloxplayerbeta.exe", 0x140000000ull, 0x200000},
        {"ntdll.dll", 0x7ffd00000000ull, 0x200000},
        {"robloxplayerbeta.dll", 0x7ff600000000ull, 0x4000000},
        {"hyperion.dll", 0x7ff500000000ull, 0x100000},
        {"kernelbase.dll", 0x7ffc00000000ull, 0x300000},
        {"gameoverlay.dll", 0x7ff300000000ull, 0x100000},
    };
    CHECK(classify_thread_rip(modules, 0x140000100) == ThreadPickKind::MainExe);
    CHECK(classify_thread_rip(modules, 0x1401fffff) == ThreadPickKind::MainExe);
    CHECK(classify_thread_rip(modules, 0x140200000) == ThreadPickKind::NotImage);
    CHECK(classify_thread_rip(modules, 0x7ffd00001000) == ThreadPickKind::System);
    CHECK(classify_thread_rip(modules, 0x7ff600001000) == ThreadPickKind::Engine);
    CHECK(classify_thread_rip(modules, 0x7ff500000100) == ThreadPickKind::Engine);
    CHECK(classify_thread_rip(modules, 0x7ffc00000100) == ThreadPickKind::System);
    CHECK(classify_thread_rip(modules, 0x7ff300000100) == ThreadPickKind::Other);
    CHECK(classify_thread_rip(modules, 0x1234) == ThreadPickKind::NotImage);
    CHECK(thread_pick_acceptable(ThreadPickKind::MainExe));
    CHECK(!thread_pick_acceptable(ThreadPickKind::Engine));
    CHECK(!thread_pick_acceptable(ThreadPickKind::System));
    CHECK(!thread_pick_acceptable(ThreadPickKind::Other));
    CHECK(!thread_pick_acceptable(ThreadPickKind::NotImage));
    const std::string line = hijack_no_thread_error(4, 300, 250, 40, 10, 5010);
    CHECK(line.find("after 5010 ms") != std::string::npos);
    CHECK(line.find("main executable") != std::string::npos);
    CHECK(line.find("300 thread samples") != std::string::npos);
    CHECK(line.find("250 in system/wait modules") != std::string::npos);
    CHECK(line.find("40 in other modules") != std::string::npos);
    CHECK(line.find("10 not in an image") != std::string::npos);
}

TEST(hijack_wait_budget_reads_the_env_and_clamps) {
    using namespace cae::inject;
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", nullptr);
    CHECK(hijack_wait_budget_ms() == 15000);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "nonsense");
    CHECK(hijack_wait_budget_ms() == 15000);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "250");
    CHECK(hijack_wait_budget_ms() == 1000);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "20000");
    CHECK(hijack_wait_budget_ms() == 20000);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "999999");
    CHECK(hijack_wait_budget_ms() == 60000);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", nullptr);
}

TEST(hyperion_memory_scan_and_guard_check) {
    using namespace cae::inject;
    // A private executable page of our own shows up as private exec.
    void* page = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    CHECK(page != nullptr);
    const ScanSummary before = scan_process_memory(GetCurrentProcessId());
    CHECK(before.regions > 0);
    CHECK(before.private_exec >= 1);
    CHECK(before.images >= 1);
    CHECK(image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(page), 0x1000));

    // Every page of the image is checked. A later page marked NO_ACCESS must
    // fail the check even when the first page is still readable.
    void* two_pages = VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    CHECK(two_pages != nullptr);
    if (two_pages) {
        CHECK(image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(two_pages),
                                   0x2000));
        DWORD old_second = 0;
        CHECK(VirtualProtect(static_cast<uint8_t*>(two_pages) + 0x1000, 0x1000, PAGE_NOACCESS,
                             &old_second) != 0);
        uint32_t second_protect = 0;
        CHECK(!image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(two_pages),
                                    0x2000, &second_protect));
        CHECK((second_protect & 0xffu) == kProtNoAccess);
        VirtualFree(two_pages, 0, MEM_RELEASE);
    }

    // Turn it into the Hyperion wipe state: the guard check must refuse it.
    DWORD old = 0;
    CHECK(VirtualProtect(page, 0x1000, PAGE_NOACCESS, &old) != 0);
    uint32_t protect = 0;
    CHECK(!image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(page), 0x1000,
                                &protect));
    CHECK((protect & 0xffu) == kProtNoAccess);
    const ScanSummary after = scan_process_memory(GetCurrentProcessId());
    CHECK(after.no_access >= 1);

    // A freed page and address 0 are never readable.
    VirtualFree(page, 0, MEM_RELEASE);
    CHECK(!image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(page), 0x1000));
    CHECK(!image_still_readable(GetCurrentProcessId(), 0, 0x1000));
    CHECK(!image_still_readable(GetCurrentProcessId(), reinterpret_cast<uint64_t>(page), 0));

    // Suspending watchers in a process with no anti-tamper module is a no-op.
    SuspendedThreads none = suspend_watcher_threads(GetCurrentProcessId());
    CHECK(none.count == 0);
    CHECK(none.handles.empty());
    SuspendedThreads zero = suspend_watcher_threads(0);
    CHECK(zero.count == 0);
    resume_watcher_threads(none);
    CHECK(none.count == 0);
}
