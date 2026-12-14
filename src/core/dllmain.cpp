#include <windows.h>

#include "core/exports.h"

namespace {

DWORD WINAPI boot(LPVOID) {
    CaesiumStart();
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        // Loading happens under the loader lock: spawn the engine and return
        // immediately. CaesiumStart keeps its own single-start guard, so a
        // host that also calls it explicitly does not create a second engine.
        DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, &boot, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    } else if (reason == DLL_PROCESS_DETACH) {
        CaesiumShutdown();
    }
    return TRUE;
}
