// Stand-in for caesium.exe in the update-apply test. When the test sets
// CAESIUM_TEST_OK, the helper writes that file (the ok marker the real app
// writes on start) unless CAESIUM_TEST_SKIP_OK is set, then exits.
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t ok_path[MAX_PATH * 2] = {};
    constexpr DWORD kCapacity = static_cast<DWORD>(sizeof(ok_path) / sizeof(ok_path[0]));
    const DWORD size = GetEnvironmentVariableW(L"CAESIUM_TEST_OK", ok_path, kCapacity);
    if (size == 0 || size >= kCapacity) return 0;
    if (GetEnvironmentVariableW(L"CAESIUM_TEST_SKIP_OK", nullptr, 0) != 0) return 0;
    const HANDLE file = CreateFileW(ok_path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 1;
    const char text[] = "ok\n";
    DWORD written = 0;
    WriteFile(file, text, sizeof(text) - 1, &written, nullptr);
    CloseHandle(file);
    return 0;
}
