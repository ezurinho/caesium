#include <windows.h>

#include <cstdio>

// Test target for the injector: a process that owns no window and sleeps
// until killed, so LoadLibraryW has somewhere harmless to land.
int wmain() {
    std::printf("inject-target %lu\n", GetCurrentProcessId());
    std::fflush(stdout);
    Sleep(60000);
    return 0;
}
