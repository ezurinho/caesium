# Round 0.100.0 - Hyperion thread kill (0xC000071C) and hijack thread selection

Date: 2026-12-22. Scope: follow-up on the field error `inject failed: manual map
(manual) failed: remote thread was killed by the game (exit 0xC000071C); hijack: no
game thread was parked inside the main module`. The exit code in the report is
`0xC000071C` (`STATUS_INVALID_THREAD`), not `0xC00007C`. No live Roblox client was
driven by this machine.

## Sources checked

1. **Atrexus / Nestra - "Reverse Engineering Hyperion: Selective Thread Spawning"**
   https://web.archive.org/web/20251129150143id_/https://blog.nestra.tech/reverse-engineering-hyperion-selective-thread-spawning/
   Hyperion hooks `NtCreateThread` / `NtCreateThreadEx` and runs an instrumentation
   callback in `LdrInitializeThunk`. It looks the new thread up in its own thread
   map; an unknown thread, or a start address outside the client image and its
   whitelist, is terminated with `0xC000071C` (`STATUS_INVALID_THREAD`).
2. **UnknownCheats thread 753379 - "External broker + manual map, entry OK,
   scheduler/Luau blocked" (May 2026)**
   https://www.unknowncheats.me/forum/roblox/753379-external-broker-manual-map-entry-ok-scheduler-luau-blocked.html
   Current client (version-9377 build): `CreateRemoteThread` on a stub pointing at
   mapped memory returns `0xC000071C` every time; the working route is manual map
   plus a thread hijack. Only hijack when the suspended RIP is inside
   `RobloxPlayerBeta.exe`; most of the ~150 threads sit in ntdll waits and hijacking
   one crashes or freezes the client. "Inject timeout: no main-exe RIP thread for
   several seconds (menu, loading, moving during inject)" is listed as a normal
   failure; polling threads and skipping non-main-exe RIPs is the fix. Replies also
   confirm: remove `CreateRemoteThread` (it is useless and only noise), mapped code
   needs TLS callbacks and SEH unwind data, and a second hijack/timer/APC on the
   entry thread tends to crash.
3. **Thorioum - "Roblox: Making a Manual Map Injector"** and **"Hyperion and
   Memory"** https://www.thorioum.net/blog/robloxmmap and
   https://www.thorioum.net/blog/robloxhyp1 The first manual-map entry used an
   inline hook in the main module (a function Roblox calls on the main thread) and
   suspended Byfron watcher threads whose start address is in
   `RobloxPlayerBeta.dll`/Byfron; Hyperion turns non-whitelisted executable pages to
   `NO_ACCESS`. POC: https://github.com/Thorioum/Charon,
   https://github.com/YuB-W/RBX-MMP-Injector.
4. **Elys - "Hyperion Roblox anti-cheat"** https://elys.win/blog/hyperion-roblox-anti-cheat
   and **Kytech - "Byfron and Hyperion"**
   https://kytech.cloud/blog/byfron-hyperion-roblox-anticheat Current layers: thread
   creation monitoring, memory protection on private executable pages, module load
   monitoring, integrity checks; a kernel driver is the usual next step but is out
   of scope for this user-mode injector.
5. **0.95.0 research note** `docs/research/round-0.95.0.md` and the 0.95.0/0.96.0
   code already in the tree (stub done-flag fix, polling, SEH, watcher pause).

## What was wrong in 0.99.0

- **The auto chain still called `CreateRemoteThread(LoadLibraryW)` first on
  RobloxPlayerBeta.exe.** Hyperion kills it with `0xC000071C` before any code runs,
  so the attempt is a guaranteed failure and only adds a guard event and delay.
- **`thread_pick_acceptable` accepted `Engine` threads.** `Engine` includes
  `RobloxPlayerBeta.dll`, `Hyperion.dll` and `Byfron*`: those are the anti-tamper
  threads themselves. Source 2 and source 3 both say only a thread parked in the
  main executable is safe; hijacking a guard thread or a wait stub crashes/freezes.
- **The poll window was 5 s at a fixed 40 ms.** Source 2 names a multi-second menu
  or loading screen as the normal reason no main-exe RIP is visible; a 5 s window
  gives up while the client is still loading, and a 40 ms sample can miss a short
  main-module slice. The error text also called the target "a Roblox module" even
  though engine modules were the unsafe part.

## What changed in 0.100.0

- `inject_strategy_chain(mode, protected_target)`: on a protected target the auto
  chain drops `LoadLibraryThread` and starts at `ManualMapImage`, then
  `ManualMapPaused`. An explicit `CAESIUM_INJECT_MODE=loadlibrary` is still honoured.
  `inject()` detects the target with `protected_target_pid(pid)` (first module is
  `RobloxPlayerBeta.exe` or `RobloxPlayer.exe`, or `CAESIUM_HIJACK_ONLY=1`).
- `thread_pick_acceptable` accepts `MainExe` only. `Engine`, `Other`, `System` and
  `NotImage` threads stay untouched; the timeout line counts engine threads under
  "other modules" and reads "no game thread was parked in the main executable".
- Hijack wait budget is 15 s by default, `CAESIUM_HIJACK_WAIT_MS` overrides it in
  the range 1000-60000 ms (`hijack_wait_budget_ms`). Polling is 10 ms for the first
  500 ms and 40 ms after that.
- Tests (headless, no live client):
  - `hijack_wait_budget_reads_the_env_and_clamps`: default, junk, clamp low, set,
    clamp high.
  - `hyperion_strategy_chain` and `hijack_thread_policy_accepts_only_game_modules`:
    protected chain starts at manual map; explicit loadlibrary kept; `Engine` is
    rejected; timeout text names the main executable.
  - `manual_map_hijack_waits_past_a_delayed_main_module_window`: the target worker
    stays in ntdll for 6 s (longer than the old 5 s window), then bursts in the
    main image; with `CAESIUM_HIJACK_WAIT_MS=11000` and `CAESIUM_HIJACK_ONLY=1` the
    injector maps the core and runs DllMain on a hijacked main-executable thread.
  - `manual_map_hijack_path_polls_for_a_game_thread_without_remote_thread` still
    passes (33/33 in `test-inject`).

## What is still unproven

- No real Roblox client was touched or driven. The guard behaviour
  (`0xC000071C`, `NO_ACCESS` watcher) and the delayed main-module window are
  simulated by test targets, not by Hyperion.
- Inline-hook entry (Charon style) and kernel-assisted VAD unlinking are not
  implemented here. If the client never parks a main-executable RIP during the 15 s
  window (long loading, menu), the inject still fails with the clear timeout line.
- Control-flow guard registration for mapped hooks and TaskScheduler/Luau execution
  inside a live client remain out of scope and unproven.
