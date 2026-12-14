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
    auto* engine = new cae::Engine();
    std::string error;
    if (!engine->initialize(error)) {
        delete engine;
        g_started = 0;
        return 0;
    }
    g_engine = engine;
    std::thread([engine] { engine->run(); }).detach();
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
