# Round 0.125.0 - VM hooks: hash scan, inline detour and the luau_load log

Date: 2026-12-28. Scope: issue #28 asks for the exec path in three parts:
hash hooks on `luau_load`, `lua_resume` and `luaD_throw` armed at inject
with no hardcoded RVAs and disarmed on unload; a sandboxed `lua_State`
from the hook with a `caesium_exec(source)` export; and an `Exec` message
in the engine. This round ships the first part: the hook module, the
engine wiring that arms it in Player mode and logs every `luau_load`
chunk name and size, and a test suite that proves the scan, the detour
and the restore on a real function. Parts two and three stay open and
are named in `docs/limitations.md`.

## Sources checked

1. **RbxStu-V2, `LuauManager.cpp`** <https://github.com/SecondNewtonLaw/RbxStu-V2/blob/dev/LuauManager.cpp>.
   Public IDA-style signatures for `luau_load` and `luaD_throw` (and
   `lua_resume` is not in that map). The `luau_load` pattern starts
   `48 89 5C 24 ? 48 89 4C 24 ? 55 56 57 41 54 41 55 41 56 41 57 48 81 EC ...`
   and the `luaD_throw` pattern is `48 83 EC ? 44 8B C2 48 8B D1 48 8D 4C 24 ? E8 ...`.
   Both are used as the default fingerprints; the trailing `CC CC CC`
   padding from the original `luaD_throw` pattern is dropped so a build
   with fewer padding bytes still matches.
2. **Luau 0.750 source** <https://github.com/roblox/luau/tree/0.750>.
   `VM/src/ldo.cpp` (`lua_resume`, `luaD_throw`) and `VM/src/lvmload.cpp`
   (`luau_load`) were compiled locally with MSVC 14.44 x64 `/O2` to read
   the real prologues. `lua_resume` starts
   `48 89 74 24 ? 57 48 83 EC ? 49 63 F0 48 8B F9 44 8B C6 E8 ? ? ? ? 85 C0 75 ?`,
   which is the default `lua_resume` fingerprint. `luaD_throw` from the
   same build matches the RbxStu pattern almost byte for byte, which is
   why that one is kept as the default.
3. **Leeksov/roblox-ios-executor** <https://github.com/Leeksov/roblox-ios-executor>.
   "Capture. Hook Roblox's internal `luau_load`; its first arg is a live
   game `lua_State`." Confirms the hook order: `luau_load` first, the
   captured state later. Also notes that Roblox's interpreter uses its
   own internal opcode numbers, so a vendored Luau compiler needs a
   custom `BytecodeEncoder` before its bytecode can run in the game's
   VM. That is the open question for part two.
4. **Luau C API** <https://luau.org/api/>. `luau_load(lua_State*, const char* chunkname, const char* data, size_t size, int env)`,
   `lua_resume(lua_State*, lua_State* from, int narg)` and
   `luaD_throw(lua_State*, int errcode)` signatures, used for the typed
   detours.
5. **Hyperion research in this repo** (`docs/AC_RESEARCH.md`). Executable
   pages are hashed and whitelisted, so a trampoline allocated as a new
   executable page can be seen by the watcher; the hook module keeps the
   trampoline near the target and reports every failure instead of
   pretending the hook is armed. Nothing here claims the hook survives a
   live Hyperion scan; that needs a real session.
6. **MinHook-style inline hooking** (the trampoline model: save the
   overwritten prologue, copy whole instructions, relocate relative
   branches and RIP-relative operands, jump back after the patch). The
   decoder here is a small table-driven x86-64 length decoder written for
   this repo; unknown opcodes fail closed.
7. **sUNC docs** <https://docs.sunc.io>. The 81-name map in
   `docs/SUNC.md` still describes the sandbox; the hooks do not change
   the sUNC count yet.

## What changed

- `src/core/vm_hook.hpp` / `src/core/vm_hook.cpp`:
  - `hash_bytes` (FNV-1a 64-bit), `make_fingerprint` (compiles the
    IDA-style pattern and hashes its fixed bytes), `hash_at` (hashes the
    fixed bytes at a hit).
  - `instruction_length` and the internal `decode_instruction`: one-byte,
    `0F`, `0F 38` and `0F 3A` maps, ModRM/SIB/displacement/immediate
    sizes, REX and legacy prefixes. Unknown opcodes return 0.
  - `VmHook::arm`: walks the module's executable pages with
    `signature::find`, checks the hash at the hit, allocates a trampoline
    near the target (`VirtualAlloc` inside ±1.75 GB), copies whole
    prologue instructions until 14 bytes are covered, relocates rel32
    branches and RIP-relative operands, expands short branches (`7x` to
    `0F 8x rel32`, `EB` to `E9 rel32`), refuses short loop branches, then
    writes `FF 25 00 00 00 00` + the detour address and flushes the
    instruction cache. `disarm` restores the saved bytes and frees the
    trampolines. `original(name)` returns the trampoline.
  - `default_fingerprints`: `luau_load`, `lua_resume`, `luaD_throw`.
  - `fingerprints_from_json`: reads `{"vm_hooks":[{"name","pattern"}]}`
    from `caesium-signatures.json` so a new build can be matched without
    a rebuild.
  - `LuauHooks`: typed detours for the three functions, callbacks, and
    counters (`luau_load_calls`, `lua_resume_calls`, `luaD_throw_calls`,
    `last_script_size`, `last_error_code`, `last_chunk`).
- `src/core/engine.hpp` / `src/core/engine.cpp`: in Player mode the
  engine arms the hooks right after the pipe server is ready, logs
  `vm hook armed: <name> at 0x...` or `vm hook skipped: <name> (<reason>)`,
  logs `vm hook: luau_load <chunk> <size> bytes` for every load, adds a
  `vm_hooks` object to the diagnostics JSON and disarms on stop.
- `src/core/CMakeLists.txt`: adds `vm_hook.cpp` to `caesium-core`.
- `tests/test_vm_hook.cpp` and `tests/CMakeLists.txt`: new `test-vm-hook`
  suite (6 tests): hash and fingerprint compile, the decoder on common
  prologues, arming a hook on a real function, the detour running and
  the original returning the right value through the trampoline, the
  prologue restored on disarm, a wrong hash refused, a missing pattern
  reported and the three default fingerprints.
- Docs: README, `docs/limitations.md`, `docs/architecture.md`,
  `docs/FEATURES.md`, `docs/SUNC.md`, `docs/RELEASE_NOTES.md`,
  `CHANGELOG.md`, version 0.125.0.

## Tests

- Local MSVC 14.44 x64 `/W4 /std:c++20`: `vm_hook.cpp`, `engine.cpp` and
  the test compile with zero warnings; `test-vm-hook` 6/6.
- CI: `test-common` 106/106, `test-ui` 181/181, `test-portable` 59/59,
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6, ctest 7/7.

## What is not done yet

- Part two: a sandboxed `lua_State` from the captured `luau_load` state
  and a `caesium_exec(source)` export. The vendored Luau 0.750 compiler
  emits standard opcode numbers; Roblox's VM uses its own table, so the
  compile step needs a `BytecodeEncoder` before the bytecode can run in
  the game. That needs a live client to verify.
- Part three: the `Exec` message type in `engine.cpp` and the workspace
  side that sends it.
- No live Roblox session was driven here. The hook is verified on a real
  function in the test binary, not in `RobloxPlayerBeta.dll`.
