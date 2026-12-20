#include "core/exports.h"

#include "core/engine.hpp"

#include <atomic>
#include <cstring>
#include <thread>

namespace {
cae::Engine* g_engine = nullptr;
std::atomic<int> g_started{0};
}

CAESIUM_API int CaesiumStart() {
    if (g_started.exchange(1) != 0) return 1;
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
    cae_boot_trace("start: initialize ok, create std::thread");
    g_engine = engine;
    std::thread([engine] { engine->run(); }).detach();
    cae_boot_trace("start: thread launched");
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
}
