#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cae::inject {

// Manual mapping: maps the DLL into another process without LoadLibrary, so
// the module never appears in the loader's module list (the client's
// anti-tamper unloads LoadLibrary'd modules and kills the load thread).
// x64 only. Imports are resolved against modules already loaded in the target
// (module snapshot / PEB loader lists) by base + RVA. A module that is absent
// from the target (MSVCP140, VCRUNTIME140, ucrtbase, winhttp, bcrypt, ...) is
// never loaded through LoadLibraryW in the target: its PE is mapped from
// System32 into the target (relocated, imports resolved the same way, DllMain
// run) and the export resolves by RVA. No fail-closed stub replaces an import
// the core needs; an import that cannot be resolved fails with a readable
// error naming the module and the reason. Relocations are applied to the real
// base, TLS callbacks run before DllMain, and the image entry point is called
// with (base, DLL_PROCESS_ATTACH, nullptr). Bounded: PE size, section count,
// import counts and recursion depth are capped. A manually mapped module is
// not visible to module_loaded().
// `mapped_base_out` and `mapped_size_out` (optional) get the remote base
// and size of the mapped image. The caller can then check that the
// anti-tamper did not wipe it. `call_in_flight` (optional) is set when a
// remote or hijacked call is still running after its wait window. The
// image is left mapped on purpose and the caller must not map the core
// again.
bool manual_inject(uint32_t pid, const std::wstring& dll_path, std::string& error,
                   uint64_t* mapped_base_out = nullptr, uint64_t* mapped_size_out = nullptr,
                   bool* call_in_flight = nullptr);

// True when manual mapping is allowed for this process. Reads
// CAESIUM_INJECT_MODE: "loadlibrary" disables it, "manual" forces it,
// anything else keeps the auto policy (manual map after LoadLibrary is
// unloaded immediately).
bool manual_map_allowed();
// True when CAESIUM_INJECT_MODE=manual asks for manual mapping first.
bool manual_map_forced();

// ---------------------------------------------------------------------------
// Thread hijack policy (0.88.0).
//
// Hyperion terminates remote threads that start in private memory with
// 0xC000071C (STATUS_INVALID_THREAD), so manually mapped code has to run on a
// suspended thread of the game itself. Teardowns of current Hyperion builds
// (blog.nestra.tech, reverse-engineering-hyperion-selective-thread-spawning;
// unknowncheats.me/forum/roblox/753379) only hijack a thread whose suspended
// RIP is inside the game's own modules: most of a game's threads sit in ntdll
// wait stubs, and hijacking those strands the process. The policy below is
// pure so the unit tests cover it without a live client.

// One module loaded in the target, in EnumProcessModulesEx order (index 0 is
// the main executable). `name` is the lowercased file name.
struct TargetModuleInfo {
    std::string name;
    uint64_t base = 0;
    uint64_t size = 0;
};

enum class ThreadPickKind {
    NotImage,  // RIP not inside any loaded module (private memory, mapped stub)
    System,    // ntdll/wow64/CRT/system wait module: never hijack
    Other,     // loaded module that is not part of the game engine
    Engine,    // RobloxPlayerBeta.dll, a Roblox module, Hyperion or Byfron
    MainExe,   // inside the target's main executable (modules[0])
};

// Classifies a suspended thread's RIP against the target's module ranges.
ThreadPickKind classify_thread_rip(const std::vector<TargetModuleInfo>& modules, uint64_t rip);

// 0.100.0: only MainExe is safe. Engine covers RobloxPlayerBeta.dll,
// Hyperion and Byfron, whose threads run the anti-tamper checks; hijacking
// one of them (or an ntdll wait) crashes or freezes the client.
bool thread_pick_acceptable(ThreadPickKind kind);

// How long the hijack pass waits for a thread parked in the main
// executable: CAESIUM_HIJACK_WAIT_MS clamped to 1000..60000, default 15000.
uint64_t hijack_wait_budget_ms();

// True when the pid's first module is RobloxPlayerBeta.exe or RobloxPlayer.exe
// (same rule as the injector's protected-target detection).
bool protected_target_pid(uint32_t pid);

