#pragma once

#include <cstdint>
#include <string>

namespace cae::inject {

// Manual mapping: maps the DLL into another process without LoadLibrary, so
// the module never appears in the loader's module list (the client's
// anti-tamper unloads LoadLibrary'd modules and kills the load thread).
// x64 only. Imports are resolved against modules loaded in the target through
// LoadLibraryW/GetProcAddress of the target (loaded on demand), relocations
// are applied to the real base, TLS callbacks run before DllMain, and the
// image entry point is called with (base, DLL_PROCESS_ATTACH, nullptr).
// Bounded: PE size, section count and import counts are capped, unsupported
// relocation types and unresolved imports fail closed with a readable error.
// A manually mapped module is not visible to module_loaded().
// `mapped_base_out` (optional) receives the remote base of the mapped image so
// the caller can check afterwards that the anti-tamper did not wipe it.
bool manual_inject(uint32_t pid, const std::wstring& dll_path, std::string& error,
                   uint64_t* mapped_base_out = nullptr);

// True when manual mapping is allowed for this process. Reads
// CAESIUM_INJECT_MODE: "loadlibrary" disables it, "manual" forces it,
// anything else keeps the auto policy (manual map after LoadLibrary is
// unloaded immediately).
bool manual_map_allowed();
// True when CAESIUM_INJECT_MODE=manual asks for manual mapping first.
bool manual_map_forced();

}  // namespace cae::inject
