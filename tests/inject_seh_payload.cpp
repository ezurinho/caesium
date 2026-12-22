#include <windows.h>

// Tiny DLL mapped by manual_inject in the SEH/unwind test. Its DllMain raises
// a structured exception inside a noinline function of the mapped image and
// handles it with __except. A manually mapped module is not in the loader's
// module list, so the unwind only works when the injector registered the
// image's .pdata directory with RtlAddFunctionTable; without it the target
// fails fast and the test fails.

namespace {
__declspec(noinline) int raise_and_handle(int value) {
    __try {
        if (value > 0) RaiseException(0xE06D7363u, 0, 0, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return value * 2;
    }
    return -1;
}
}  // namespace

BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        return raise_and_handle(21) == 42 ? TRUE : FALSE;
    }
    return TRUE;
}
