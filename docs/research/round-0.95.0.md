# Round 0.95.0 - Hyperion thread-start guard, manual map and thread hijack

Date: 2026-12-22. Shipped as 0.95.0 (0.93.0 and 0.94.0 were already tagged and published independently for the network-stack inject fix and runtime WinHTTP loading, and are kept). Scope: why Roblox kills a remote thread used by manual map
(`exit 0xC000071C`) and why the hijack fallback reported "no game thread was
parked inside the main module"; what was changed and which source supports it.

## Sources

1. **Atrexus / Nestra - "Reverse Engineering Hyperion: Selective Thread Spawning"**
   https://web.archive.org/web/20251129150143id_/https://blog.nestra.tech/reverse-engineering-hyperion-selective-thread-spawning/
   Hyperion hooks `NtCreateThread` / `NtCreateThreadEx` and validates every new
   thread from an instrumentation callback on `LdrInitializeThunk` (thread map,
   start address, `RUNTIME_FUNCTION`, whitelist, CFG). A thread that starts in
   private memory is killed with `STATUS_INVALID_THREAD` (0xC000071C).
   Proof of concept: https://github.com/atrexus/thread-bypass
2. **Thorioum - Roblox manual map notes**
   https://www.thorioum.net/blog/robloxmmap (POC https://github.com/Thorioum/Charon ,
   https://github.com/YuB-W/RBX-MMP-Injector) and
   https://www.thorioum.net/blog/robloxhyp1 (memory whitelist, watchers,
   NO_ACCESS; marked outdated). Manual mapping avoids the loader thread, but the
   mapped image needs its exception data and TLS handled or it crashes.
3. **UnknownCheats thread 753379 - "External broker manual map entry OK,
   scheduler/Luau blocked" (May 2026)**
   https://www.unknowncheats.me/forum/roblox/753379-external-broker-manual-map-entry-ok-scheduler-luau-blocked.html
   `CreateRemoteThread` into mapped memory returns 0xC000071C on current builds
   ("remove creatoremotethread"); the working entry is manual map plus hijack of
   a thread whose RIP is inside the game executable. Most of the ~150 threads of
   a live client sit in ntdll, so the hijack has to poll/wait for one parked in
   the main module, and a timeout is normal when none is there. Mapped code that
   raises exceptions needs SEH unwind data or it crashes.
4. **Elys - "Hyperion Roblox anti-cheat"** https://elys.win/blog/hyperion-roblox-anti-cheat
   and **dx9.uk - "Nirvana debugging"** https://dx9.uk/posts/nirvana-debugging/
   Background on Hyperion's module/thread checks and debugger-facing behaviour.

## What was changed in 0.95.0

- **Hijack stub done flag (real bug found by the new test).** The stub emitted
  `mov dword [rip+rel], 1` (`C7 05 rel32 imm32`), which is 10 bytes, but computed
  `rel` as `data - (at + 4)` instead of `data - (at + 8)`. The call ran and
  returned, the thread resumed its parked RIP, and the `done` flag was written
  4 bytes before its slot. The injector never saw `done=1`, waited 6 s per call
  and retried for every import, so the map died when the target exited. Fixed in
  `hijack_stub` (`rel32` now takes the trailing immediate into account).
- **Polling instead of a snapshot** (source 3: most threads sit in ntdll).
  `hijacked_call` retries every 40 ms for up to 5 s, refreshes module ranges,
  accepts threads whose RIP is in the main image or engine/Hyperion modules and
  skips system/other/non-image threads.
- **No doomed remote thread on protected targets** (sources 1, 3).
  `inject.cpp` recognises `0xC000071C` from `LoadLibraryW` and goes straight to
  the manual-map + hijack path; `CAESIUM_HIJACK_ONLY=1` forces that path.
- **SEH for mapped images** (sources 2, 3: "needs TLS and SEH"). Mapped images
  register `.pdata` with `RtlAddFunctionTable` and unregister with
  `RtlDeleteFunctionTable`. TLS callbacks already ran through the remote call.
- **Stub hygiene.** Stack held 16-byte aligned with 0x20 shadow space before the
  call; full register/flag context saved and restored; hijack budget reset to 64
  per inject.

## Verification

- `manual_map_hijack_path_polls_for_a_game_thread_without_remote_thread`
  (`CAESIUM_HIJACK_ONLY=1`): the target worker thread spins inside the main image
  and sleeps in turns; the injector maps the core and its CRT dependencies via
  hijacked calls, runs the core DllMain and serves a script over the pipe.
- `manual_map_registers_seh_unwind_tables_for_mapped_code`: maps a payload that
  uses `__try` / `__except` and calls it.
- `test-inject` 31/31, ctest 5/5.

## Not verified

- No live attach to a real Roblox client in this round: the client running on
  the build machine belongs to the user and was not touched. The guard and the
  parked-thread window are reproduced by the target helper, not by Hyperion
  itself. TaskScheduler/Luau execution inside a live client remains unproven.
