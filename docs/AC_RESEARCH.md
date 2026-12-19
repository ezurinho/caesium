# Hyperion (Byfron) and caesium: anti-tamper research (2026-12-19)

Target build: Roblox `version-c1f9d027352b4852` (0.751.0.7511602, live on
2026-12-19). Previous build: `version-43c2aca1168645f1`. This file lists what
the public sources say about Hyperion, what caesium implements because of it,
and what still needs a real Roblox session or a different class of technique.

## 1. How Hyperion stops injection (public sources)

- **Inline hooks in ntdll / KERNELBASE.** thorioum.net/blog/robloxhyp1 (2025)
  found ~40 inline hooks placed by Roblox in `ntdll.dll` and a couple in
  `KERNELBASE.dll`, jumping into Hyperion; the same post says Roblox did not
  kill the injected thread directly: it found the executable memory and
  changed its protection to `NO_ACCESS`, so the thread failed on its next
  instruction.
- **Per-page whitelist.** Same post: executable pages (`0x1000`) are hashed and
  compared against a whitelist (`std::unordered_map`); non-whitelisted pages
  lose execute/read access. The author notes Hyperion later hardened the
  whitelist and obfuscated those functions.
- **Thread creation control.** blog.nestra.tech (2025) and unknowncheats
  (2024) reverse the `LdrInitializeThunk` instrumentation callback: new
  threads are matched against known start addresses (client image, whitelisted
  modules) and terminated with `STATUS_INVALID_THREAD` (`0xC000071C`) or
  `STATUS_THREAD_NOT_IN_PROCESS` (`0xC000012A`) when outside.
  `thorioum.net/blog/robloxmmap` (2025) suspends the watcher threads whose
  start address is inside `RobloxPlayerBeta.dll` / the Byfron module for the
  duration of the map so the allocation stays executable.
- **Memory scan.** wearedevs.net/forum/t/38040 (2026): Hyperion scans for
  non-whitelisted pages with `NtQueryVirtualMemory`; a usermode DLL has to
  whitelist its pages or work around the mechanism with instrumentation
  callbacks. Another reply notes page whitelisting is close to impossible from
  usermode without a code-signing certificate, while private builds "abuse a
  few things".
- **Manual map of a loader.** github.com/wisnurafi/senator-exctr (2026): a
  small loader DLL is manually mapped; it resolves `luaL_newstate`,
  `luau_load` and `lua_pcall` by string-anchor XREF and runs bytecode in a
  fresh, isolated `lua_State`. That state does not see `game`/`Players` yet.
- **PoolParty-like execution.** zypherion.tech/blogs/isaeva (2026) and
  github.com/SafeBreach-Labs/PoolParty: the injector finds the target's
  thread-pool I/O completion port through a handle walk, writes a `TP_DIRECT`
  work item and queues it with `ZwSetIoCompletion`, so a worker thread of the
  target runs the callback without `CreateRemoteThread`. Elastic's
  SADBRIDGE/GOSAR writeup is the malware side of the same idea.
- **Current split (2026-10).** chris5313.github.io/posts/dissecting-hyperion-emulator:
  `RobloxPlayerBeta.exe` is the client (~150 MB) and `RobloxPlayerBeta.dll` is
  the ~37 MB Hyperion module whose only export `run` boots the supervisor.
  That is why caesium treats `RobloxPlayerBeta.dll` as the watcher module.

## 2. What caesium implements because of it

All in `src/inject/`:

- **Strategy chain (`inject/hyperion_guard.*`, `inject.cpp`).**
  `CAESIUM_INJECT_MODE` (empty/`auto`, `loadlibrary`, `manual`,
  `manual-suspend`) picks the chain. Auto: `LoadLibraryW` with the unload
  retry, then manual map, then manual map with the watcher threads paused.
  The first strategy that survives wins; access denied / missing file stop
  immediately with the readable hint.
- **Post-map guard check.** After `DllMain` the injector sleeps 180 ms (60 ms
  in the paused strategy) and queries the mapped page with `VirtualQueryEx`.
  If Hyperion turned it to `PAGE_NOACCESS` or `PAGE_GUARD`, the attach fails
  with `the mapped image was marked NO_ACCESS by the game after DllMain (guard
  0x001, Hyperion page guard)` instead of reporting a success that will fail
  later on the pipe. `is_retryable_inject_error` now retries unload and
  `NO_ACCESS` errors so the auto-attach loop can try again.
