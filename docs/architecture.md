# Architecture

```
caesium.exe
  ├─ workspace UI (Dear ImGui + D3D11, syntax editor, themes, tabs)
  ├─ injector (LoadLibraryW, manual map + thread hijack fallback)
  └─ pipe client ───────────────┐
                                │  \\.\pipe\caesium-workspace-<pid>
caesium-core.dll                │
  ├─ engine (pipe server, frame reader, mode dispatch)
  ├─ sandbox (Luau 0.750, executor API, task queue)
  └─ Player bridge (signature scan, guarded pointer walk)
```

## Workspace

The UI is immediate mode, so state lives in `App`. Each open tab owns a `TextEditor` (ImGuiColorTextEdit) and a `EditorTab` with name, path, text and dirty flag; switching tabs syncs the editor into the model first, and the model is written to `%APPDATA%\Caesium\tabs.json` after a short debounce. Text is normalised to one trailing newline so a restart does not grow blank lines.

`Theme` is one table of semantic colours plus an editor palette. Nine themes ship (caesium, carbon, midnight, rgb, daylight, catppuccin mocha, tokyo night, gruvbox, sakura drift); `apply_theme` writes the ImGui style and DWM title-bar hint, `apply_editor_palette` writes the editor, and the chosen id is stored in `settings.json` with the console height and follow flag.

The chrome lays its right cluster out from the right edge inward, so the session pill can grow with the pid without colliding with the theme and update controls. The attach pill is the detach button.

The command palette (`palette_*`) is rebuilt when it opens and refreshed every four seconds while visible, so files written by a running script show up. It lists commands, tabs and files under the sandbox workspace. The find bar (`find_next`, `draw_find_bar`) scans the active editor's text case-insensitively unless Aa is on, converts between byte offsets and `TextEditor::Coordinates`, and selects the match. Dropped files arrive through `WM_DROPFILES` in `main.cpp` and are queued with `App::queue_drop`, then opened at the start of the next frame.

Editor helpers: `common/breadcrumb.hpp` scans the script for block openers and closers and returns the chain of headers that hold the cursor; `draw_editor` draws it as a clickable bar above the editor and jumps to the opener line on click. `common/colors.cpp` scans for `Color3` literals outside comments and strings; `open_colors`/`draw_colors_modal` list them with swatches, hex, line and copy, and the status bar shows a swatch chip for the cursor line. `lint::fix_deprecated` shares the linter's finder and rewrites bare `wait`/`spawn`/`delay` calls to `task.*`; the palette and the editor context menu call it and record the result in the edit history.

All pipe I/O on the client side is serialized by `io_mutex_`: the reader thread polls `pipe::available` (a `PeekNamedPipe`) and only issues a `ReadFile` when bytes are waiting, so the UI thread's `write_frame` never stalls behind a blocking read on the same synchronous handle.


## Repo agent

`src/agent.hpp` and `src/agent.cpp` implement a rule-based self-learning agent in `cae::agent` (`observe`, `decide`, `act`, `learn`, `run_cycle`, `status`). It reads the checkout from the current folder, the executable folder or `CAESIUM_REPO_ROOT`, runs the light checks (version strings, README links, docs links, doc anchors, doc paths in backticks, CLI flags in README, render count, round docs index order and descriptions, simple English, signatures, fixtures, settings, memory, workflows, pinned workflow actions, pinned deps, release inputs and named renders in `docs/BUILD.md`) through one shared file cache (the English scan included), ranks safe actions with `base * (0.25 + 0.75 * learned_rate)` and applies the best one. `learned_rate` blends the Laplace kind rate, a recency-weighted kind rate, a context rate for `(kind, context)` and a recency-weighted rate for that pair, multiplied by `streak_factor` (1.0 with no failures, 0.92 after one, 0.84 after two or more); the recency-weighted rates weigh each history row by `0.5^(age / kRecencyHalfLifeSeconds)` with a three-day half-life, so fresh outcomes count more than old ones. Two consecutive failures for the same `(kind, context)` block that action; the cooldown doubles for each extra failure (6 h to 48 h) and can be changed with `--agent-cooldown`; after the cooldown it comes back once as an explore candidate with `explore_factor` (0.6, 0.48, 0.384 as failures grow), and a success clears the block and resets the failure streak. Every fifth cycle, when the top action is proven (confidence >= 0.75) and a second action is close (at least 70% of the top score), `decide` tries the second one first and marks it `explore`. The agent also rewrites broken doc anchors to the exact heading slug when the heading matches ignoring case and broken doc paths to the one file with the same basename. The outcome, the cycle count and the last observation are saved to `agent-memory.json` (`cycles`, `last_observation` with the slowest check and its time, `stats`, `contexts`, `blocked` with `retry_after`, `history`), and the observation records the git branch and short commit read from `.git`, the time of every check in `check_times`, plus the slowest check (`slowest_check`, `slowest_check_ms`). The UI row lives in `src/ui/look.cpp`, the panel in `src/ui/app_agent.cpp` (learned rate, confidence, streak, context rows and last observation), and the CLI flags (`--agent-run`, `--agent-status`, `--agent-json`, `--agent-dry-run`, `--agent-reset`, `--agent-root`, `--agent-cooldown`) in `src/ui/main.cpp`.

## Protocol

Every frame is `uint32 little-endian payload length | uint8 type | body`. The length includes the type byte. `kMaxFrameBytes` is 8 MiB and scripts are capped at 1 MiB. Types are `Hello`, `Execute`, `Log`, `Result`, `Error`, `Ping`, `Pong`, `Diagnose`, `Diagnostics`, `Shutdown` and `Drain` (`11`). `Reader` accepts any chunk boundary and fails closed on a zero or oversized length or an unknown type.

