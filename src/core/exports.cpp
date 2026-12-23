#include "core/exports.h"

#include "core/engine.hpp"
#include "common/pipe.hpp"

#include <atomic>
#include <cstring>

namespace {
cae::Engine* g_engine = nullptr;
std::atomic<int> g_started{0};
HANDLE g_worker = nullptr;

DWORD WINAPI engine_loop(LPVOID raw) {
    cae_boot_trace("engine: run enter");
    static_cast<cae::Engine*>(raw)->run();
    cae_boot_trace("engine: run exit");
    return 0;
}
}

CAESIUM_API int CaesiumStart() {
    if (g_started.exchange(1) != 0) return 1;
    cae::pipe::g_pipe_trace = &cae_boot_trace;
    cae_boot_trace("start: new Engine");
    auto* engine = new cae::Engine();
    cae_boot_trace("start: initialize");
    std::string error;
    if (!engine->initialize(error)) {
        cae_boot_trace("start: initialize failed");
        delete engine;
        g_started = 0;
        return 0;
    }
    cae_boot_trace("start: initialize ok, create engine thread");
    g_engine = engine;
    // Plain CreateThread, not std::thread: the C++ thread proxy lives in the
    // mapped MSVCP140 and its CRT start gave no worker on Windows Server 2025.
    SetLastError(0);
    HANDLE worker = CreateThread(nullptr, 0, &engine_loop, engine, 0, nullptr);
    if (worker) {
        g_worker = worker;
        cae_boot_trace("start: engine thread created");
    } else {
        cae_boot_trace("start: CreateThread failed");
    }
    return 1;
}

CAESIUM_API const char* CaesiumVersion() { return CAESIUM_VERSION; }

CAESIUM_API int CaesiumDiagnostics(char* buffer, int capacity) {
    if (!g_engine || !buffer || capacity <= 0) return -1;
    const std::string text = "{\"version\":\"" + std::string(CAESIUM_VERSION) + "\"}";
    const int needed = static_cast<int>(text.size() + 1);
    const int copied = needed > capacity ? capacity - 1 : needed - 1;
    std::memcpy(buffer, text.data(), static_cast<size_t>(copied));
    buffer[copied] = '\0';
    return needed;
}

CAESIUM_API void CaesiumShutdown() {
    if (g_engine) g_engine->request_stop();
    // Wait for the engine thread before returning: a host that unloads the
    // DLL right after this call would otherwise pull the code out from under
    // a thread that is still leaving run() and crash with an access violation.
    if (g_worker) {
        WaitForSingleObject(g_worker, 2000);
        CloseHandle(g_worker);
        g_worker = nullptr;
    }
}