- **Memory scan (`scan_process_memory`, `scan_line`).** Bounded
  `VirtualQueryEx` walk (200000 regions) counting images, private executable
  pages, `PAGE_NOACCESS` regions and guard pages. Pure classification
  (`classify_region`, `add_region`, `scan_line`) is unit tested with synthetic
  regions; the live test checks a real `PAGE_EXECUTE_READWRITE` page, turns it
  to `PAGE_NOACCESS` and sees the guard check refuse it.
- **Watcher-thread pause (`suspend_watcher_threads`,
  `resume_watcher_threads`).** Enumerates the target's modules with
  `EnumProcessModules`; if none matches `RobloxPlayerBeta.dll`/`RobloxPlayerBeta.exe`
  or contains `hyperion`, nothing is touched (safe no-op for test hosts and
  non-Roblox processes). Otherwise threads whose start address
  (`NtQueryInformationThread(9)`) falls inside those modules are suspended for
  the map and resumed afterwards. This is the Charon/thorioum race, not a
  bypass: it only widens the window during which the page is executable.
- **Manual mapping** (0.42.0) still maps the core with no loader entry, so no
  LDR notification fires; `LoadLibraryW` remains the first try in auto mode.

## 3. What is NOT solved (honest)

- **No Roblox session here.** The 0.42/0.43 builds were never injected into a
  live client in this workspace (no visible window, no injection into the
  user's running game). Whether Hyperion still discards a manually mapped
  image on 0.751.0.7511602 is unknown; the guard check now tells the user
  exactly when it happens.
- **`LoadLibraryW` is watched.** In auto mode the first strategy will keep
  failing on protected builds; the value is the fallback chain and the clear
  message.
- **Script context / execution.** The bridge reads the DataModel with live
  offsets. Running Luau inside Roblox's own state needs the senator pattern
  (loader resolving `luau_load`/`lua_pcall` by string anchors and using the
  game's `lua_State`/env) or a `TP_DIRECT`/PoolParty trigger to get worker
  threads of the target itself to run the loader. Neither is implemented.
  sUNC in a real game cannot pass before that; the sandbox name-check report
  is not the official test.
- **Page whitelisting and instrumentation callbacks** are the two documented
  usermode routes (wearedevs, dx9.uk); both need per-build hashing or
  `KiUserExceptionDispatcher`/`LdrInitializeThunk` handling inside the target,
  which is a larger reverse-engineering job against the current Hyperion
  build.
- **Kernel driver** (PoolParty needs handle duplication; some executors go
  ring 0) is outside caesium's usermode design.

## 4. Next steps if the manual map is still wiped in game

1. Run `caesium.exe` with `CAESIUM_INJECT_MODE=manual-suspend` and read the
   guard line: NO_ACCESS right after `DllMain` means the whitelist scan won;
   a clean check followed by a pipe timeout means the thread was killed
   (`STATUS_INVALID_THREAD`) instead.
2. Try the senator-exctr pattern: map a tiny loader DLL instead of the whole
   core, then let that loader map the core or resolve `luau_load`/`lua_pcall`
   by anchors inside `RobloxPlayerBeta.dll`.
3. PoolParty variant 7 (`TP_DIRECT` + `ZwSetIoCompletion` on the client's
   pool IOCP) to run the loader on a client worker thread rather than a new
   thread.
4. Only after a surviving loader: script context (`game.PlaceId`,
   `Players.LocalPlayer`, `HttpPost`) and the official sUNC test.

## 5. Sources

- https://www.thorioum.net/blog/robloxhyp1
- https://www.thorioum.net/blog/robloxmmap
- https://github.com/Thorioum/Charon
- https://wearedevs.net/forum/t/38040
- https://github.com/wisnurafi/senator-exctr
- https://zypherion.tech/blogs/isaeva
- https://github.com/SafeBreach-Labs/PoolParty
- https://www.elastic.co/security-labs/threat-command/under-the-sadbridge-with-gosar
- https://blog.nestra.tech/reverse-engineering-hyperion-selective-thread-spawning/
- https://www.unknowncheats.me/forum/anti-cheat-research/669481-hyperion-analysis-roblox-anti-tamper.html
- https://dx9.uk/posts/wave-roblox-reveral
- https://chris5313.github.io/posts/dissecting-hyperion-emulator
- https://github.com/sophiedacat/reversing/tree/main/roblox
