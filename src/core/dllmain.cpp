#include <windows.h>

#include "core/exports.h"

namespace {

// Raw kernel32-only trace used while the CRT or the sandbox is not ready yet.
// A mapped core whose worker thread dies before Engine::initialize() leaves no
// engine log behind; this file tells the host and CI exactly where it stopped.
void boot_trace(const char* text) {
    wchar_t temp[MAX_PATH] = {};
    const DWORD n = GetTempPathW(MAX_PATH, temp);
    if (n == 0 || n >= MAX_PATH) return;
    wchar_t name[64] = L"caesium-";
    size_t len = 8;
    wchar_t digits[24] = {};
    int count = 0;
    DWORD pid = GetCurrentProcessId();
    do {
        digits[count++] = static_cast<wchar_t>(L'0' + (pid % 10));
        pid /= 10;
    } while (pid != 0 && count < 24);
    while (count > 0) name[len++] = digits[--count];
    const wchar_t* suffix = L"-boot.log";
    for (size_t i = 0; suffix[i] != 0; ++i) name[len++] = suffix[i];
    name[len] = 0;
    wchar_t path[MAX_PATH * 2] = {};
    size_t p = 0;
    for (; temp[p] != 0 && p < MAX_PATH * 2 - 64; ++p) path[p] = temp[p];
    for (size_t i = 0; i <= len && p < MAX_PATH * 2 - 2; ++i, ++p) path[p] = name[i];
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    SetFilePointer(file, 0, nullptr, FILE_END);
    char line[160] = {};
    size_t at = 0;
    for (; text[at] != 0 && at < sizeof(line) - 4; ++at) line[at] = text[at];
    line[at++] = '\n';
    DWORD written = 0;
    WriteFile(file, line, static_cast<DWORD>(at), &written, nullptr);
    CloseHandle(file);
}

void boot_trace_code(const char* what, DWORD code) {
    char line[160] = {};
    size_t at = 0;
    for (; what[at] != 0 && at < sizeof(line) - 32; ++at) line[at] = what[at];
    const char* hex = "0123456789abcdef";
    line[at++] = ' ';
    line[at++] = '0';
    line[at++] = 'x';
    for (int shift = 28; shift >= 0; shift -= 4) line[at++] = hex[(code >> shift) & 0xF];
    line[at] = 0;
    boot_trace(line);
}

DWORD WINAPI boot(LPVOID) {
    boot_trace("boot: thread entered");
    DWORD code = 0;
    __try {
        const int started = CaesiumStart();
        boot_trace(started ? "boot: CaesiumStart ok" : "boot: CaesiumStart failed");
    } __except (code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        boot_trace_code("boot: exception in CaesiumStart", code);
    }
    return 0;
}

} // namespace

void cae_boot_trace(const char* text) { boot_trace(text); }

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        // Loading happens under the loader lock: spawn the engine and return
        // immediately. CaesiumStart keeps its own single-start guard, so a
        // host that also calls it explicitly does not create a second engine.
        boot_trace("dllmain: attach");
        DisableThreadLibraryCalls(module);
        SetLastError(0);
        HANDLE thread = CreateThread(nullptr, 0, &boot, nullptr, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
            boot_trace("dllmain: thread created");
        } else {
            boot_trace_code("dllmain: CreateThread failed", GetLastError());
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        CaesiumShutdown();
    }
    return TRUE;
}
