#include <windows.h>

// Bare test target: statically linked CRT, no GUI libraries, no network
// libraries. A running process like this has only ntdll, kernel32 and
// kernelbase loaded, which is what the Roblox Player looks like to the
// manual mapper for the C++ runtime (no MSVCP140, VCRUNTIME140, ucrtbase,
// winhttp or bcrypt). The mapper has to map all of them from System32.
int wmain() {
    Sleep(60000);
    return 0;
}