The pipe name derives from the target pid on both sides: `\\.\pipe\caesium-workspace-<pid>`. The core creates the server after `DllMain` spawns its boot thread; the workspace connects with a retry window while the loader finishes mapping.

## Core modes

`Engine::initialize` picks the mode once: if `RobloxPlayerBeta.dll` is loaded, the Player bridge; otherwise the sandbox. The sandbox compiles source with `luau_compile`, loads it with `luau_load`, runs it with `lua_pcall` and a traceback handler, then drains the deferred task queue. `print` and `warn` become `Log` frames; `execute` returns a `Result` with `ok`, `ms`, `mode` and, on failure, `error`.

The bootstrap installs the executor globals in Luau itself: services, a `Player`, a camera and `Instance.new`. Instances are plain tables registered in a weak table; `GetChildren` filters it by `Parent`, so parenting, orphan checks and `GetFullName` behave like the engine without pretending to simulate it.

`task.spawn` runs a function right away until its first yield. `task.wait` yields the thread with a marker lightuserdata and a delay; the engine resumes it after the delay with the elapsed seconds. `task.defer` runs at the end of the current cycle, `task.delay` waits real time and `task.cancel` removes a waiting thread. The engine ticks the sandbox while the pipe is idle, so background threads keep running after the main chunk returns; `Result` carries a `pending` count and the `Drain` message waits until the queue is empty or a timeout passes. Errors in background threads go to the console.

Completion (`common/complete`) reads the generated API table (`common/roblox_api_data.cpp`, built by `scripts/gen-api-data.py` from the public Roblox API dump): services, creatable classes, enum names and items, and class members with inheritance. `parse_line` handles dotted receivers (`Enum.KeyCode.`) and quoted call contexts (`game:GetService("...")`, `Instance.new("...")`); `type_hints` scans the open document for local variable types; `filter_query` keeps the curated entries first and appends API items; `apply` writes the insert text with a `$0` caret marker and `close_call_string` closes the quote and paren.

The linter (`common/lint`) also checks the script against the bundled Roblox API dump (`common/roblox_api`): `ApiScan` tracks the class of locals, typed parameters and simple chains (`Instance.new("X")`, `game:GetService("X")`, `workspace.CurrentCamera`, `:Clone()`, property and method return types) and flags unknown members, unknown enum items, methods called with `.`, deprecated members, deprecated enum items and writes to read-only properties. Reads are only flagged on a near miss because `inst.Foo` may be a child; `:` calls and property writes are strict. The dump keeps public members in `#members`, deprecated members in `#deprecated`, hidden scriptable members in `#hidden`, read-only members in `#readonly` and deprecated enum items in `#deprecated_enums`; `members_of()` returns the public current API for completion, and `all_members_of()` / `all_members_with_subclasses()` include the rest for the linter. `api_hover_text()` (`common/api_hover.hpp`, same `ApiScan` receiver resolution with findings off) shows the same API data as an editor hover tooltip for a member, enum, enum item or class name.

In Player mode the engine arms the VM hooks (`core/vm_hook`) right after the pipe server is ready. A fingerprint is an IDA-style pattern plus the FNV-1a hash of its fixed bytes; the scanner walks the module's executable pages, checks the hash at the hit, writes a 14-byte absolute jump (`FF 25 00 00 00 00` + address) and builds a trampoline from the copied prologue with a small x86-64 length decoder (rel32 and RIP-relative operands are relocated, short branches are expanded to the long form, unknown opcodes and short loop branches refuse the target). The detours log `luau_load` chunk names and sizes to the core log and count `lua_resume` and `luaD_throw`; `disarm()` restores the prologue and frees the trampolines when the engine stops. `caesium-signatures.json` can override the fingerprints with a `vm_hooks` array.

`SandboxRuntime::resolve_path` maps a Luau path to `%APPDATA%\Caesium\workspace\<segments>`: it rejects empty paths, paths over 512 characters, leading slashes, drive letters (`X:`), `..` segments, segments ending in a dot or space, and the characters Windows forbids. The file API, `loadfile` and `dofile` all go through it. `rconsoleclear` is emitted as a log line with level `clear`, which the workspace interprets as "wipe the console buffer" inside `App::push`.

## Injection

The injector validates the DLL path, refuses pid 0 and its own pid, refuses a second load, and opens the target with `CREATE_THREAD | VM_OPERATION | VM_WRITE | VM_READ | QUERY_INFORMATION`. It writes the absolute path, calls `LoadLibraryW`, waits 15 s and checks the thread exit code. Every handle is released by RAII; the remote allocation is freed on every path.

When the target is protected and the loader path is refused (Hyperion ends remote threads with `0xC000071C`), the injector falls back to manual mapping and a hijacked game thread: the image is mapped, its imports and CRT dependencies are resolved through hijacked calls, `.pdata` is registered with `RtlAddFunctionTable`, and the watcher threads stay paused for the whole hijack window. `docs/limitations.md` states what that path does not promise and `docs/research/round-0.95.0.md` lists the sources.

## Updates

`UpdateService` runs a worker thread. A background check reads `%APPDATA%\Caesium\update-cache.json` when it is younger than six hours; otherwise it calls the GitHub latest-release API and rewrites the cache atomically. An explicit check skips the cache. A failed background check replaces the state with an error rather than silently claiming success.

A download uses the `browser_download_url` for `caesium.exe`, hashes the file with CNG, fetches `SHA256SUMS.txt`, finds the `caesium.exe` line and compares. On a mismatch the staged file is deleted. On success the installer writes `caesium-install.cmd` in the temp folder, which polls the current pid, copies the verified exe, relaunches it and deletes itself.
