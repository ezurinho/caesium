#include <windows.h>

// Imported from bcryptprimitives.dll through the generated import library.
extern "C" __declspec(dllimport) BOOL WINAPI ProcessPrng(BYTE* data, SIZE_T size);

// DllMain fills a buffer with ProcessPrng and refuses the load when the
// import was replaced by a stub that always fails. The manual-map test
// forces the advapi32!SystemFunction036 fallback and expects this DllMain
// to return TRUE.
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    BYTE bytes[16] = {};
    if (!ProcessPrng(bytes, sizeof(bytes))) return FALSE;
    for (BYTE byte : bytes) {
        if (byte != 0) return TRUE;
    }
    return FALSE;
}
