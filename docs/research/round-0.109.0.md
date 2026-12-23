# Round 0.109.0 - Inject fix: thread pool callback path

Date: 2026-12-23. Scope: the field report that the inject fails with
"remote thread was killed by the game (exit 0xC000071C, STATUS_INVALID_THREAD)".
The 0.100.0 round already stopped trying CreateRemoteThread on
RobloxPlayerBeta.exe and moved to a hijacked game thread, but the hijack only
works while a game thread is parked in the main executable (menus and loading
screens can miss the 15 s window) and it suspends and redirects a game thread.
This round adds a second, less invasive way to run mapped code on a live
client: queue a TP_DIRECT packet on the target's own thread pool.

## Sources checked

1. **Atrexus / Nestra - "Reverse Engineering Hyperion: Selective Thread
   Spawning"** (2025-04-08, archive link in `docs/research/round-0.100.0.md`).
   Hyperion hooks `NtCreateThread` / `NtCreateThreadEx` and runs an
   instrumentation callback in `LdrInitializeThunk`. Threads created from
   inside the game get a thread-map entry (`EmplaceThreadEntry`); a thread
   that is not in the map, or whose start address fails the checks, is
   terminated with `0xC000071C`. A new thread is the thing the guard watches,
   so the fix is to not create one.
2. **SafeBreach Labs - PoolParty, variant 7 (remote TP_DIRECT insertion)**
   <https://github.com/SafeBreach-Labs/PoolParty> and the BOF port
   <https://github.com/An0nUD4Y/PoolParty-BOF> (`src/Varient_7.c`). The
   variant zeroes a `TP_DIRECT` (0x48 bytes), sets `Callback` at `+0x38` to
   the payload, writes it into the target, and calls
   `NtSetIoCompletion(iocp, remote_tp_direct, 0, 0, 0)` on the target's pool
   completion port. The worker reads `KeyContext` as the `TP_DIRECT` pointer
   and calls `Callback(tp_direct)`.
3. **Maldev Academy - TpDirectCallbackHijack**
   <https://github.com/Maldev-Academy/TpDirectCallbackHijack> and WhisperLoader
   <https://github.com/Maldev-Academy/WhisperLoader>. Confirms the `TP_DIRECT`
   layout from WinDbg (`Task` 0x00, `Lock` 0x20, `IoCompletionInformationList`
   0x28, `Callback` 0x38, `NumaNode` 0x40, `IdealProcessor` 0x44) and that a
   callback that returns lands back in `ntdll!TppWorkerThread` cleanly, so the
   target stays stable.
4. **Zypherion - Isaeva teardown** <https://www.zypherion.tech/blogs/isaeva>
   (August 2026). An executor that runs on Roblox uses the same variant 7
   primitive: `NtQueryInformationProcess(ProcessHandleInformation)` to list
   handles, `DuplicateHandle` + `NtQueryObject(ObjectTypeInformation)` to find
   the `IoCompletion` handle, a 0x48-byte zeroed `TP_DIRECT` with the callback
   field set, and `NtSetIoCompletion` to queue it. "No remote thread is
   created. The completion gets handled by Roblox's existing thread pool."
5. **NtDoc - WORKER_FACTORY_BASIC_INFORMATION**
   <https://ntdoc.m417z.com/worker_factory_basic_information>. x64 layout,
   exactly 120 bytes: `TotalWorkerCount` at 0x34, `StartRoutine` at 0x48,
   `StartParameter` at 0x50. `StartParameter` is the `FULL_TP_POOL` pointer;
   `FULL_TP_POOL.CompletionPort` is at 0x40 (PoolParty `ThreadPool.hpp`).
6. **Local probe** (this machine, `C:/Users/Administrator/.capy/work/probe`):
   the test targets and the idle Roblox process all expose a `TpWorkerFactory`
   handle; `NtQueryInformationWorkerFactory(7)` returns the pool pointer,
   `ReadProcessMemory(pool + 0x40)` gives the completion port handle, and
   `DuplicateHandle(IO_COMPLETION_ALL_ACCESS 0x1F0003)` succeeds.

## What was wrong

- On a protected target the only way to run mapped code was `hijacked_call`:
  poll up to 15 s for a thread whose RIP is in the main executable, suspend
  it, rewrite its RIP to the stub, resume it, wait for the done flag, and
  restore. In a menu or a loading screen no such thread may show up, and the
  suspend/redirect itself is what a guard can notice.
- The mapped image and mapped helper DLL code pages were only re-armed at
  map time. Hyperion turns non-whitelisted executable pages `NO_ACCESS`
  asynchronously, so a later call (TLS callback, DllMain, a helper DllMain)
  could fault on a page the watcher had already flipped.
