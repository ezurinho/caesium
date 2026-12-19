# Attach and in-game read: research notes (2026-12-19)

Status of the attach path in caesium 0.40.0 and what the public sources say about
Hyperion (Roblox's anti-tamper) and about reading the player's DataModel.

## 1. What caesium does today

- Injector (`src/inject/inject.cpp`): `OpenProcess` -> `VirtualAllocEx` ->
  `WriteProcessMemory(path)` -> `CreateRemoteThread(LoadLibraryW)` -> checks the
  module list after the thread returns. If the module is gone the error is
  `the DLL was accepted then unloaded immediately (refused by the game)`.
- The core (`caesium-core.dll`) starts its engine from `DllMain` in a thread,
  opens the named pipe first (`D:\...\pipe\caesium-<pid>`), then brings the
  player bridge up on the first execute or on the first diagnostics request.
- The player bridge (`src/core/player_bridge.cpp`) runs inside the client
  process and reads its own memory with `ReadProcessMemory(GetCurrentProcess())`.

## 2. Why `LoadLibraryW` fails against current builds

Several public sources agree that remote `LoadLibraryW` no longer survives the
client's anti-tamper:

- `wisnurafi/senator-exctr` (README, 2026): the remote thread is killed before
  `LdrLoadDll` returns (`NTSTATUS 0xC000071C`, `STATUS_INVALID_THREAD`); the same
  loader DLL runs fine in `winver.exe`. The author says manual mapping bypasses
  it because no LDR notification fires for a foreign image.
- `BBRenxo/renzbase` (README, 2026): `Loader.exe` works; the "Oracle-based
  Hyperion-bypass" injector works on some versions and crashes others.
- `thorioum.net` (2025, manual map for Roblox): code can be mapped, but Hyperion
  wipes the allocation soon after; the author had to add persistence work.
- `kytech.cloud` (Byfron/Hyperion explained, 2026): module scans, behavioural
  hooks and `NtQuerySystemInformation` enumeration run in user mode (ring 3).
- Roblox's own devforum and executor trackers (YuB-X changelog 2026-11) show
  clients and executors still iterating every few weeks: there is no stable
  documented fix, only a race between the loader and the anti-tamper.
- `nexusguard.fr` (2026): Hyperion does not make injection impossible, but
  every client-side method is a moving target.

Conclusion: a `LoadLibraryW`-based attach will keep failing on protected builds.
A real attempt needs a manual mapper (no LDR entry) plus persistence, or an
external read-only path that never loads code into the client.

## 3. What was changed in this round

- Injector: `inject()` now retries the whole `LoadLibraryW` attempt up to three
  times, 250 ms apart, when the client unloads the module or refuses the remote
  thread. Access denied / missing DLL are final and are not retried. This helps
  when the unload is a timing race, and does not pretend to be a bypass.
- Player bridge: the memory reader is real now (see next section). The offsets
  table for the running build (`FakeDataModel.Pointer`, `RealDataModel`,
  `PlaceId`, `GameId`, `Instance.*`, `Player.LocalPlayer`) is used to read the
  DataModel, the `Players` service and the local player's name out of the
  player's own process. Tested against a fake memory image with the live
  offsets (`tests/test_common.cpp`).

## 4. Reading the DataModel with live offsets

Offsets for `version-c1f9d027352b4852` (0.751.0.7511602, rbxoffsets.com):

| Key | Value |
| --- | --- |
| `FakeDataModel.Pointer` | 155243344 (RVA in `RobloxPlayerBeta.dll`) |
| `FakeDataModel.RealDataModel` | 504 |
| `DataModel.PlaceId` | 424 |
| `DataModel.GameId` | 416 |
| `Player.LocalPlayer` | 280 |
| `Instance.ChildrenStart` / `ChildrenEnd` | 112 / 8 |
| `Instance.Name` | 0 |
| `Workspace.CurrentCamera` | 1232 |

Chain used by `src/common/player_memory.hpp`:

```
module_base + FakeDataModel.Pointer -> FakeDataModel*
FakeDataModel* + RealDataModel      -> DataModel*
DataModel* + PlaceId / GameId       -> int32 ids
DataModel* + ChildrenStart { begin, begin + ChildrenEnd } -> child pointers
child + Name == "Players"           -> Players*
Players* + LocalPlayer              -> LocalPlayer*
LocalPlayer* + Name                 -> player name
```

All pointers are checked for user-mode canonical range and alignment; the
children walk is capped at 8192 entries. A null FakeDataModel reads as
"not in a game yet"; PlaceId/GameId both 0 reads as "still joining".

## 5. What is still missing (honest)

- Calling Roblox's script context from the injected module is not implemented;
  `PlayerBridge::execute` still refuses with a clear message. sUNC in a real
  game cannot pass until that exists.
- Manual mapping is now implemented (`src/inject/pe_map.*`,
  `src/inject/manual_map.*`): PE32+ headers/sections are laid out by hand,
  DIR64 relocations applied to the real base, imports resolved against the
  target (every imported DLL is loaded in the target through a remote
  `LoadLibraryW` stub first, so CRT DLLs missing from a small host process are
  present; a differing ASLR base is corrected by the base delta), TLS callbacks
  run before `DllMain(base, DLL_PROCESS_ATTACH, nullptr)`. The mapped module has
  no loader entry (`module_loaded` is false by design). Policy:
  `CAESIUM_INJECT_MODE=manual` forces it; the auto path tries `LoadLibraryW`
  first and switches to manual mapping only when the client reports "the DLL
  was accepted then unloaded immediately" (Hyperion); `loadlibrary` disables it.
  `test-inject` proves a manual-mapped core answers the pipe and runs a script
  in `inject-target.exe` (a host that does not even have MSVCP140 loaded), plus
  unit tests for PE parsing, relocations, imports and fail-closed cases. The
  core still has no `__declspec(thread)` variables of its own; a module with
  TLS data would need loader TLS registration (not implemented).
- The offsets table also has `Workspace.CurrentCamera`, `Parent` and
  `CurrentCamera` values loaded but not yet consumed.
- None of this was exercised against a live Roblox client in this session.

## Sources

- https://github.com/wisnurafi/senator-exctr
- https://github.com/BBRenxo/renzbase
- https://thorioum.net/blog/robloxhyp1
- https://kytech.cloud/blog/byfron-hyperion-roblox-anticheat
- https://nexusguard.fr/en/guides/detection-executor-roblox
- https://yub-x.org/changelog.html
- https://rbxoffsets.com/api/v1/windows/offsets/version-c1f9d027352b4852/json

## 6. Update 2026-12-19: Hyperion guard helpers (0.44.0)

See `docs/AC_RESEARCH.md` for the full research. Added:

- `src/inject/hyperion_guard.*`: memory scan (`VirtualQueryEx`, counts private
  executable, `NO_ACCESS` and guard regions), post-map check that the mapped
  image was not turned `NO_ACCESS` by the game, and watcher-thread pause
  (threads starting inside `RobloxPlayerBeta.dll`/Hyperion are suspended
  during the map, resumed after).
- `inject()` now runs a strategy chain from `CAESIUM_INJECT_MODE`: auto =
  LoadLibraryW -> manual map -> manual map with watchers paused;
  `manual-suspend` runs only the paused manual map. A wiped image fails with
  `the mapped image was marked NO_ACCESS by the game after DllMain (guard
  0x001, Hyperion page guard)`; `is_retryable_inject_error` retries it.
- `tests/test_hyperion_guard.cpp` (5 tests): classification, summary line,
  watcher module names, strategy chain, live scan + guard refusal.
- Still not done: script context (`luau_load`/`lua_pcall` anchors, senator
  pattern), PoolParty `TP_DIRECT` trigger, kernel work.
