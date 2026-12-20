#include <windows.h>

#include <cstdio>

// Test target for the injector: a process that owns no window and sleeps
// until killed, so LoadLibraryW has somewhere harmless to land.
int wmain() {
    // A real game process has the Win32 security and CRT DLLs loaded; load
    // them here too so the target is representative of a normal desktop app
    // (a stripped runner process without advapi32 or msvcrt is not).
    LoadLibraryW(L"advapi32.dll");
    LoadLibraryW(L"msvcrt.dll");
    std::printf("inject-target %lu\n", GetCurrentProcessId());
    std::fflush(stdout);
    Sleep(60000);
    return 0;
}