// Diagnostic line for the "no thread parked in the main executable" failure.
std::string hijack_no_thread_error(int passes, int threads_seen, int system_seen, int other_seen,
                                   int not_image_seen, uint64_t waited_ms);

// Lowercased file name of a module path: "C:\\Windows\\System32\\BCrypt.dll" ->
// "bcrypt.dll". Accepts both slash kinds. Used to match module names against
// the target's module list and the protected-DLL table.
std::string module_name_lower(const std::string& path);

// True for DLLs the injector must never ask the target to load through
// LoadLibraryW: Hyperion hooks LdrLoadDll and refuses them. When one of these
// is missing from the target the mapper resolves the exports from the module
// the target already has, uses a safe stub, or fails with a clear error.
// bcrypt.dll (CNG) and ncrypt.dll are handled this way, as are core system
// modules a game process already maps (ntdll, kernel32, kernelbase, user32,
// advapi32, winhttp, ucrtbase and the API-set CRT names).
bool is_protected_system_module(const std::string& module);

// True when a module absent from the target can be mapped from its System32
// PE: the file exists in System32 and it is not one of the desktop/UI stacks
// (user32, gdi32, ole32, d3d*, ...) or a core loader module. MSVCP140.dll,
// VCRUNTIME140*.dll, ucrtbase.dll, winhttp.dll, bcrypt.dll and other runtime
// and system libraries return true.
bool is_map_candidate(const std::string& module);

// Base address of `module` (name only, case-insensitive) already loaded in the
// target, or 0. Merges the Toolhelp snapshot, the three PEB loader lists
// (InLoadOrder, InMemoryOrder, InInitializationOrder) and the Psapi module
// list with ReadProcessMemory. Never loads anything.
uint64_t remote_module_base(void* process, uint32_t pid, const std::string& module);

// Absolute address of an export of a module already mapped in the target at
// `base`: reads the DOS/NT headers and the export directory inside the target
// process, binary-searches AddressOfNames by the exact import string (or the
// ordinal), and follows forwarded exports to the module the target has
// loaded. Never loads or maps anything. Returns 0 when not exported.
uint64_t remote_loaded_export(void* process, uint32_t pid, uint64_t base, const std::string& name,
                              bool by_ordinal, uint16_t ordinal);

// Scans every module loaded in the target for an export with this exact name
// (or ordinal) and returns its address; `found_in` receives the module file
// name that exports it. Used before any System32 mapping is considered.
uint64_t scan_loaded_export_in_target(void* process, uint32_t pid, const std::string& name,
                                      bool by_ordinal, uint16_t ordinal, std::string& found_in);

// Host DLL for an API-set contract name (api-ms-win-crt-* -> ucrtbase.dll,
// api-ms-win-core-* -> kernelbase.dll, ...). Empty for non API-set names.
// Used to resolve api-ms-win-* imports in the target without loading the
// contract name there.
std::string api_set_host(const std::string& module);

// Safe import stub for bcrypt.dll when it is not loaded in the target.
// 1 = success no-op (STATUS_SUCCESS), 2 = fail closed (STATUS_UNSUCCESSFUL),
// 0 = no stub, the import must resolve to a real export.
int bcrypt_stub_kind(const std::string& name);

// Safe import stub for any other module that is absent from the target (e.g.
// winhttp.dll): 1 = success no-op for cleanup/release calls (Destroy*, Free*,
// Close*, Release*, Delete*, ...), 2 = fail closed for everything else. The
// mapper never aborts because the target refused to load a DLL.
int generic_stub_kind(const std::string& name);

// Offsets used to read the x64 PEB loader list from another process; exposed
// for tests (all relative to PebBaseAddress or an LDR_DATA_TABLE_ENTRY).
struct PebOffsets {
    static constexpr uint64_t kPebLdr = 0x18;
    static constexpr uint64_t kLdrInLoadOrder = 0x10;
    static constexpr uint64_t kEntryDllBase = 0x30;
    static constexpr uint64_t kEntryBaseName = 0x58;
    static constexpr uint64_t kUnicodeBuffer = 0x08;
};

}  // namespace cae::inject
