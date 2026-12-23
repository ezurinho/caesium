#include <windows.h>

#include <cstdio>

// Thread-pool stand-in for the 0.109.0 pool callback path. It owns a real
// Windows thread pool with a worker that waits in ntdll between work items,
// and no thread ever runs inside the main module: the main thread sleeps in
// ntdll and the pool worker waits in ntdll. The hijack path cannot find a
// main-module RIP here, so a successful inject proves the TP_DIRECT packet
// ran the call on a pool worker.

namespace {

VOID CALLBACK short_work(PTP_CALLBACK_INSTANCE, PVOID, PTP_WORK) {
    Sleep(100);
}

}  // namespace

int wmain() {
    PTP_WORK work = CreateThreadpoolWork(short_work, nullptr, nullptr);
    if (work) {
        SubmitThreadpoolWork(work);
        WaitForThreadpoolWorkCallbacks(work, FALSE);
        CloseThreadpoolWork(work);
    }
    std::printf("inject-target-pool %lu\n", GetCurrentProcessId());
    std::fflush(stdout);
    Sleep(90000);
    return 0;
}