- `manual_inject` did not ask for `PROCESS_DUP_HANDLE`, so the pool handles
  could not be duplicated.

## What changed

### Thread pool callback path (`src/inject/manual_map.cpp`)

- `pool_stub(fn, a, b, c)`: a small x64 stub (`sub rsp, 0x28`; load rcx, rdx,
  r8, rax; `call rax`; store the 64-bit result and a done flag; `add rsp,
  0x28`; `ret`). The worker calls it as `Callback(TP_DIRECT*)`; the stub
  ignores the argument and returns to the worker loop.
- `query_pool_iocp`: `NtQueryInformationProcess(ProcessHandleInformation=51)`
  lists the target's handles (buffer grows on `STATUS_INFO_LENGTH_MISMATCH`,
  capped at 16 MB). Each handle is duplicated with `DUPLICATE_SAME_ACCESS`,
  `NtQueryObject(ObjectTypeInformation=2)` reads its type name, and a
  `TpWorkerFactory` handle is queried with
  `NtQueryInformationWorkerFactory(WorkerFactoryBasicInformation=7, 120
  bytes)`. `StartParameter + 0x40` is read with `ReadProcessMemory` and
  duplicated with `IO_COMPLETION_ALL_ACCESS` (fallback
  `DUPLICATE_SAME_ACCESS`). A factory with `TotalWorkerCount > 0` is
  preferred; a pool with no workers is skipped so the hijack fallback still
  runs instead of waiting 6 s for a worker that does not exist.
- `pool_call`: writes the stub at `stub_memory + 0x1000` and the zeroed
  `TP_DIRECT` (Callback at `+0x38`) at `stub_memory + 0x2000`, re-arms the
  stub page and the mapped regions, suspends the guard watcher threads for
  the call window, posts with `NtSetIoCompletion(iocp, tp_direct, 0, 0, 0)`,
  polls the done flag for up to 6 s, reads the result, and resumes the
  watchers. If the call is still running after 6 s it sets `call_in_flight`
  and keeps the watchers paused until the done flag is set (same contract as
  the hijack path: the caller must not free the image under a running call).
- `remote_call` order: non-protected targets still try `CreateRemoteThread`
  first; then the pool path; then the hijack path. Protected targets skip
  `CreateRemoteThread` and try pool, then hijack. The final error text now
  includes the pool error next to the hijack error.
- `CAESIUM_POOL_OFF=1` skips the pool path (the two hijack tests set it so
  they still test the hijack poll); `CAESIUM_POOL_ONLY=1` uses only the pool
  path (the new pool test sets it, so a success proves the pool path ran).
- `rearm_mapped_regions`: `map_missing_module` and `manual_inject` remember
  the executable sections they protect; `pool_call` and `hijacked_call`
  re-protect them before every call.
- `manual_inject` opens the target with `PROCESS_DUP_HANDLE` added.

### Tests

- New target `tests/inject_target_pool.cpp` (`inject-target-pool.exe`): owns
  a real Windows thread pool (one short work item, then the worker waits in
  ntdll) and never runs code in the main module (the main thread sleeps in
  ntdll). The hijack path cannot find a main-module RIP there.
- New test `manual_map_pool_callback_path_runs_on_a_thread_pool_worker`:
  `CAESIUM_HIJACK_ONLY=1` + `CAESIUM_POOL_ONLY=1` + a 1 s hijack budget;
  `manual_inject` maps the core, the target stays alive, and the workspace
  pipe accepts the session token. `test-inject` is now 35 tests.
- The two hijack tests set `CAESIUM_POOL_OFF=1` so they still exercise the
  hijack path.

## What is still unproven

- No live Roblox client was touched or driven by this machine. The pool path
  is proven against a real Windows thread pool in the test target, not
  against Hyperion. The guard's page watcher can still mark the mapped image
  `NO_ACCESS` after DllMain; the injector re-arms the pages before every call
  and reports the `NO_ACCESS` failure honestly, but a long-running mapped
  core on a live client is not verified here.
- Whether the core's own boot thread (created by `CreateThread` inside
  DllMain) is accepted by Hyperion's thread map on a live client is not
  verified here. The public teardown says threads created from inside the
  game get a thread-map entry, which is why the boot thread is expected to
  pass; the pool path only removes the injector's own thread creation.
- The local `test-inject` run is flaky on this machine while the idle
  RobloxPlayerBeta process is open (a mapped helper DLL's DllMain sometimes
  crashes the test target with 0xC0000005); the same suite is green in CI.
