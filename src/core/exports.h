#pragma once

#ifdef CAESIUM_CORE_EXPORTS
#define CAESIUM_API extern "C" __declspec(dllexport)
#else
#define CAESIUM_API extern "C" __declspec(dllimport)
#endif

CAESIUM_API int CaesiumStart();
CAESIUM_API const char* CaesiumVersion();
CAESIUM_API int CaesiumDiagnostics(char* buffer, int capacity);
CAESIUM_API void CaesiumShutdown();
void cae_boot_trace(const char* text);
