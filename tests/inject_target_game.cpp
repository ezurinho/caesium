#include <windows.h>

#include <cstdio>
#include <cstdlib>

// Protected-target stand-in used by the manual-map test. It runs under the
// name RobloxPlayerBeta.exe, so the injector takes the Hyperion path (no
// CreateRemoteThread: the mapped entry must run on a hijacked thread of this
// executable). Most of the time its threads wait in ntdll (the main thread in
// Sleep, the worker in Sleep between bursts); during each burst the worker
// executes code in the main module, which is the window the polling hijack
// has to catch.

namespace {
volatile long long g_spin = 0;

__declspec(noinline) void spin_in_main_module() {
    const ULONGLONG until = GetTickCount64() + 120;
    long long value = g_spin;
    while (GetTickCount64() < until) {
        for (int i = 0; i < 20000; ++i) {
            value = value * 6364136223846793005LL + 1442695040888963407LL;
        }
    }
    g_spin = value;
}

DWORD WINAPI worker_thread(LPVOID) {
    // CAESIUM_TARGET_DELAY_MS makes the worker wait in ntdll first, which
    // models a client that is still loading when the injector starts.
    char delay_text[16] = {};
    if (GetEnvironmentVariableA("CAESIUM_TARGET_DELAY_MS", delay_text, sizeof(delay_text)) > 0) {
        const unsigned long delay = std::strtoul(delay_text, nullptr, 10);
        if (delay > 0) Sleep(delay > 60000 ? 60000 : delay);
    }
    for (int i = 0; i < 400; ++i) {
        spin_in_main_module();
        Sleep(50);
    }
    return 0;
}
}  // namespace

int wmain() {
    HANDLE worker = CreateThread(nullptr, 0, worker_thread, nullptr, 0, nullptr);
    if (worker) CloseHandle(worker);
    std::printf("inject-target-game %lu\n", GetCurrentProcessId());
    std::fflush(stdout);
    Sleep(90000);
    return 0;
}
