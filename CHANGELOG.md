## 0.96.0 - 2026-12-21

- **The watcher threads stay paused for the whole hijack window.** 0.95.0 goes straight to the hijack on a guarded target, but its watcher threads run during the call and can flip the stub page back to NO_ACCESS between the VirtualProtectEx re-arm and the hijacked RIP — exactly the `the call never finished` failure from the field report. `hijacked_call` now suspends the watcher threads on entry and resumes them on every exit path (nested with the strategy-level pause is safe: Suspend/Resume are counted pairs).
- **A timed-out hijack reports the stub page's live protection** (`the guard re-protected the stub page mid-call`) when a VirtualQueryEx at timeout shows NOACCESS/PAGE_GUARD, so the next diagnosis is one step ahead.
- On top of Freebuff's 0.95.0 (hijack stub done flag, RIP polling, SEH unwind tables, straight-to-hijack on protected targets). Version bumped to 0.96.0 everywhere; test-inject 31/31, test-ui 161/161, test-common 51/51, test-core-e2e 1/1.

## 0.95.0 - 2026-12-22

- **Hyperion thread hijack works end to end (the 0xC00007CL / "no game thread was parked" failure).** This builds on 0.93.0 (module-list merge and network-stack modules never manual-mapped) and 0.94.0 (WinHTTP resolved at runtime). The protected-client path - manual map, then call the mapped code on a hijacked game thread instead of `CreateRemoteThread` - had a real bug in its stub: the `done` flag was stored with a RIP-relative displacement computed as if the instruction had no immediate, so the flag landed 4 bytes before its slot. The call returned and the thread went back to its parked RIP, but the injector never saw `done=1`, waited 6 s per call, retried for every import and died when the target exited. The displacement now counts the trailing `imm32`. Sources: UnknownCheats thread 753379 (remote threads into mapped memory die with 0xC000071C on current Roblox builds; manual map plus hijack of a thread with RIP inside the game executable is the working route; TLS callbacks and SEH unwind data are required), Atrexus/Nestra "Reverse Engineering Hyperion: Selective Thread Spawning" (Hyperion hooks `NtCreateThread`/`NtCreateThreadEx` and validates new threads from an instrumentation callback on `LdrInitializeThunk`, killing them with `STATUS_INVALID_THREAD`), and Thorioum's manual-map notes.
- **Polling for a parked game thread.** The hijack pass polls for up to 5 s every 40 ms instead of a single snapshot (most of the ~150 threads of a live client sit in ntdll at any instant, so a one-shot check reports "no game thread was parked inside the main module"). It accepts threads parked in the main image or in the engine/Hyperion modules, skips system/other/non-image threads, refreshes module ranges while polling, and goes straight to the hijack path on a protected target instead of spending a doomed `CreateRemoteThread` first.
- **Stub and unwind hardening.** The hijack stub keeps the stack 16-byte aligned with 0x20 shadow space, saves and restores the full context, and the hijack budget resets to 64 per inject. Every mapped image registers its `.pdata` with `RtlAddFunctionTable` and removes it with `RtlDeleteFunctionTable` on unload so SEH and stack walks work inside mapped code.
- **Tests.** New `manual_map_hijack_path_polls_for_a_game_thread_without_remote_thread` runs the injector with `CAESIUM_HIJACK_ONLY=1` against a target whose worker thread alternates between spinning inside the main module and sleeping; it maps the core, maps and runs the CRT dependencies through hijacked calls, runs the core DllMain and serves a script over the pipe. New `manual_map_registers_seh_unwind_tables_for_mapped_code` maps a payload with `__try`/`__except`. `test-inject` 31/31; ctest 5/5.
- Research note `docs/research/round-0.95.0.md` lists every source and which change it supports.
- Note: no live Roblox client was driven by this build (the client running on the machine is the user's and was not touched); the guard and thread-parking window are simulated by the new target helper. TaskScheduler/Luau execution inside a real client is still not done.
- Version bumped to 0.95.0 everywhere.

## 0.87.0 - 2026-12-21

- **Workspace rail search feedback and quick clear.** While a query is typed the search field draws a small `x` clear button inside its right edge (`clear search · Esc`), Esc clears the field when it is focused, and Enter opens the first visible script (`script_first_match`). The empty state now names the query (`no scripts match · zzz`) through `script_filter_empty`, clipped to the rail width so a long query cannot spill out. Built in `src/ui/look.cpp` on top of `src/ui/script_menu.hpp`; new portable test, `test-portable` 30/30, `test-ui` 137/137. New `--render` captures `-scriptfilter` and `-scriptfilter-none` at six sizes (366 frames).
- **README truth fixes.** The download badge read 0.85.0 while linking the 0.86.0 installer; badge, installer names and the release line now match the shipped version.
- Research note `docs/research/round-0.87.0.md` compares Wave, Potassium, Xeno and Caesium on workspace search and editor UX.
- Version bumped to 0.87.0 everywhere.

## 0.86.0 - 2026-12-21

- **Smarter script rail search and live match count.** The workspace rail search now ranks and matches like the Script Hub and the Ctrl+K palette (prefix, word start after a space, slash, dash or colon, or substring anywhere), so `farm` finds `auto farm.lua` and `esp` finds `hubs/esp.lua`. While a filter is typed the WORKSPACE header shows `shown/total` (`1/3`) instead of the plain total, and both the rail and the older sidebar use the same helper. Built by `script_filter_match`, `script_filter_count`, `script_filter_label` and `script_filter_empty` in `src/ui/script_menu.hpp`; new portable test, `test-portable` 29/29.
- Version bumped to 0.86.0 everywhere.

## 0.85.0 - 2026-12-21

- **Copy path in the script rail.** Right-click a script in the workspace rail and pick `copy path`: the full script path goes on the clipboard with no stray whitespace and the log reads `path copied · <name>`. Built by `script_copy_path` / `script_copy_toast` in `src/ui/script_menu.hpp`; new portable test 28/28.
- Version bumped to 0.85.0 everywhere.

## 0.84.0 - 2026-12-21

- **Copy diagnostics from the target card.** The target card gains a `copy diag` button (also a command palette entry) that copies the version, the attach preflight line, elevation and target counts for a bug report; the text is built by `diagnostics_text` in `src/inject/preflight.hpp`, and `test-inject` is 27/27.
- Version bumped to 0.84.0 everywhere.

## 0.83.0 - 2026-12-21

- **Release notes are plain text.** The update chip tooltip and the updates panel read GitHub release bodies that are markdown, so they used to show `## 0.82.1 - attach preflight` and `**Attach preflight.**`. New `notes_plain` and `notes_headline` in `common/update_feed`: heading hashes, blockquote signs, bold stars, backticks and link targets are dropped, CRLF is folded, rules and blank lines skipped, bullets stay `- item`, the panel body is the cleaned text and the chip shows the first cleaned line capped at 96 characters on a word boundary. New test `update_feed_notes_to_plain_text_and_headline`; `test-portable` 27/27.
- **Reviewed, no change needed:** the update chip already stays hidden unless a newer release is known (`Available`, `Downloading`, `Ready`; below-minimum gate aside); the feed checks at open and every 10 minutes, on focus, and caches the answer; the download resumes with `Range` and four attempts; the staged exe and sums are verified against `SHA256SUMS.txt` before install. No `RobloxPlayerBeta.exe` was running on the build machine, so still no live attach or sUNC run.
- Version bumped to 0.83.0 everywhere.

## 0.82.1 - 2026-12-21

- **Preflight fix.** `preflight_line` reads `attach_stage` before `pick_target`: a home-screen copy is ranked by `pick_target` but is not attachable, so the line now reads `preflight · home screen · join a game to attach` (same for `game_detected_label`). `test-inject` 26/26 locally. The v0.82.0 release workflow failed on this check and uploaded no assets; v0.82.1 is the release with assets.
- Version bumped to 0.82.1 everywhere.

## 0.82.0 - 2026-12-21

- **Attach preflight.** One readable line before every attach attempt (logged to the console and shown in the target card, plus the status bar when a game is detected): the loader that owns the picked copy (`roblox`, `bloxstrap`, `fishstrap`, `rbxstrap`, `voidstrap`), the signal that calls it a loaded place (`client log`, `window title`, `join command line`, `home screen`), the pid and the next step. Access denied now names the fix: `restart Caesium as administrator` when Caesium is not elevated, `the client is protected` when it is. Pure `loader_label` / `game_signal` / `preflight_line` / `game_detected_label` in `src/inject/preflight.hpp` with a new `preflight_names_loader_signal_and_next_step` test; new `-preflight` render capture at six sizes.
- Note: no `RobloxPlayerBeta.exe` was running on the build machine, so this version was verified by unit tests and offscreen renders only; no live attach or sUNC run.
- Version bumped to 0.82.0 everywhere.

## 0.80.0 - 2026-12-21

- **Minimum supported build (0.75.0) and a visible update gate.** A build below `kMinSupportedVersion` (0.75.0, the loaded-module import resolver and the thread-hijack fallback) is refused at attach and sandbox even with no cached answer and no network, so an old 0.4x exe can never load the core; any known newer release or pending download keeps the gate closed as before. Pure `attach_gate(installed, latest, pending, state)` and `gate_chip_label` in `src/ui/update_gate.hpp` with `is_below_min_supported` in `src/common/version.cpp`; `App::update_blocks_attach` reads them.
- **Top-bar gate chip and modal reason.** When the build is below the minimum the header shows an amber `update required` chip (instead of the accent `update <ver>` chip) whose tooltip is the gate reason; the updates panel now prints the same reason line (`update required · v0.40.0 is below the minimum supported v0.75.0 · inject is locked until Caesium updates (...)`).
- Renders: 348 captures at six sizes, new `-updategate` capture showing the chip and the panel reason; `test-ui` 136/136, `test-common` 50/50, ctest 5/5.
- Version bumped to 0.80.0 everywhere.

## 0.94.0 - 2026-12-21

- **WinHTTP loads at runtime.** `core.dll` no longer statically imports `winhttp.dll` — all 13 functions resolve at first use (`src/common/http.cpp`); either the game already loaded it (Roblox has) and GetProcAddress hands out the real copy, or HTTP reports `winhttp.dll is not available in this process` and every script HttpGet fails cleanly while the game lives. The injector no longer has to resolve or stub a network import at all; `winhttp` also left the common link line.
- Version bumped to 0.94.0 everywhere; test-ui 161/161, test-common 51/51, test-inject 27/27, test-core-e2e 1/1, build clean at /W4 /permissive-.

## 0.93.0 - 2026-12-21

- **Inject fix: never manual-map the network stack into a game.** The crash in the field report was the resolver failing to see `winhttp.dll` in the target (the PSAPI module-list merge only ran when the Toolhelp + PEB snapshot returned fewer than 8 entries — under Hyperion both come back partial), falling through to mapping `firewallapi.dll` from System32 into the game, whose DllMain took Roblox down with exit 0xc0000005. The PSAPI list now merges unconditionally, so a module the game itself loaded (winhttp is) resolves against the real copy and nothing is mapped. A network-stack module that is genuinely absent (`winhttp`, `wininet`, `firewallapi`, `webio`, `urlmon`, `fwpuclnt`, ...) is never mapped — its import gets the fail-closed stub, the feature that needed it fails at runtime (an HttpGet returns empty with an error) and the game lives.
- Version bumped to 0.93.0 everywhere; test-inject 27/27, test-ui 161/161, test-core-e2e 1/1, build clean at /W4 /permissive-.

## 0.92.0 - 2026-12-21

- **Crash recovery snapshots.** Every dirty tab with content writes itself to a `recovery-<name>.lua` file in the Caesium temp directory at most every 10 s (`recovery_file_name` / `recovery_should_snapshot` in `src/ui/recovery.hpp`; a tab already ending in `.lua` never gets a double extension). Saving a tab deletes its recovery file; starting the app after a crash toasts `N unsaved tabs recovered` once; the palette gains `open last recovery file` and `clear recovery files` (`recovery files cleared`) — nothing opens explorer.
- **Runs next to the streak.** The title-bar streak badge and the diagnostics streak line gain the session total — `1 run` singular, `N runs` (`hub_runs_label` in `src/ui/session_streak.hpp`).
- Version bumped to 0.92.0 everywhere; 4 new tests (test-ui 161/161), ctest 5/5, 366 renders regenerated.

## 0.91.0 - 2026-12-21

- **Close other tabs.** The tab context menu gains `close other tabs`: every non-pinned tab except the clicked one closes through the regular close path (reopen snapshots and the recently closed stack stay consistent), the kept tab becomes active, and a `closed 3 tabs` toast names the count — the toast skips a single closure (`close_other_indices` in `src/ui/close_others.hpp`; pinned tabs are never victims).
- **Close-guard summary.** The close-confirmation dialog gains a second line naming what is at stake — `1 of 5 tabs has unsaved edits` — muted under the prompt, drawn only when there is something to lose (`close_guard_session_summary` in `src/ui/close_guard.hpp`).
- Version bumped to 0.91.0 everywhere; 5 new tests (test-ui 157/157), ctest 5/5, 366 renders regenerated.

## 0.90.0 - 2026-12-21

- **Idle auto-save.** The active tab saves itself after the edit goes quiet for the autosave interval (default ON, persisted as the `auto_save` setting in the snapshot, profile export/restore and the settings modal checkbox next to autosave). Scratch tabs never save; a tab with no path is skipped; the `autosaved <name>` toast fires only when the write actually cleared the dirty flag (`auto_save_should_fire` / `auto_save_label` in `src/ui/auto_save.hpp`).
- **Session word count.** With more than one tab open, the status bar's left side shows the running total across tabs — `123w 4567c` — in muted text after the cursor readout, reusing the word/char counters from 0.77.0 (`session_word_line` in `src/ui/session_words.hpp`).
- Version bumped to 0.90.0 everywhere; 10 new tests (test-ui 152/152, test-common 51/51), ctest 5/5, 366 renders regenerated.

## 0.89.0 - 2026-12-21

- **Recently closed files.** Closing a tab with a file path now remembers it in a stack of 8 (deduped by path, most recent first) - the command palette's `reopen closed file` (`Ctrl+Alt+O`, `Ctrl+Shift+O` stays outline) pops the most recent one back open through the regular open path, and a file that vanished since the close reports `file is gone` instead of failing silently (`recent_files_push` / `recent_file_label` in `src/ui/recent_files.hpp`).
- **Line-length ruler chip.** A small `col 80` chip rides the status bar next to the `ln N, col M` readout in a warning tint whenever the active line crosses column 80 (tabs count as 4; exactly 80 does not cross) (`ruler_mark` / `ruler_overhang` in `src/ui/line_ruler.hpp`).
- Version bumped to 0.89.0 everywhere; 5 new tests (test-ui 142/142), ctest 5/5, 366 renders regenerated.

## 0.88.0 - 2026-12-21

- **Blank-window fix: the blocking inject left the UI thread.** With the 0.79.0 hijack fallback a guarded inject could hold the UI thread for many seconds (thread enumeration, suspend, poll), and Windows white-washes a window that stops pumping - exactly the blank caesium seen while the game was being suspended repeatedly. inject::inject now runs on a worker thread; the frame pumps the result (success hands the pipe wait to the existing 45 s pending-core machinery, retryable failures re-arm attach after the usual backoff), connect_pipe waits dropped from 15 s / 3 s to 500 ms quick tries, and a close mid-inject detaches instead of terminating.
- **Hijack budget.** Every hijacked call suspends a game thread, and a suspend/resume storm is exactly what a game guard punishes (the Roblox crash report). The injector now allows at most 8 hijacked calls per process; after that the inject fails with 'hijack: budget spent' instead of crashing the game. The hijack poll dropped from 20 s to 3 s.
- Version bumped to 0.88.0 everywhere; test-ui 134/134, test-inject 25/25, test-core-e2e 1/1, build clean at /W4 /permissive-.


## 0.79.0 - 2026-12-20

- **Hyperion thread-hijack fallback (inject fix).** Roblox builds guard thread starts: any remote thread whose start address lives in private memory is killed with exit code 0xC000071C before it runs a byte, so the mapped core died at DllMain on real game clients (the self-inject harness passed because it has no guard). Every remote call now retries on a **hijacked main-module thread** when the guard fires: a stub saves every register, the flags and xmm0-5, calls the target, stores the result and a done flag, restores everything and jumps back to the exact parked RIP (thread chosen by suspended-RIP inside the main module, ntdll waiters skipped; CreateRemoteThread-refused falls into the same road). The stub page is re-armed executable before each call because Hyperion turns private exec pages NO_ACCESS asynchronously, and the stub layout is computed while emitting, not hand-numbered. Sources: thorioum.net/blog/robloxmmap and thorioum.net/blog/robloxhyp1.
- Version bumped to 0.79.0 everywhere. Injection tests: 25/25; UI suite 134/134.

## 0.78.0 - 2026-12-20

- **Zoom badge.** While the font-ladder zoom (`Ctrl+=` / `Ctrl+-`, `Ctrl+0` to reset) sits off 100 %, a tiny `125%` chip appears in the status bar next to the shortcuts hint that names `Ctrl+=` — the ladder's only zoom reference on the bar — held for two seconds after the last zoom change, then faded over a 300 ms tail (plain show/hide under reduced motion; the compact bar skips it). The percentage reads against the 16 px settings default, round-half-up, so the half-percent rungs read `88%` / `113%` / `163%` (`zoom_percent` / `zoom_percent_label` / `zoom_badge_visible` / `zoom_badge_alpha` in `src/ui/zoom_badge.hpp`). Ladder, round-half-up, hold-window and reduced-motion tests.
- **Unsaved-changes dot.** A tab with unsaved edits wears a small accent dot beside its label — the pure visibility helper rides the dirty flag the tab model already carries: a pinned tab keeps its dot (the pin bar lives on the left edge, the dot on the right), while the inline rename or an overflowing label (the dot would render over the clipped glyphs) hides it (`dots::tab_dot_visible` / `tab_dot_overflows` in `src/ui/tab_dot.hpp`). Visibility, pinned, rename, overflow and clip-edge tests.
- Version bumped to 0.78.0 everywhere; all renders regenerated at six sizes with the new version, new `-zoombadge` capture showing the chip at 125 % inside its hold and `-tabdot` capture showing the pinned dirty tab with its dot beside the overflowed label without one.

## 0.77.0 - 2026-12-20

- **Word-count popover.** The status bar's word count segment is now clickable — a hairline underline marks it — and clicking it opens a small popover above the bar with the full character/line tally of the active buffer: words, characters (code points, trailing line ending excluded), characters without spaces, lines (a trailing newline closes the last line rather than opening an empty one) and bytes. A click anywhere else closes it, and an empty buffer draws no segment and no popover (`wc_line_count` / `wc_chars_no_spaces` / `wc_popover_rows` in `src/ui/wc_popover.hpp`). Editor line-count, no-space count, row label/value and empty-buffer tests.
- **Toast dismissal button.** Every toast carries a small × in its right padding band (brighter under the cursor) that kills just that toast — the close square wins the click, the rest of the toast stays click-to-copy territory, order is preserved and a stale hit never drops the wrong toast (`toast_close_rect` / `toast_close_hit` / `toast_remove_at` in `src/ui/toast_dismiss.hpp`). Geometry, hit-test and remove-at tests.
- Version bumped to 0.77.0 everywhere; all renders regenerated at six sizes with the new version, a new `-wcpop` capture showing the popover open above the status bar and a new `-toastdismiss` capture showing the stack with one toast already dismissed via the ×.

## 0.76.0 - 2026-12-20

- **Session streak.** The title bar and the diagnostics page show a `day 3` style badge — consecutive UTC days with at least one recorded session, read from the activity day set persisted in settings.json as "session_days" (sorted epoch day numbers; opening Caesium records the day). Today counts only if present in the set — when the app has not been opened yet today, a live streak anchors on yesterday instead of breaking before the day is over (`epoch_day_from_civil` / `session_days_record` / `session_streak` / `session_streak_label` / `session_days_to_settings` / `session_days_from_settings` in `src/ui/session_streak.hpp`). Calendar math, anchor, gap, junk and round-trip tests.
- **Hub game filter.** A small dropdown next to the hub filter lists the distinct games across the current listings; picking one narrows the rows to that game, `All` clears. The filter only drops rows from the ranked list — stable order kept, the sort-by-runs toggle reorders whatever survives, and an empty result draws the muted `no scripts match` row like a dead text filter (`hub_games` / `hub_game_choices` / `hub_rows_by_game` in `src/ui/hub_game.hpp`). Distinct-order, pass-through, drop and empty tests.
- Version bumped to 0.76.0 everywhere; all renders regenerated at six sizes with the new version and a new `-gamefilter` capture showing the game dropdown with its pick applied; the `-diagnostics` capture now shows the session streak line.

## 0.75.0 - 2026-12-20

- **Imports resolve from the DLLs the target already has loaded.** The manual map no longer maps a second System32 copy of a module that is loaded in the target (winhttp.dll mapped by hand refused its DllMain with 0xC000071C, failing the whole inject on 0.76.0). Every import is first looked up in the target's loaded module list (Toolhelp snapshot, all three PEB loader lists and Psapi), then the export table of that module is parsed inside the target process (`remote_loaded_export`: DOS/NT headers, export directory, binary search over AddressOfNames for the exact mangled string, ordinal index, forwarders followed to the loaded host). If the module name is absent but a loaded module already exports the function, a scan of every loaded module's export table finds it before anything is mapped. Only a genuinely absent module is mapped from System32; if that map or its DllMain fails, the import gets a fail-closed stub (no-op for release calls) instead of aborting the inject. `remote_module_base` now merges Toolhelp, the three PEB lists and Psapi.
- **Tests:** `loaded_target_module_exports_resolve_in_place_without_mapping` loads winhttp, bcrypt and kernel32 in the test process and checks `WinHttpAddRequestHeaders`, `WinHttpOpen`, `BCryptGenRandom` and the forwarded `HeapAlloc` resolve to the exact `GetProcAddress` address from the loaded module's export table, that the loaded-export scan finds `WinHttpAddRequestHeaders` in `winhttp.dll`, and that a missing export returns 0. `test-inject` 25/25, ctest 5/5.
- Version bumped to 0.75.0 everywhere; all renders regenerated at six sizes with the new version.
- **Command palette recents.** The last 5 executed commands come back as a muted `recent` section at the top of the Ctrl+K list, newest first, deduped by command id and capped with drop-oldest, persisted in settings.json as "palette_recents" (`palette_recents_push` / `palette_recents_to_settings` / `palette_recents_from_settings` in `src/ui/palette_recents.hpp`). Push/dedupe/cap, round-trip and junk tests.
- **Click-to-copy toast.** Clicking a toast copies its text to the clipboard — hand cursor over the toast, the click consumed instead of falling through — and a tiny success-tinted `copied` tick rides next to the text for 1.2 s (`toast_rect_contains` / `toast_hit_index` / `toast_copy_tick_visible` in `src/ui/toast_copy.hpp`). In/out-of-bounds, topmost-wins and tick-window tests.

## 0.74.0 - 2026-12-20

- **Tab rename in place.** A `rename tab...` entry in both tab context menus swaps the label for an inline edit — Enter commits, Esc cancels, click-away commits. A candidate trimmed to empty keeps the old name; trailing spaces are trimmed, interior spaces survive (`rename_tab::trimmed` / `applied` / `changed` in `src/ui/tab_rename.hpp`). A success toast names the new title. Trim, empty-keeps-old and no-op tests.
- **Hub "clear recents".** A `clear recent` button next to the hub search wipes the recently-run history (run counters stay) with a confirmation toast naming the removed count; an empty history is a no-op notice (`fx::hub_clear_recent` in `src/ui/hub_clear.hpp`). Count-and-wipe and counters-stay tests.
- Version bumped to 0.74.0 everywhere; all renders regenerated at six sizes with the new version, a new `-renametab` capture and a new `-clearrecent` capture.

## 0.73.0 - 2026-12-20

- **Duplicate tab.** `Ctrl+Shift+D` clones the active tab: content (unsaved edits included), name gaining a " (copy)" suffix, path, pin state and bookmarks, inserted right after the original and activated. Pure clone helpers `dup::duplicated_name` / `clone_tab` / `duplicate_insert_index` in `src/ui/tab_duplicate.hpp`; wiring in `App::duplicate_tab`, the chord, a `duplicate tab` palette command and both tab context menus. A success toast names the clone. Clone, independence and insert-index tests.
- **Word wrap toggle.** `Ctrl+Alt+W` flips the editor's wrap preference, persisted in `settings.json` as "word_wrap" like the other toggles — an absent key or wrong-typed value keeps the off default (`wrap::toggled` / `from_settings` / `to_settings` in `src/ui/word_wrap.hpp`); also a settings-modal checkbox and a `toggle word wrap` palette command. Persistence round-trip and junk tests.
- Version bumped to 0.73.0 everywhere; all renders regenerated at six sizes with the new version, a new `-duptab` capture and a new `-wrap` capture.

## 0.72.0 - 2026-12-20

- **Reopen closed tab.** `Ctrl+Shift+T` brings back the most recently closed tab: content (unsaved edits included), name, path, pin state and bookmarks, reinserted at the strip position it closed at — clamped over the live count when the strip kept moving. Pure LIFO stack `reopen::ClosedTabStack` (cap 10, drop-oldest; an empty pop is a no-op) and `reopen::reopen_insert_index` in `src/ui/tab_reopen.hpp`; wiring in `App::close_tab` (push) and `App::reopen_closed_tab` (pop), the chord, a `reopen closed tab` palette command and both tab context menus. A success toast names the restored tab. Stack, cap, clamp and no-op tests.
- **Title-bar uptime.** The window title gains a compact " · up 1h 02m" suffix, refreshed every 30 s (`fx::format_title_uptime` / `title_uptime_suffix` in `src/ui/title_uptime.hpp`; the minor unit zero-pads next to a major one — `1h 02m`, `2d 03h` — minutes-only reads unpadded). Formatter tests for the zero, minutes, hours and days cases.
- Version bumped to 0.72.0 everywhere; all renders regenerated at six sizes with the new version and a new `-reopen` capture showing the restored tab strip with its success toast.

## 0.71.0 - 2026-12-20

- **Activity log kind filter.** Three toggle chips (`info` / `warn` / `error`) at the top of the Activity log viewer: a lit chip shows its kind, a dim one hides it. The info chip covers the non-warning non-error kinds (info, success, update), so a future kind shows by default. Pure pass `log_kind_filter` over the palette-filtered indices (`fx::log_kind_filter` / `log_kind_group` / `LogKindChips` in `src/ui/log_filter.hpp`): stable, order-keeping, out-of-range indices dropped, an empty result falls back to the muted "nothing matches the filters" row. Mapping, hiding, composition-with-the-text-filter and all-off tests.
- **Copy log action.** The Activity log `copy` button now runs a pure join — one line per visible (filtered) entry, newest first, a `warn: ` / `error: ` prefix on those kinds so the plain text keeps the severity (`fx::action_log_copy_text` / `action_log_copy_line` in `src/ui/log_filter.hpp`) — and a success toast names the copied line count. Join, prefix and filter-pipeline tests.
- Version bumped to 0.71.0 everywhere; all renders regenerated at six sizes with the new version and the kind chips in the activity-log capture (warn dimmed, its row hidden).

## 0.70.0 - 2026-12-20

- **Hub list import/export.** `Export lists` / `Import lists` in the hub modal write/read `workspace/caesium-hub-lists.json`: favorites, recent history and run counters in the hub.json schema plus a `"schema":"caesium-hub-1"` mark. Import merges run counters as the max of the two sides, unions favorites (local order first), caps the merged recent history at 20 and leaves every unknown source key intact. Pure helpers `hub_lists_export_json`, `hub_lists_import_json`, `hub_lists_merge_runs` / `_favorites` / `_recent` in `src/ui/hub_transfer.hpp`; a foreign schema key is a refused order, a missing one (plain hub.json) is accepted. Round-trip, merge-max, union, unknown-source and junk-body tests.
- **Backup now.** A `backup now` status-bar button triggers the same save the backup reminder points at, with a success toast naming the written path and a cooldown toast inside the 60 s gate. Pure gate `backup_can_run_again` in `src/ui/backup_now.hpp`: free after exactly 60 s, never-run is free, a clock reading behind the last stamp is not. Gate tests.
- Version bumped to 0.70.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version, the hub capture showing the lists-exchange buttons and a new `-backupnow` capture showing the status-bar button with its toast.

## 0.69.0 - 2026-12-20

- **Session summary export.** A `summary` button in the Activity log footer and a `copy session summary` command in the Ctrl+K palette put one compact JSON line on the clipboard: `{"version":...,"uptime_seconds":...,"session":{"events":...,"errors":...,"warnings":...,"span_seconds":...},"toasts":{"info":...,"success":...,"error":...}}`. Key order is fixed by the builder (`fx::session_export_json` in `src/ui/session_export.hpp`), a negative uptime or span reads as zero, and the toast counts come from the same toast ring the viewer shows. Pure builder with stable-key-order and zero-case tests.
- **Script Hub sort by runs.** A `Sort by runs` checkbox in the hub modal reorders the visible rows by the per-listing run counter, most run first (`fx::hub_rows_by_runs` in `src/ui/hub_sort.hpp`); ties keep the ranked listing order, never-run listings sort as zero runs, and turning the toggle off restores the filter ranking. Stable-sort helper with tie and zero tests.
- Version bumped to 0.69.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version and the hub capture showing the ticked sort toggle with the reordered rows.

## 0.68.0 - 2026-12-20

- **Toast history in the activity log.** Faded toasts no longer vanish: `App::toast` and the script warn/error drain path record every toast into a `fx::ToastHistory` ring (the last 50, mutex-guarded append + cap in `src/ui/toast_history.hpp`), and the Activity log viewer shows a `recent toasts (N)` section at the bottom — time, tinted kind, text, newest first — with its own `clear` button. Ring tests cover the cap, the drop-oldest order, the fields and clear.
- **Keyboard-first Script Hub.** In the hub modal, Up/Down move a selection highlight over the ranked rows (accent wash behind the title line, wrapped at both ends, clamped when a shorter filter result comes back, auto-scrolled into view on move) and Enter runs the highlighted row — the top scored row when no arrow has moved it — only while a search filter is active and the search box is not the focused field. Pure helper `hub_selection_move` in `src/ui/hub_search.hpp` with clamp/wrap/empty tests.
- Version bumped to 0.68.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version, the hub capture showing the selection highlight and the activity-log capture showing the recent-toasts section.

## 0.67.0 - 2026-12-20

- **Script Hub filter ranked by the palette scoring.** The hub filter box reuses `palette_score` (prefix > word start > substring) over title, game and source; ties keep the listing order and an empty result draws the muted `no scripts match this filter` row. Pure helpers `hub_row_score` / `hub_search_rows` in `src/ui/hub_search.hpp`; test-ui covers the score ladder, the gating (source, keyless, favorites-only, recently-run-only) and the empty result.
- **Script Hub run counters.** Each row shows `· N runs`; counts live in `hub.json` under `"runs"` keyed `source:id`, incremented on `Run` and never persisted when zero. Pure helpers `run_count` / `bump_run` plus the extended `meta_to_json` / `meta_from_json` in `src/common/scripthub.cpp`; `test-common` covers the counter, the round trip and the junk-value skips.
- Version bumped to 0.67.0 everywhere; renders regenerated at six sizes with the hub capture showing the run counts.

## 0.66.0 - 2026-12-20

- **Script Hub opens for real.** `draw_hub_modal()` was defined but never called after `draw_log_modal()`, so the hub window never appeared; the call is wired in and `preview_hub()` closes the Activity log modal left open by the previous capture. The `-hub` render now shows the Script Hub at all six sizes.
- **Favorites, recently-run history and filters in Script Hub.** `Star`/`Unstar` per row, `Run` pushes the listing onto a 20-entry history, both persisted to `hub.json` (`favorites`, `history`, `source:id` keys), plus `Favorites` and `Recently run` filter checkboxes and a `N starred · M recent` readout. Pure helpers in `src/common/scripthub.cpp`; `test-common` covers keys, toggling, history cap/dedupe, combined filters and the JSON round trip (49/49).
- **Export table helpers for the resolver.** `pe::export_names` / `pe::find_export` in `src/inject/pe_map.cpp` walk the export directory of a laid-out image with bounds checks, report forwarders (`KERNEL32.Foo`, RVA 0) and match the exact import string. Tests: a synthetic `MSVCP140.dll` import named `?AU_Crt_new_delete@std@@` resolves only by its full mangled name; the stripped `Query_perf_counter` fails with the full name in the error; live System32 MSVCP140, winhttp and bcrypt exports resolve from the real mapped PEs (test-inject log: `msvcp140.dll / winhttp.dll / bcrypt.dll mapped from System32 in target`), and kernel32 forwarders are detected. `test-inject` 24/24, `ctest` 5/5.
- Version bumped to 0.66.0 everywhere; 264 renders regenerated at six sizes.

## 0.65.0 - 2026-12-20

- **Close safeguard for unsaved edits.** With unsaved edits in at least one buffer, clicking the window close affordance (the title bar X, `Alt+F4`) shows a one-time confirm strip (`N unsaved edits — leave anyway?`, with `stay` and `leave anyway`) instead of losing them. Confirming starts a five-minute grace window: a quick double-close still closes, and after the grace the strip asks again. Clean buffers close without asking. The decision logic (`should_confirm_close`, `close_confirm_text` in `src/ui/close_guard.hpp`) is pure with test-ui coverage; the hook is a `WM_CLOSE` check in the window proc that raises the strip and lets the five-minute grace through.
- **Auto-tab switcher locked in with tests.** `Ctrl+Tab` cycles to the next open tab and `Ctrl+Shift+Tab` to the previous, wrapping at both ends, through the pure `next tab index` helper (`cycle_index` in `src/common/nav.cpp`); the edge tests for wrap, a single tab, two tabs and the shift direction are all in test-common.
- Version bumped to 0.65.0 everywhere; renders regenerated at all six sizes with a new `-close` capture.

## 0.64.0 - 2026-12-20

- **Word count in the status bar.** A live muted `N words · M chars` segment for the active buffer, next to the cursor readout — words are whitespace-separated runs, the character count excludes the trailing newline (a UTF-8 multibyte character counts once), and an empty buffer draws no segment at all. The counter is allocation-free and walks the same text the status bar already reads. Pure logic (`count_words`, `count_chars`, `word_count_segment` in `src/ui/word_count.hpp`) with test-ui coverage.
- **Go to line in the Ctrl+K command list.** The `Ctrl+G` modal and the Ctrl+P palette already jump; the Ctrl+K commands now carry the same `go to line` entry, dispatched through the same open path with the clamped 1-based line parsing in `src/common/nav.cpp`.
- Version bumped to 0.64.0 everywhere; renders regenerated at all six sizes.

## 0.63.0 - 2026-12-20

- **Tab pinning.** Right-click a tab (in the strip or the sidebar's open-tabs list) and choose `pin`: the tab moves to the front of the tab bar and keeps an accent bar on its left edge; `unpin` puts it back in order. Pinned tabs never drop out of the tab-limit eviction — when the model is full, `Tabs::add` evicts the oldest unpinned tab instead of refusing, and only a bar of nothing but pins shows the usual `tab limit reached`. The pin state persists in the tabs state file, and the parallel editor storage follows the reorder. The pure ordering/eviction helpers (`pinned_first_order`, `first_unpinned_index` in `src/ui/tab_pins.hpp`) have test-ui coverage.
- **Backup reminder.** While the active buffer has been dirty for 20 minutes with no durable snapshot of its current text — not saved, not autosaved, nothing in the edit-history store covering it — a muted one-time strip points at Ctrl+S (`no backup of this edit yet · it only lives in memory · ctrl+s saves`). Dismissing keeps it quiet for the rest of the session; the choice is never persisted. The decision logic (`should_remind`, `dirty_minutes` in `src/ui/backup_remind.hpp`) is pure with test-ui coverage.
- Version bumped to 0.63.0 everywhere; renders regenerated at all six sizes with new `-pins` and `-backup` captures.

## 0.62.0 - 2026-12-20

- **Font size quick-adjust ladder.** The Ctrl+= / Ctrl+- chords (and the keypad +/- variants) now walk the console/editor font size through a readable preset ladder (12, 13, 14, 16, 18, 20, 22, 24, 26, 28 px) instead of free-stepping by 2, with a muted two-second `font N px` toast naming the new size and the usual `· limit` toast at either end; a slider-restore that landed between rungs snaps to the nearest rung in the walking direction. The settings-modal buttons and slider keep their free stepping. The ladder walk, end clamps and off-ladder snapping are pure logic (`font_size_step` in `src/ui/font_zoom.hpp`) with test-ui coverage.
- **Focus mode.** `Ctrl+Alt+F`, an appearance-section toggle in the settings modal and a command in both palettes: while the main editor owns keyboard focus, the sidebar tool tiles hide outright and the banner strips dim to 55% so the script is the only thing on screen — the output filter chips and copy/clear stay, they are part of the working surface. Off again (or clicking away) restores everything instantly; the toggle is saved in settings.json as `focus_mode`. The visibility/alpha helpers (`focus_chrome_visible`, `focus_chrome_alpha` in `src/ui/focus_mode.hpp`) are pure with test-ui coverage.
- Version bumped to 0.62.0 everywhere; renders regenerated at all six sizes with a new `-focus` capture.

## 0.61.0 - 2026-12-20

- **Clipboard settings export/import.** The settings modal gains `copy settings` and `paste settings`: copy serialises the effective settings — theme, mode, reduce motion, follow, output filters, console height, font size, window and overlay opacity, format-on-save and indent, autosave, auto-attach, auto-exec — as one versioned JSON payload (`{"format":"caesium-settings","version":1,...}`) onto the clipboard; paste validates it back and only then applies, so invalid JSON, a wrong format marker or an out-of-range field shows an error toast and never touches a single field. Both are also in the Ctrl+P palette and the Ctrl+K command list. The payload struct, serialisation and strict validation live in `src/ui/settings_transfer.hpp` with test-ui coverage (round-trip, defaults round-trip, garbage rejection with the output-untouched guarantee).
- **First-run tips.** On the very first run — no `tips_seen.txt` marker next to `settings.json` — the workspace opens a short three-tips strip (Ctrl+P palette, Ctrl+K command list, Ctrl+Alt+T cycle theme) with a `got it` button that writes the marker so it is never shown again; the corner X counts as a dismissal too, and a failed marker write still keeps the strip quiet for the rest of the session. Never shown in the render harness's temp data root. The should-show state machine (`should_show_tips`) and the pinned tip list live in `src/ui/first_run.hpp` with test-ui coverage.
- Version bumped to 0.61.0 everywhere; renders regenerated at all six sizes with a new `-tips` capture.

## 0.60.0 - 2026-12-20

- **Session stats footer.** The activity log footer now sums the ring into one compact line: total events, error and warn counts, and the oldest-to-newest span formatted human (`14 events · 2 errors · 6m span`; `0 events` on an empty ring, error/warn segments appear only when nonzero, a ring crossing midnight adds a day to the span). With an active filter the line keeps the ` · N shown` / ` · nothing matches the filter` tail. Parsing, span formatting and the line assembly are pure logic in `src/ui/session_stats.hpp` with test-ui coverage.
- **Quick theme cycling.** `Ctrl+Alt+T` cycles to the next skin in the themes panel list live (wrapping from the last skin back to the first), with the same `theme · <name>` toast the panel rows fire; the chord and the command are also in the Ctrl+P palette, the Ctrl+K command list and the F1 shortcuts sheet. The wrap/clamp logic is pure (`theme_cycle_next` in `src/ui/theme_cycle.hpp`) with test-ui coverage.
- Version bumped to 0.60.0 everywhere; renders regenerated at all six sizes with the refreshed `-actionlog` capture showing the stats footer.

## 0.59.0 - 2026-12-20

- **Activity log.** A session-only ring of the last 200 user-relevant events (toasts fired, settings saved, theme changes, update checks, attach/disconnect, warn and error console lines) with a viewer: timestamped rows newest first, kind tinted, a filter box reusing the palette scoring, copy-to-clipboard and clear. Open from the sidebar `Activity` button or the Ctrl+K command list. Ring, clock formatting and filtering live in `src/ui/action_log.hpp` with test-ui coverage; nothing is persisted.
- **Update check schedule indicator.** The version pill tooltip and the updates panel show when the next automatic check fires (`next check: in 9m 41s`, `next check: due now`); the pure helpers `next_check_in`/`next_check_line` extend `src/common/update_schedule.hpp` with test-ui coverage.
- Version bumped to 0.59.0 everywhere; renders regenerated at all six sizes with a new `-actionlog` capture.

## 0.58.0 - 2026-12-20

- **Live diagnostics panel.** The sidebar tools grid, the Ctrl+P palette and the Ctrl+K command list all open a Diagnostics panel: the attached core's diagnostics reply flattened into key-value rows — pid, uptime, mode, version, init state (`ok` / `degraded` / `waiting`) and the `init_error` line when the core runs degraded, then the pipe name — refreshed every 2 s while the panel is open on the existing Diagnose/Diagnostics round-trip, with a muted "last refresh" line and a manual `refresh now` button. Detached, the panel asks for a target instead of showing stale data.
- **Status-bar uptime clock.** A toast-free `up 1h 23m` counter in the status bar (both simple and advanced layouts), counting session uptime since the workspace process started. Uptime formatting, the row layout and the refresh line are pure logic in `src/ui/diagnostics.hpp` with unit tests (`test-ui`).
- Version bumped to 0.58.0 everywhere; renders regenerated at all six sizes with a new `-diagnostics` capture.

## 0.57.0 - 2026-12-20

- **Degraded-core banner.** While the attached core reports a non-empty `init_error` in its diagnostics, a persistent warning strip sits at the top of the window (amber edge, the message, a dismiss `x` pinned to the right). Dismissing hides the current message for the session only — nothing is written to disk — and a different message re-opens the strip; a healthy report clears it. The strip eases in over 160 ms (opacity ramp plus the height settling) and reduce motion skips the animation. The dismiss state machine is pure logic in `src/ui/status_banner.hpp` with unit tests (`test-ui`).
- **Settings search.** The settings modal gains a full-width `search settings` field: an empty query shows every row, otherwise the same palette scoring that ranks Ctrl+K commands (prefix > word-start > substring, case-insensitive) filters rows and section headings by label and keywords (`opacity`, `autosave`, `attach`, ...). Keywords and row visibility live in `src/ui/settings_search.hpp` reusing `palette_score`, with unit tests (`test-ui`).
- Version bumped to 0.57.0 everywhere; renders regenerated at all six sizes with new `-banner` and `-settings-search` captures.

## 0.56.0 - 2026-12-20

- **Command palette (Ctrl+K).** Centered overlay with every command and action: switch theme (one row per skin), cycle accent preset, toggle rgb cycling, open the themes panel, open each tab, check for updates, save settings, keyboard shortcuts. Type-to-filter with prefix > word-start > substring scoring, arrow keys move the selection, Enter runs, Esc closes; every action confirms with a toast. Pure filtering/scoring logic lives in `src/ui/command_palette.hpp` with unit tests (`test-ui`).
- **Tab history.** The last visited tab is saved as `last_tab` in `settings.json`, restored clamped on launch (`clamp_last_tab` refuses junk and empty states) and shown as a toast-free `last tab: X` status-bar hint.
- Version bumped to 0.56.0 everywhere; renders regenerated at all six sizes with a new `-commands` capture.

## 0.55.0 - 2026-12-20

- **Toast notifications.** Success/info/error toasts (green tick, accent dot, red edge) stack bottom-right, auto-dismiss after ~4 s and fade out over the final 350 ms — opacity only, no transform, and `reduce motion` skips the fade. Fired when settings are saved, themes or accent presets change, RGB cycling toggles, presets/exports land and an update is found. Pure timing lives in `src/ui/toast_fx.hpp` with unit tests (`test-ui`).
- **Overlay opacity slider.** Settings > appearance gains `overlay opacity` (50-100 %): the alpha of the whole drawn menu via ImGui `style.Alpha`, independent of the window fade. Default 100 %, persisted in `settings.json` as `overlay_opacity`.
- **Keyboard shortcuts.** `Ctrl+T` cycles accent presets and `Ctrl+Shift+R` toggles RGB cycling. To keep every chord single-purpose, new tab moved to `Ctrl+N` and attach Roblox to `Ctrl+Alt+R`. The shortcuts sheet (F1) and the settings modal now carry an `info` section with the version line and the full shortcut table.
- Version bumped to 0.55.0 everywhere; renders regenerated at 1920x1080, 1440x900 and 390x844 with a new toast-corner capture.

## 0.54.0 - 2026-12-20

- **Themes panel.** New `themes` button in the topbar opens a sheet with every skin, eight accent presets (mint, violet, amber, rose, cyan, lime, magenta, steel — fixed hues applied on top of any skin) and the RGB accent cycle on one surface. The accent choice and the cycle state persist in `settings.json` (`accent`, `rgb`); RGB cycling recolours any skin's accent set over time and can be turned off from the panel or the topbar chip.
- **Update pill, always visible.** The topbar shows the update state at rest ("updates" / "checking" / "up to date"), not only when a release is waiting. The tooltip carries a one-line changelog; the click opens the updates panel with the full notes, download and install.
- **Micro-animations, reduced-motion aware.** The themes sheet enters with a 160 ms alpha ramp and a 6 px drop, the update dot breathes while a release waits, and the topbar/themes button keep the eased hover — all of it frozen instantly by the persisted `reduce motion` setting.
- Renders regenerated at 1920x1080, 1440x900 and 390x844.

## 0.53.1 - 2026-12-20

- **Boot trace for the mapped core.** `dllmain.cpp` writes `%TEMP%\caesium-<pid>-boot.log` with kernel32 only (attach, CreateThread result and error, thread entry, CaesiumStart result, exception code). When the pipe never opens on a CI runner, the test prints the core log and this boot trace.
- **ProcessPrng is never a fail-closed stub.** When `bcryptprimitives.dll!ProcessPrng` (the OS random source VCRUNTIME/MSVCP use for the security cookie and std::thread state) cannot be resolved from the mapped module, it forwards to the real `advapi32.dll!SystemFunction036` (RtlGenRandom) mapped in the target instead. A fail-closed stub there stopped the core worker thread before it opened its pipe on Windows Server 2025.
- Tests: `test-inject` 22/22 local, `ctest` 4/4.

## 0.53.0 - 2026-12-20

- **The core pipe always opens.** A failed sandbox boot used to kill the engine before the pipe server started, so the host only saw `could not reach the core pipe` with no reason. The engine now runs degraded: the pipe answers, every execute replies `{ok:false,error:"core init failed: ..."}` and Diagnose carries `init_error` — the pending "could not reach the core pipe for pid ..." reports WHY.
- **CI evidence for a silent bare target:** when the mapped core never serves the pipe, `test-manual-map` prints the target's own `%TEMP%\caesium-<pid>.log` before failing, so the next red run names the real cause.
- Tests: `ctest` 4/4 (inject 2.7 s local), `test-inject` all green.

## 0.52.4 - 2026-12-20

- **Fixes the bare-target crash on Windows Server 2025 (CI red in 0.52.3 with `target exit 0xc0000005`).** `msvcrt.dll`, mapped as a child of `winhttp.dll`'s tree, ran its DllMain outside the loader list and crashed the target. Helper modules past depth 0 now skip DllMain for `msvcrt.dll` only; the CRT/CNG family the core calls directly still runs it.
- **Write failures now report offset, size, base, pid and target exit code.**
- **Tests:** `test-inject` 22/22, `ctest` 4/4.

## 0.52.3 - 2026-12-20

- **Fixes the red CI since 0.52.0 (`map bcrypt.dll from System32 failed: WriteProcessMemory failed (GetLastError=5)`).** On Windows Server 2025, mapping `winhttp` + `bcrypt` followed deep imports (`wintrust` -> `wldp` -> `sxs` -> ...) into ~500 loader-only system DLLs and the next write failed with error 5. Real mappings now stop at depth 2; deeper missing imports get the no-op or `STATUS_UNSUCCESSFUL` stub, loaded modules still resolve to their real export, and ordinals past that depth get a fail-closed stub instead of aborting the map.
- **Mapped helper DLLs use the core image's safe write order:** allocate `PAGE_READWRITE`, write in 64 KB chunks with a short retry, then `VirtualProtectEx` per section. A failed write reports offset, size, base, pid and target exit code.
- **Tests:** `test-inject` 22/22 (bare static-CRT target maps MSVCP140, VCRUNTIME140, ucrtbase, winhttp, bcrypt from System32 and answers through the pipe), `ctest` 4/4.

## 0.52.2 - 2026-12-20

- **Import stubs no longer have a pool limit.** Every stub has one of two behaviours (success no-op, or `STATUS_UNSUCCESSFUL`), so both now live at two fixed slots in the stub page written once; any number of imports can share them. On a Windows build whose `bcrypt.dll` imports `api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation`, mapping `winhttp` + `bcrypt` + their dependency tree filled the old per-import stub pool; the next import that needed a stub returned 0 and the whole map aborted with `cannot write a stub`. That cannot happen now.
- **Dependencies already loaded in the target keep their real base** instead of a second mapped copy.
- **Tests:** `test-inject` 22/22 (bare static-CRT target maps `MSVCP140.dll`, `VCRUNTIME140.dll`, `ucrtbase.dll`, `winhttp.dll`, `bcrypt.dll` from System32 and answers through the pipe), `ctest` 4/4.

## 0.52.1 - 2026-12-20

- **Stub pool enlarged: 24,576 import stubs in a 256 KB page (was 8,192 in 128 KB).** On a Windows build whose `bcrypt.dll` imports `api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation`, mapping `winhttp` + `bcrypt` + their dependency tree filled the old 8,192-slot stub pool; the next import that needed a stub failed with `cannot write a stub`, which surfaced as `bcrypt.dll: cannot resolve api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation` and aborted the whole map. The pool now holds 24,576 stubs and the thunk area moved after them.
- **Dependencies already loaded in the target keep their real base.** When a module mapped from System32 imports something that is already loaded in the target (module list or PEB), the mapper uses that base instead of mapping a second copy.
- **Tests:** `test-inject` 22/22 (including the bare static-CRT target that maps `MSVCP140.dll`, `VCRUNTIME140.dll`, `ucrtbase.dll`, `winhttp.dll` and `bcrypt.dll` from System32), `ctest` 4/4, CI green on Windows Server 2025 and Windows 11.

## 0.52.0 - 2026-12-20

- **Manual map fixes the real Roblox failure (`MSVCP140.dll!Query_perf_counter ... cannot write a stub`, `winhttp.dll -> safe stub (fail closed)`).** The mapper now resolves every import of the core for real, before the image is written:
  - **Modules absent from the target are mapped from System32**: `MSVCP140.dll`, `MSVCP140_1/2/ATOMIC_WAIT/CODECVT_IDS`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`, `ucrtbase.dll`, `winhttp.dll`, `bcrypt.dll` and their dependency tree (relocations, imports resolved recursively up to depth 8, exports by RVA from a local instance). No `LoadLibraryW` in the target, no fail-closed stub for any import the core needs.
  - **Real modules mapped or target module list**: a module already in the target (toolhelp snapshot or PEB loader list) resolves by base + RVA; a module that is not there is mapped from its System32 PE.
  - **Delay-load imports** (data directory 13, RVA and legacy VA forms) are resolved too: `bcrypt.dll` -> `bcryptprimitives.dll`, `winhttp.dll` -> `bcryptprimitives.dll` and friends.
  - **Loader-only DllMain quirks handled in mapped modules:** `LdrDisableThreadCalloutsForDll` is a success no-op stub (the module is not in the loader list), `GetModuleHandleExW(FROM_ADDRESS/UNCHANGED_REFCOUNT, self)` answers the mapped base through a small thunk so `bcrypt.dll` DllMain succeeds, the stub/thunk page is enlarged to 128 KB (8192 slots) and stays alive after attach, and a mapped module records `msvcp140.dll: DllMain returned 0` or `the target process exited after mapping <dll>` instead of failing later with a bare access denied.
  - **API sets** (`api-ms-win-*` and `ext-ms-win-*`) ask the local loader first for the real host of this Windows build (`ucrtbase`, `kernelbase`, `user32`, ...), then the family table.
  - **Root causes found:** the stub pool was capped at 96 entries and `MSVCP140` (86), `VCRUNTIME140` (15), `VCRUNTIME140_1` (1) and (when ucrtbase is absent) the 97 `api-ms-win-crt-*` imports overflowed it -> "cannot write a stub"; and `ucrtbase.dll` / `MSVCP140.dll` were not in the map allow-list, so Roblox (no CRT DLLs loaded) could never resolve them.
- **Evidence:** new `inject-target-bare.exe` (static CRT, only `kernel32.dll` imported, like Roblox: no MSVCP140, VCRUNTIME140, ucrtbase, winhttp or bcrypt loaded) -> `manual_map_into_a_bare_target_maps_the_cpp_runtime_and_serves_the_pipe` maps all five from System32 and the core answers `print('bare map hello')` through the pipe. `test-inject` 22/22, `ctest` 4/4. The next real line in the game (Hyperion page guard after DllMain) is reported by the existing guard check.

## 0.51.0 - 2026-12-20

- **`debug.getstack(level, index)` is real.** It reads the running frame: `index 0` is the current line, then the frame's stack slots (arguments, locals and temporaries) straight from the Luau call info. New `debug.setstack(level, index, value)` writes a slot back. The sandbox now compiles scripts with line info (`debugLevel = 1`), so the line number is non-zero.
- **`getscriptfromthread(thread)` is real.** `getscriptclosure(script)` remembers which script a closure came from; a coroutine created from that closure maps back to the script (`threadfunction_raw` reads the thread's function through Luau internals).
- **Probe evidence:** `debug.getstack(1, 1..4)` -> `A B local-x 42`, `debug.setstack(1, 4, 99)` -> `y == 99`, `getscriptfromthread(coroutine.create(getscriptclosure(s)))` -> `TestScript`.
- **Still nil:** `getnamecallmethod()` (the sandbox has no userdata `__namecall` path). Documented in `docs/SUNC.md`.
- **Tests:** new block in `tests/test_core_e2e.cpp`; `ctest` 4/4, `test-inject` 20/20.

## 0.50.0 - 2026-12-20

- **API-set schema for `api-ms-win-*` imports.** Every API-set contract now resolves through its host DLL that is already loaded in the target (or mapped from System32): `api-ms-win-crt-*` → `ucrtbase.dll`, `api-ms-win-core-*` → `kernelbase.dll`, `api-ms-win-core-com/winrt*` → `combase.dll`, `api-ms-win-security/service-*` → `advapi32.dll`, `api-ms-win-eventing-*` → `sechost.dll`, `api-ms-win-shcore*` → `shcore.dll`, `api-ms-win-shell*` → `shlwapi.dll`; unknown families ask the local loader for the real host. If no host resolves, the import gets a safe stub — the map never aborts and never asks the game to load the API-set name.
- **Never abort on a missing DLL:** the winhttp/msvcrt/advapi32 System32 mapping and bcrypt module-list/stub paths stay; an absent DLL is mapped from its System32 PE, else stubbed (cleanup calls no-op, the rest fail closed).
- **Mandatory update gate kept:** check at open and every 10 min, download, SHA-256 verify, install and relaunch; inject and sandbox are locked while the build is older than latest, short changelog in the modal.
- **Instance explorer and Problems tab:** verified and re-rendered at 1920/1440/390.
- **Tests:** new API-set host checks and absent-DLL checks; `test-inject` 20/20, `ctest` 4/4. The live manual-map of the core still resolves `winhttp.dll` from System32. **Not verified against live Roblox: the next line (whitelist `NO_ACCESS`, dead thread) can only come from the game.**

## 0.49.0 - 2026-12-20

- **Manual map maps `msvcrt.dll`, `advapi32.dll` and `winhttp.dll` from System32** when the target lacks them (relocations, recursive imports resolved the same way up to depth 3, DllMain run), with real exports by RVA from a local instance. Safe stubs remain only for UI stacks and anything that cannot be mapped. No `LoadLibraryW`/`LdrLoadDll` request is ever made to the game.
- **Import trace:** `CAESIUM_MAP_TRACE=1` (opt-in, zero cost when unset) prints how each import resolved; the same trace rides in the attach error, so the next real line (whitelist `NO_ACCESS`, dead thread) is visible.
- **Pipe diagnostics:** a clear line when the manual-mapped core pipe does not appear; newline escape fixed.
- **Tests:** `inject-target` loads `advapi32` and `msvcrt` like a normal desktop process; manual-map test maps `winhttp` from System32 (test-inject 22/22).

## 0.48.0 - 2026-12-19

- **Manual map maps missing system DLLs from System32.** When the target does not have a DLL loaded (`winhttp.dll`, `advapi32.dll`, `sechost.dll`, `rpcrt4.dll`, `msvcrt.dll`, ...), the mapper no longer aborts and no longer asks the game to load it: it parses the System32 PE, relocates it, resolves its imports (recursively mapping other missing modules, up to depth 3), writes the image and runs its DllMain. Exports of a mapped module resolve by RVA from a local instance (forwarders included). UI stacks (`user32`, `gdi32`, ...) and anything that cannot be mapped fall back to a safe stub. A per-import trace is printed with `CAESIUM_MAP_TRACE=1` and carried in the attach error; the live whitelist check (`NO_ACCESS after DllMain`) still reports the next real line.
- **Mandatory update:** check at open + every 10 min + on focus, auto-download, SHA-256 verify, auto install and relaunch; inject and sandbox are locked while a newer release is pending. Short changelog in the update modal.
- **Instance explorer:** real modal with services/children tree, filter, refresh, path insert.
- **Problems tab:** real modal listing warnings and errors with counts, jump to line, copy and clear.
- **Sidebar:** new explorer and problems tiles (4th row), icons for both.
- **Lighter on weak PCs:** no new timers or pollers, event-driven explorer, short animations with reduce-motion.
- Renders regenerated.

## 0.47.0 - 2026-12-19

- **Manual map no longer dies on `winhttp.dll` either.** Ezur's 0.44.0 trace showed bcrypt resolved from the target module list and then `cannot resolve WINHTTP.dll!WinHttpAddRequestHeaders (the target refused to load winhttp.dll)`. The mapper now never aborts because the target refuses to load a DLL: any system module (winhttp, ncrypt, sechost, ...) that is not loaded in the target resolves to a safe stub in the remote stub page (`generic_stub_kind`: cleanup/release calls such as `WinHttpCloseHandle`, `Release*`, `Free*`, `Destroy*` are `STATUS_SUCCESS` no-ops; everything that opens, sends or queries fails closed with `STATUS_UNSUCCESSFUL`), with a trace line `<module>!<name> -> safe stub (<kind>, module not loaded in target)`. Non-system runtime DLLs still try a remote load first and fall back to the same stub if refused. No `LoadLibraryW` of system DLLs in the target. `test-inject` 20/20 with new generic-stub checks. **Not verified against live Roblox: the next line after this fix can only come from the game.**
- **Renders regenerated** with the 0.47.0 build.

## 0.46.0 - 2026-12-19

- **Manual map no longer dies on `bcrypt.dll`.** The mapper asked the target to `LoadLibraryW("bcrypt.dll")`; Hyperion hooks `LdrLoadDll` and refused it (`cannot resolve bcrypt.dll!BCryptDestroyHash (the target refused to load bcrypt.dll)`). Imports now resolve against modules the target already has: `remote_module_base()` reads the module snapshot and falls back to the PEB loader lists (`PebBaseInformation` -> `PEB->Ldr` InLoadOrder list with `ReadProcessMemory`), then applies the base delta to the local export. API-set CRT imports (`api-ms-win-crt-*`) resolve through the target `ucrtbase.dll`. When `bcrypt.dll` is not loaded in the target, CNG imports get safe stubs in the remote stub page: cleanup calls (`BCryptDestroyHash`, `BCryptCloseAlgorithmProvider`, `BCryptFreeBuffer`, ...) are `STATUS_SUCCESS` no-ops, hashing calls fail closed with `STATUS_UNSUCCESSFUL`. `bcrypt.dll` and `ncrypt.dll` are never loaded through `LoadLibraryW` in the target; other system modules try the target module list first. On failure the error carries a trace of how each module resolved (`bcrypt.dll from target module list, base 0x...` or `bcrypt.dll!BCryptDestroyHash -> safe stub (no-op, ...)`), so the next real line after this fix is visible in the attach status. `test-inject` 20/20 (live manual map of the core into `inject-target.exe` now exercises the stub path; new module lookup / protected module / stub kind checks). **Not verified against live Roblox.**
- **One-click update install hardened.** `apply_update()` waits for this process to exit, copies the SHA-256 verified `caesium.exe` over the running executable with up to 25 retries (2 s apart) and restarts it; delays use `ping` instead of `timeout`, which fails under a windowless `cmd`. Settings and scripts are not touched (they live in `%APPDATA%\Caesium`).
- **`--render` never attaches to a live game.** `App::set_render_mode(true)` disables wait/auto-attach during offscreen frame capture, so regenerating renders cannot inject into a running Roblox.
- **Renders regenerated** with the 0.46.0 build.

## 0.45.0 - 2026-12-19

- **Go to matching bracket (`Ctrl+B`).** New `src/common/brackets.*`: `brackets::match(text, cursor)` finds the `()`, `[]` or `{}` partner of the bracket at or directly before the cursor, in both directions, tracking nesting across all three kinds. Lua strings (`'...'`, `"..."`, `[[...]]`, `[=[...]=]`) and comments (`-- line`, `--[[...]]`, `--[=[...]=]`) are skipped so a quoted bracket never closes a real one; unbalanced, mismatched and non-code brackets fail with an English message shown as a toast. Wired to the editor context menu, the command palette (`go to matching bracket`), the F1 shortcuts sheet and the raw key chord so the editor cannot swallow it. `test-common` adds three cases (nesting and both directions, strings/comments/escapes, unmatched and mismatched input).
- **Renders.** No layout change; the headless `--render` pass was run to a temp folder to confirm all 186 frames still capture without failures, so `docs/renders` is unchanged.

## 0.44.0 - 2026-12-19

- **Injector Hyperion guard chain.** Auto mode tries `LoadLibraryW` (unload retry) → manual map → manual map with watcher threads suspended (`CAESIUM_INJECT_MODE=manual-suspend` selects the last; `hyperion_guard.*`). Post-map check 180 ms after `DllMain` with `VirtualQueryEx`: a mapped image marked `NO_ACCESS`/`PAGE_GUARD` (Hyperion page guard) fails with a clear error and is retryable. Bounded memory scan (images, private executable, no-access, guard pages) for diagnostics; watcher thread suspend/resume by module name (`RobloxPlayerBeta.dll/.exe`/Hyperion). Import resolution now also tries the full path of the local module and `System32\<module>` when the target refuses a bare `LoadLibraryW` (seen with `bcrypt.dll` on the live client). `test-inject` 19/19; `docs/AC_RESEARCH.md` new (sources and next steps). Not verified against live Roblox.
- **UI redesign.** Deep ink palette with three surface steps and electric mint accent, 58 px topbar with accent glass wash, 284 px rail, 3x3 tool tile grid with vector icons and lit toggles, `problems` chip in the console header, clipped session card text. Single version pill. 186 renders regenerated.
- **Renders regenerated** with the 0.44.0 build.

## 0.43.0 - 2026-12-19

- **Auto-update fixed.** The updater checked once at launch and then reused a 6-hour cache; with no periodic or focus re-check a release published while 0.40.0 stayed open was never seen. `UpdateService` now gets a background check every 10 minutes and a throttled re-check (at most once a minute) when the window regains focus (`src/common/update_schedule.hpp`, test in `test-portable`); the cache TTL equals the check interval. A failed check keeps the update chip visible (`update error`) so `check now` is reachable, and the cache parser tolerates a missing `checked_at`.
- **Renders regenerated** with the 0.43.0 build.

## 0.42.0 - 2026-12-19

- **Manual-mapping x64 injector.** When the client accepts the DLL and unloads it at once (Hyperion), `inject()` switches to a manual mapper (`src/inject/pe_map.*`, `src/inject/manual_map.*`): PE32+ validation with bounds checks, in-memory layout, DIR64 relocations, imports resolved inside the target (by name and ordinal), TLS callbacks, section protections and `DllMain(base, 1, 0)` through a RIP-relative stub, with hard caps and fail-closed errors. `CAESIUM_INJECT_MODE=manual|loadlibrary|auto` selects the policy. Live end-to-end test manual-maps the real core into `inject-target.exe`, connects the pipe and runs `print(...)`; `test-inject` is 14/14. Not verified against real Roblox.
- **Sandbox globals and honest sUNC probe.** New `http::post` (WinHTTP POST with retries) backs `HttpPost`, `HttpPostAsync`, `game:HttpPost`, `game:HttpPostAsync` and `request{Method="POST"}`; the `rconsole*` family is registered (windowless, `rconsoleinput` returns ""); `__caesium_sunc_report()` writes `%APPDATA%\Caesium\sunc_report.txt` and diagnostics carry `runtime.sunc` (`81 of 81 documented names callable in the sandbox; official test must run in Roblox`). Player-mode seeding of `game.PlaceId/GameId` and `Players.LocalPlayer` from the memory read is in place.
- **UI.** Window opacity setting (55-100 %, `WS_EX_LAYERED`), command palette quick actions (settings, shortcuts, RGB, simple mode, Script Hub, Environment, check updates, close other/all tabs) and a tab right-click menu (close, close other tabs, close all tabs).
- **Renders regenerated** with the 0.42.0 build.

## 0.41.0 - 2026-12-19

- **The player bridge reads Roblox memory with the live offsets.** New `player_memory` resolves `module_base + FakeDataModel.Pointer -> FakeDataModel -> RealDataModel -> DataModel`, walks the DataModel children to `Players`, reads `Player.LocalPlayer` and its name (`PlaceId`, `GameId`, `DataModel`, `Players`, `LocalPlayer`, `children_scanned`), validates every pointer and fails closed (`not in a game yet`, `still joining`). `parse_offsets_document` no longer drops large offsets (FakeDataModel.Pointer is an RVA). Diagnostics now refresh the player read every 5 s while in Player mode. Covered by a new `test-common` fixture with a fake memory image and the real live offsets (44/44).
- **Injector retries the unload race.** `inject()` retries the full `LoadLibraryW` up to 3 times (250 ms apart) when the client unloads the DLL right after accepting it; access denied or missing DLL are not retried. `docs/ATTACH_RESEARCH.md` records why plain `LoadLibraryW` does not survive Hyperion and what a manual mapper still needs.
- **UI polish and F1 shortcuts sheet.** Glass accent wash and top highlight on the topbar and session card, active script glow, an animated spinner (static with reduce motion) while waiting for a game/core, a `?` chip in the topbar (also at 390 px) and a shortcuts sheet (F1, the `?` chip or Settings > tools, Esc closes) listing every real key binding; `docs/FEATURES.md` compares caesium with Potassium, Wave, Solara, Delta and Swift and lists the open gaps; `-shortcuts` captures added.
- **Renders regenerated** with the 0.41.0 build (186 frames, including the shortcuts sheet).

## 0.40.0 - 2026-12-19

- **Build offsets are used, not just fetched.** `offsets::select_player_fields` picks the nine instance fields the player bridge reads (`DataModel.PlaceId`, `DataModel.GameId`, `Player.LocalPlayer`, `Instance.ChildrenStart/ChildrenEnd/Parent/Name`, `Workspace.CurrentCamera`, `FakeDataModel.RealDataModel`) out of the live offsets table (real values today: PlaceId 424, GameId 416, LocalPlayer 280, ChildrenStart 112, ChildrenEnd 8, Parent 96, Name 0, CurrentCamera 1232, RealDataModel 504). A table missing any of them is refused with `offsets for version-<hash> are incomplete (missing ...) - not attaching`; `runtime.offsets_table` lists count, used fields and their offsets, and RUN reports how many build offsets were loaded.
- **Offsets state in the status bar.** The UI asks the core for diagnostics every 5 s while attached and shows the offsets line (`offsets: version-<hash> from rbxoffsets (1520)`) in the status strip, amber when the build has no offsets / is incomplete / unknown (compact bar shows `no offsets`).
- **Tests.** Two new `test-common` cases (real captured fields fixture, fail-closed on missing/non-numeric fields, `ensure` returns the table from fetch and cache).

## 0.39.0 - 2026-12-19

- **Real in-game detection for every launcher.** The Roblox client's command line is only the exe path (no switches), which the old check read as a home launch, and Fishstrap/Bloxstrap/installer logs in the same folder could win as the newest log and flip the state to home/unknown. A bare launch is no longer home; only player logs count (`_player_` in the name); `Client:Disconnect` / `Replicator destroyed` during a teleport no longer return to home. Live proof on the PC: `caesium.exe --probe-state` prints `log=InGame stage=Ready game_loaded=1 ... home=0 in_game_log=1 boot=fishstrap`.
- **Offsets always match the live Roblox build.** New `offset_feed` reads the installed `Versionsersion-<hash>` folder, asks rbxoffsets.com (`/api/v1/windows/version`, `/api/v1/windows/offsets/version-<hash>/json`) with exopanda.com fallback, caches per version in `%APPDATA%\Caesium\offsets\` with a SHA-256 of the payload and a 24 h freshness, and refuses to attach when no offsets are published for that build (`... not available yet - not attaching`). Live today: `version-c1f9d027352b4852` -> 1520 offsets, `version-43c2aca1168645f1` -> 1503.
- **Renders regenerated** with the 0.39.0 build.

## 0.38.0 - 2026-12-19

- **One name, one logo.** The inner topbar no longer repeats the logo tile and the big `CAESIUM` wordmark: the Windows title bar already shows the icon and "Caesium". The topbar now starts with a small version pill (`v0.38.0`) with a soft glass sheen; target picker, attach, Simple/Advanced, RGB, settings and the update chip stay on the right.
- **Renders regenerated** with the 0.38.0 build.

## 0.37.0 - 2026-12-19

- **Game-aware status bar (`src/ui/look.cpp`).** Disconnected no longer always reads `F5 runs in the sandbox`: with a loaded game the bar says `game detected - press attach`, and during the attach handshake it shows the amber wait line (`attaching ...` or `attaching · waiting for core Ns`). The sandbox hint remains only when no game is loaded.
- **Renders.** All `docs/renders` frames regenerated with the 0.37.0 build; the pill now reads `v0.37.0` (0.36.0 frames were built before the bump and still showed `v0.35.0`).
- **Installer audit.** `scripts/make-installer.ps1`, `scripts/installer/install.cmd`, `run.vbs`, `uninstall.cmd` are pure ASCII English (shortcut `Caesium`, uninstall entry `Caesium`, messages in English).
- **Not verified here:** live Roblox attach and the official sUNC test still need Roblox on the PC.

# Changelog
## 0.81.0 - 2026-12-21

- **Updates modal fits narrow windows.** The modal was a fixed 520x360 box: at 390 px wide its left edge was cut off. `fx::fit_modal` in `src/ui/modal_layout.hpp` clamps the box to the viewport (12 px margin each side, outer frame room on top), the release-notes child height follows the box (`modal_child_height`) and the footer buttons share the row width (`modal_button_width`: three equal buttons, at least 40 px, `install and restart` sized for two), so `check now`, `download` and `releases` stay inside the content area at every size.
- Tests: new `updates_modal_fits_narrow_windows` in `tests/test_ui_fx.cpp`; renders at six sizes, viewed `caesium-390x844-updategate.png`.
- Version bumped to 0.81.0 everywhere.


## 0.53.1 - 2026-12-20

- **Boot trace for the mapped core.** `dllmain.cpp` writes `%TEMP%\caesium-<pid>-boot.log` with kernel32 only (attach, CreateThread result and error, thread entry, CaesiumStart result, exception code). When the pipe never opens on a CI runner, the test prints the core log and this boot trace.
- **ProcessPrng is never a fail-closed stub.** When `bcryptprimitives.dll!ProcessPrng` (the OS random source VCRUNTIME/MSVCP use for the security cookie and std::thread state) cannot be resolved from the mapped module, it forwards to the real `advapi32.dll!SystemFunction036` (RtlGenRandom) mapped in the target instead. A fail-closed stub there stopped the core worker thread before it opened its pipe on Windows Server 2025.
- Tests: `test-inject` 22/22 local, `ctest` 4/4.

## 0.36.0 - 2026-12-19

- **Workspace redesign (`src/ui/look.cpp`).** The window is rebuilt from one place: a thin topbar (mark, tracked wordmark, version pill, target picker, attach/sandbox, Simple/Advanced segmented switch, RGB chip, settings gear, minimise, update pill only when newer); an advanced script rail with a live status card (pulsing dot for attached, amber while waiting for the core, live countdown), script search, tab rows with accent bar and dirty dot, workspace scripts with the full right-click menu (Open, Run now, Queue, Save, Rename, Duplicate, Delete), a two-column tools grid and output filter chips; editor tabs with accent underline and ghost open/save icons; a clean output console with line/warn/error chips, follow/save/clear header controls and a log well with per-level colour dots; a status strip with attach dot, result, cursor, encoding, bookmarks, queue and version.
- **Real icons, hover motion, reduction.** All icons are vector-drawn (no glyph fonts). Hover steps ease over 160 ms (skipped with reduce motion); the Simple/Advanced thumb slides over 180 ms; the RGB chip switches the animated accent on and off and recolours the whole frame (two captures at 0 ms and 4500 ms differ). The carbon palette was retuned (`#0A0E13` well, `#2EE6C8` accent) with brighter editor line numbers.
- **Renders.** All `docs/renders` frames regenerated at six sizes; 1920/1440/390 checked for base, advanced, settings, rgb, attach-wait and attach-timeout.
- **Not verified here:** attach against a live Roblox session and the official sUNC test still need Roblox on this PC.

## 0.35.0 - 2026-12-19

- **Attach/connection feedback that never goes silent (0.35.0).** A strip under the header now shows the live attach handshake while the core pipe is being retried (`waiting for core pipe · 12 s of 45 s`, amber) and the final red state at the timeout (`core pipe timeout for pid 7040`). Toasts mark the real transitions: `attached to pid N`, `attach failed: <hint>`, `core did not open its pipe in 45 s; press attach again or use sandbox`, `disconnected`. The strip clears on attach, disconnect and every preview.
- **Renders (0.35.0).** `caesium.exe --render docs/renders` adds `-attach-wait` and `-attach-timeout` at all six sizes (1920x1080, 1440x900, 1366x768, 1280x720, 1024x768, 390x844).
- **Still to verify on a real Roblox session:** the injector path against a live Roblox Player on this PC was not run here; the handshake changes from 0.34.0 (pipe DACL, inject verify, 45 s retry) stay covered by `test-inject` and `test-common`.

## 0.34.0 - 2026-12-18

- **Attach handshake: pipe ACL for AppContainer hosts.** `common/pipe.cpp` creates the core pipe with an explicit DACL (`D:(A;;GA;;;WD)(A;;GA;;;AC)`): full access for Everyone and ALL APPLICATION PACKAGES. The default DACL gives Everyone read only, so a client inside Roblox Store/MSIX (AppContainer) or at a different integrity level got ERROR_ACCESS_DENIED with GENERIC_WRITE and the workspace stopped at `could not reach the core pipe`. The server now builds the descriptor with `ConvertStringSecurityDescriptorToSecurityDescriptorW` and frees it after `CreateNamedPipeW` (`advapi32` linked in `caesium-common`).
- **Engine opens the pipe before the slow bridge scan.** `core/engine.cpp` no longer calls `PlayerBridge::initialize` before `Engine::run()`; the bridge comes up lazily on the first execute (`ensure_bridge`) and reports `player bridge unavailable: <reason>` in the result if it fails. Player mode is detected from `RobloxPlayerBeta.dll`, `RobloxPlayer.dll`, `RobloxApp.dll` or a host path under `\Roblox\Versions\` / `\WindowsApps\...roblox`, so a renamed client module no longer drops the game process into Sandbox mode.
- **Inject verifies the module really stayed loaded.** `inject/inject.cpp` re-checks the module list right after `LoadLibraryW` returns; a module that the game unloads (or that was already resident so DllMain did not run) now reports `the DLL was accepted then unloaded immediately (refused by the game)` instead of leaving the UI to time out.
- **Attach reuses a loaded core and keeps retrying the pipe.** `ui/app.cpp`: if `caesium-core.dll` is already in the target, attach skips the inject and connects to the existing core. After a successful inject the workspace waits 15 s for the pipe and then keeps trying in the background for 45 s (400 ms steps) while the sidebar shows `waiting for core · Ns`; errors include the Windows error hint (`access denied: the game runs at a higher integrity level or in a container`, `the core has not opened its pipe yet`, ...).
- **Settings gear with every setting.** New gear button in the header (visible in Simple and Advanced) opens a Settings modal: themes, reduce motion, simple/advanced, font size, format on save, autosave, auto-execute, output filters, session (attach / sandbox / wait game / disconnect), tools (Script Hub, Environment, Presets, History, Stats, Updates, export/import settings) and the shortcut list. Rows wrap at narrow widths (390 px capture added: `-settings`).
- **Script rail: search box and full right-click menu.** The Advanced sidebar has a `search scripts` filter, and workspace scripts now offer open, run now, queue for run, save, duplicate, delete (click twice to confirm) and rename.
- **Look and feel.** Deeper house palette (`carbon`: ink `#0B0F14`, lifted hover/accent steps, brighter accent `#2EE6C8`), version shown as a pill in the header, sidebar divider and wider rail.
- **Tests.** `test-common` 37/37, `test-core-e2e` 1/1, `test-inject` 7/7 (real injection into `inject-target.exe` and pipe connect through the new DACL), `test-portable` 25/25. Renders regenerated at 1920/1440/390 and viewed.

## 0.33.0 - 2026-12-18

- **Resumable, retrying downloads.** `common/http.cpp`: `http::get` retries transient failures (transport error, 429, 5xx) up to 3 times. `http::download` keeps a `.part` file next to the target and retries up to 4 times: it sends `Range: bytes=<have>-`, appends a 206, restarts on a 200 that ignores Range and accepts a 416 when the part is already the whole file. A 403/404 is returned at once. The SHA-256 check against `SHA256SUMS.txt` still decides if the file is good. Proved by `tests/test_common.cpp` `http_download_retries_resumes_and_verifies` against a local HTTP server (503 twice then 200, 206 resume, 200 ignoring Range, 416, 404 with no retry).
- **Update check fallback without the API.** When `api.github.com` fails (rate limit, outage), `UpdateService::check_worker` fetches `https://github.com/ezurinho/caesium/releases/latest`, which redirects to the tag page; `update_feed::parse_latest_page` reads the tag and the page description and builds the `caesium.exe` and `SHA256SUMS.txt` download URLs from the tag.
- **Script hub filter and saved-list exchange.** A client-side filter box (title, game, source), source buttons (all / RoScripts / ScriptBlox), `export list` writes `workspace/hub-saved.json`, and `import list` merges it back without duplicates (`hub::matches`, `filter_entries`, `to_json`, `import_json`). The footer shows `3 of 6 scripts shown · filter: blade`.
- **Environment panel sUNC line.** `common/sunc.cpp` holds the 81 documented names from docs.sunc.io; the panel shows `sUNC: N of 81 documented names present · official test must run in Roblox (r.sunc.io); not run here`. `docs/SUNC.md` lists the reference names and repeats that the official test was not run here.
- **Hub and Environment windows fit small screens.** Both are centered and clamped to the viewport (checked at 390x844).
- **Tests.** test-common 37, test-portable 25, test-inject 7, test-core-e2e 1, all 0 failed. `caesium.exe --render docs/renders` 0 failures, including the new `-hub` and `-environment` captures at six sizes.

## 0.32.0 - 2026-12-18

- **Loaded-game detection from the Roblox client log.** `src/inject/inject.cpp`: `parse_log_state` reads the last DataModel / returnToLuaApp / disconnect line; `read_roblox_log_state` scans the newest Roblox, Bloxstrap and Fishstrap log. A loaded place now counts as in game even when the window title stays "Roblox" or is a custom Fishstrap title. `looks_like_home_launch` also treats `launchmode:app` as home unless a deeplink/placeId/gameinfo is present.
- **Environment panel.** `SandboxRuntime::describe` probes the live global table; `api` lists what scripts can really call and `missing` lists the gaps. The sidebar `env` button opens the Environment window with ok/missing rows.
- **Script hub.** `common/scripthub.cpp` parses RoScripts (trending/search/detail loadstring) and ScriptBlox (search, inline loadstring); the sidebar `hub` button opens the hub window with Search, Trending, Keyless only, Run, View code and Save; unverified scripts need a second click.
- **Workspace rename and run now.** Right click a workspace script: `rename...` (validated, renames the file and updates open tabs) and `run now`.
- **docs/SUNC.md** lists the probed functions and gaps honestly; the official in-game sUNC test was not run here.
- **Update check verified** with `scripts/verify-update.py` against the live v0.31.0 release (assets, checksum, newer compare).

## 0.31.0 - 2026-12-18

- **Scripts run at executor identity 7.** `src/core/sandbox_runtime.hpp`: the sandbox default identity is now 7 (the level real executors give scripts), so `HttpGet` and `request` work without calling `setidentity(7)` first; `setidentity(2)` still drops to the game level and makes them refuse.
- **`game:HttpGet` and the common executor globals.** `src/core/sandbox_runtime.cpp` bootstrap: the DataModel now has `game:HttpGet`, `game:HttpGetAsync` and `game.HttpGet` (they call the same HTTP helper), plus the `syn` table (`syn.request`, `syn.protect_gui`, `syn.unprotect_gui`, `syn.get_thread_identity`, `syn.set_thread_identity`, `syn.is_sirius`, `syn.context`), `http_request` and `http_get`. Scripts that call `game:HttpGet(url)` no longer fail with "attempt to call missing method 'HttpGet' of table 'game'".
- **Attach with loaded games through bootstrappers.** `src/inject/inject.hpp` / `inject.cpp`: `looks_like_home_launch` now recognises the join forms used by Bloxstrap, Fishstrap and Rbxstrap (`roblox-player:1+launchmode:play+gameinfo:...`, `+placelaunchid`); a loaded game window title (experience name) clears the home flag, so a place open from a bootstrapper is never read as the home screen. New `bootstrapper_kind(path)` tags each target `roblox`, `bloxstrap`, `fishstrap`, `rbxstrap` or `voidstrap`.
- **Four new themes.** `src/ui/theme.cpp`: Catppuccin Mocha, Tokyo Night, Gruvbox and Sakura Drift next to the existing carbon/midnight/rgb/light skins, with their own editor palettes.
- **Tests.** `tests/test_inject.cpp`: `bootstrappers_and_loaded_game_detection` (bootstrapper paths and tags, bootstrapper join command lines, loaded window beats home). `tests/test_core_e2e.cpp`: the protocol test now asserts the default identity 7, `game:HttpGet`, `game.HttpGet`, `syn.request`, `http_request` and that a bad URL returns an error instead of crashing. test-inject 6/6, test-common 35, test-portable 22, test-core-e2e 1, all 0 failed; `caesium.exe --render docs/renders` 0 failures.
- **Still not done (honest):** `PlayerBridge::execute` is still not wired into a live Roblox client, so the sandbox and the sUNC helpers run in-process and the official sUNC test script was not run inside Roblox. The Script Hub, saved-script folders and the Environment panel are not in this build; the injector is still the user-mode LoadLibrary path and no claim of being undetected is made.

## 0.30.0 - 2026-12-18

- **Wait for game toggle.** The session card now has a `wait game` button next to `sandbox`: while armed (60 s) the 2 s target poll looks for a loaded copy and attaches on its own as soon as a place finishes loading. The card shows `waiting for the game · 42s left`; `stop wait` cancels and the wait expires with `no game appeared in 60 s`.
- **One attach stage helper.** `inject::attach_stage()` in `src/inject/inject.hpp` / `inject.cpp` classifies the target list as NoProcess, HomeOnly, SecondaryOnly, AccessDenied or Ready; `attach_roblox()` uses it instead of repeating the scan, so the hint and the wait agree.
- **Longer attach retry.** `attach_roblox()` retries up to five times with a growing pause (`inject::retry_delay_ms`: 350, 700, 1200, 1800 ms) and re-scans between tries, for a client that is still loading a place.
- **Tests.** `tests/test_inject.cpp`: `attach_stage_wait_and_retry_policy` covers every stage, the backoff and the wait clamp and line. test-inject 5/5, test-common 35, test-portable 22, test-core-e2e 1.

## 0.29.0 — 2026-12-18

- **Loaded-game detection from the window title.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` now records the caption of each player's best top-level window (`window_title`, `game_window` via `looks_like_game_title`). The home screen window is titled `Roblox`; a loaded place shows the experience name (for example `Blox Fruits`), so a player whose command line could not be read still counts as in a game. `pick_target()` and `home_only_targets()` use it: a copy with a place-name window beats a home-screen copy even when its command line is unreadable.
- **Helper copies filtered out.** `is_secondary_launch()` spots crash-handler / elevated helper copies whose kernel command line starts with `\??\` (the same filter Roblox alt managers use). `pick_target()` skips them; when only helper or tray copies exist, Attach says `only Roblox helper copies are running - open the game to attach` instead of claiming Roblox is not running.
- **Picker shows the place name.** Each row in the process picker adds the window title (cut to 22 bytes on a UTF-8 boundary) and a `secondary` tag, so two copies are told apart by the place they run.
- **Tests.** `tests/test_inject.cpp`: `attach_robustness_ranks_windows_and_picks_the_game_copy` adds the secondary-launch rule, the window-title rule and the pick order across a place-name home copy and a secondary copy.
- Not verified with Roblox running a place on this PC: the new rules are tested with synthetic targets.

## 0.28.0 — 2026-12-18

- **Attach picks the real game copy.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` now records each player's top-level window (`window_rank`: visible, unowned, not a tool window; captioned beats uncaptioned, then area; minimised still counts), its creation time and whether the command line carries `--launch-to-tray`. Roblox leaves windowless tray copies behind, so the first process in the list was not always the one the user is playing. `pick_target()` ranks copies: a game with a window, then a game, then a windowed copy; tray copies are never picked, access-denied copies are skipped, ties go to the newest process then the largest window. The picker labels copies `tray` or `no window`.
- **Retry with backoff.** `attach_roblox()` retries a transient inject failure up to 3 times (350 ms apart, re-scanning targets between tries) and stops at once on a final error (access denied, missing DLL, core already loaded). `is_retryable_inject_error()` decides.
- **Reason in the target card.** The sidebar card shows the last attach outcome (`retrying attach (1/3): ...`, `inject failed: ...`, access denied with the pid) instead of a generic line.
- **Tests.** `tests/test_inject.cpp` adds `attach_robustness_ranks_windows_and_picks_the_game_copy` (tray command line, window ranking, pick order across tray/home/game/denied copies, retry rule); `test-inject` 4 tests, 0 failed. `test-common` 35, `test-portable` 22, `test-core-e2e` 1, all 0 failed. `caesium.exe --render` 0 failures; renders at 1920/1440/390 viewed.
- Not verified on a live game session: the window scan and retry were tested with synthetic targets, not with Roblox running a place on this PC.

## 0.27.0 — 2026-12-18

- **The RGB theme really cycles now.** `src/ui/app.cpp`: every custom-drawn widget read the static base theme, so only the ImGui style colours changed. The app now keeps `active_theme_` (the base theme, or the rgb theme with the current hue) and draws the whole workspace from it: header, tabs, buttons, focus, scrollbars, selection, borders and the editor's identifier colours. The hue moves through the full circle every 9 seconds.
- **Reduce motion.** Appearance has a `reduce motion` checkbox (saved in `settings.json` as `reduce_motion`, exported and imported with the settings snapshot); when on, the RGB hue holds at the base blue. The Windows "show animations" check was replaced by this explicit setting so the cycle works on every machine.
- **Hue helper and tests.** `cae::rgb_hue_at(ms, period)` in `src/common/color.cpp` wraps at the period; `tests/test_common.cpp` checks the wrap, negative times and a bad period, and the `reduce_motion` round trip (older exports still import).
- **Render proof.** `caesium.exe --render` captures `-rgb` and `-rgb2` (half a period later, pinned with `CAESIUM_RGB_AT_MS`); the 1920x1080 pair shows the accent at hue 270 and 180.
- Build and tests: `test-common` 35, `test-portable` 22, `test-core-e2e` 1 test, `test-inject` 3 tests, all 0 failed; `caesium.exe --render` 0 failures.

## 0.26.0 — 2026-12-18

- **Roblox detection works live and covers the new desktop app.** `src/ui/app.cpp`: `poll_targets()` now runs every frame (throttled to 2 s), so a player opened after the workspace appears in the picker instead of the one-time startup scan leaving it hidden. Verified on the live PC: with Roblox open on its home screen the picker shows the process and the sidebar reads `Roblox is open at the home screen`.
- **Home screen vs in a game.** `src/inject/inject.cpp` / `inject.hpp`: `roblox_kind(name, path)` classifies `player` (RobloxPlayerBeta.exe, RobloxPlayer.exe, anything under the Roblox Versions folder), `store` (Windows10Universal.exe, Roblox.exe, Roblox exes under WindowsApps) and `none` (Studio, crash handler, installers). `looks_like_home_launch(command_line)` reads the player command line through `NtQueryInformationProcess(ProcessCommandLineInformation)`: the new desktop app starts RobloxPlayerBeta.exe with no arguments on its home screen, while joining an experience passes `-j`, `-t`, `--play` or a `roblox://` deeplink.
- **Clear messages.** With only the home screen or the Store shell open, Attach says `Roblox is open at the home screen - join a game to attach` and does not inject into a process with no game loaded. With no Roblox process at all the old `Roblox Player is not running - open RobloxPlayerBeta.exe first` stays. Access-denied targets still list their reason.
- **Tests.** `tests/test_inject.cpp` adds `roblox_kind_classifies_player_store_and_home_launch` (player/store/none names and paths, home vs join command lines, the home-screen hint); `test-inject` 3 tests, 0 failed. `test-common` 35, `test-portable` 22, `test-core-e2e` 1 test, all 0 failed. `caesium.exe --render` 0 failures; renders regenerated at 1920/1440/390 and the home-screen state is visible in them.
- Still not done: Player execution (`PlayerBridge::execute` returns "not implemented", signatures ship empty), the three sUNC stubs (`getnamecallmethod`, `debug.getstack`, `getscriptfromthread`), and the PEB-unlink stealth step. See `docs/VERSUS-POTASSIUM.md`.

## 0.25.0 — 2026-12-17

- **Roblox Player detection fixed and explained.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` matches `RobloxPlayerBeta.exe` and `RobloxPlayer.exe` (case-insensitive). A player process that matches by name but cannot be read (for example `ERROR_ACCESS_DENIED` on an elevated client) is still listed with `access denied` in the picker instead of vanishing. The empty picker and the sidebar read `Roblox Player is not running - open RobloxPlayerBeta.exe first`; `OpenProcess` failures report `access denied ... run Caesium as administrator`. New checks in `tests/test_inject.cpp` cover both names, install paths and the hint.
- **New Caesium mark and icon.** `scripts/make-icon.py` draws the mark (dark tile, teal open ring, amber core) into `assets/caesium.ico` (7 frames, 16 to 256 px) and `assets/caesium.png`. `src/ui/caesium.rc` embeds the icon in `caesium.exe`; the window class loads the same resource for the title bar, taskbar and Alt-Tab, and the Start Menu shortcut already points at the exe icon.
- **Workspace redesign.** `src/ui/theme.cpp`: the default `carbon` theme is an ink-dark palette with a teal accent matched to the icon (syntax colours retuned). `draw_chrome` draws the logo mark, a header rule with an accent segment and the tab strip gets the same accent underline.
- **Simple / Advanced mode.** A visible segmented switch in the header (compact button on narrow windows). Simple (default) shows editor, run controls, console and status bar; Advanced adds the sidebar with session, scripts, output filters and tools. The choice is saved as `mode` in `settings.json` and restored on launch.
- **Update chip rule.** The header chip only appears when a newer release exists (`Available`, `Downloading`, `Ready`); idle, checking, up to date and failed checks stay hidden. The version in the status bar opens the updates panel for a manual check, and the sidebar has an `updates` button in Advanced mode.
- **Render colour fix.** `src/ui/main.cpp`: `--render` converts the R8G8B8A8 frame to BGRA when WIC picks that format for PNG, so saved renders no longer have red and blue exchanged. A new `-advanced` capture shows the Advanced layout at every size.
- **Comparison doc.** `docs/VERSUS-POTASSIUM.md` compares Caesium with Potassium from published figures and lists the gaps in attack order.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, `test-inject` 2 tests, all 0 failed; `caesium.exe --render` 0 failures.

## 0.24.0 — 2026-12-17

- **Decompiler: for-loop headers.** `src/core/luau_decompile.cpp`: a numeric `for` now reads `for i = start, limit[, step] do` from the Luau layout (limit A, step A+1, index A+2) with the debug local name as the loop variable; before it printed the step register as the name and the registers in the wrong order (`for 1 = a1, 1, 1 do`). A generic `for` now lists its debug-named variables and unquotes the iterator, so `for k, v in pairs(t) do` comes out instead of `for "pairs", a1, r4 in "pairs" do`.
- **sUNC: `getgenv()` sees the executor helpers.** `src/core/sandbox_runtime.cpp`: the shared `getgenv()` table now has an `__index` fallback to the global environment (writes stay in the shared table and survive across chunks), so `getgenv().cloneref`, `getgenv().writefile`, `getgenv().getgc`, `getgenv().hookfunction` and the rest resolve as sUNC scripts expect. Before, the five sandbox helpers `cloneref`, `compareinstances`, `getinstances`, `isreadonly` and `setreadonly` were `nil` through `getgenv()`.
- `tests/test_core_e2e.cpp`: new checks for the numeric `for` header (plain and with step), the generic `for` header and `getgenv()` helper lookups.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.23.0 — 2026-12-17

- **Decompiler: if/else blocks and `while` loops.** `src/core/luau_decompile.cpp`: every structured block now closes with its own `end` (before, an `if` and a `for` printed none); a then-body that ends in a forward `JUMP` past the block's end now prints `else` and the else body until the jump target; a comparison jump (`JUMPIFLE`/`JUMPIFLT`/...) whose body ends in a backward jump to the same pc now decompiles as `while ... do ... end` instead of `if ... then`.
- `tests/test_core_e2e.cpp`: a new script block decompiles an if/else function, an if-only function and a while loop and checks the output contains `if`/`else`/`end`, `if`/`end` without `else`, and `while`/`do`/`end`.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.22.0 — 2026-12-17

- **Live sUNC connections**: `getconnections(signal)` now returns the real listener list of a sandbox signal (`Changed`, `ChildAdded`, `GetPropertyChangedSignal(name)`, `BindableEvent.Event`, ...) instead of an empty table. Every connection is an sUNC connection object: `Function`, `Enabled`, `Disable()`, `Enable()`, `Disconnect()` and `Connected`; the list is the signal's own live listener list, so `Disable` mutes the handler, `Enable` brings it back and `Disconnect` removes the entry from the next `getconnections` answer.
- `firesignal(signal, ...)` calls the connected handlers directly (through the connection objects) and skips muted ones; `replicatesignal` shares that path. A plain `{ Function = fn, Enabled = bool }` record is wrapped so every answer has the same shape.
- `tests/test_core_e2e.cpp`: new script block on a real `Changed` signal — connect, list `getconnections` (1 function, enabled), `Disable` while the name changes (handler stays silent), `Enable` (Name fires), `firesignal` (custom argument reaches the handler), `Disconnect` (`getconnections` drops to 0).
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.21.1 — 2026-12-17

- **hookfunction stays stable across chunks and collections**: the helper now anchors every hooked closure (target, installed hook, pristine original and every returned handle) in the Lua registry, a GC root, so a later chunk can keep calling the hooked function after `collectgarbage("collect")`, `restorefunction` restores the pristine original, and a second hook on a new function works.
- **clone proto owns its memory**: `cloneProto` deep-copies code, constants, line info, abslineinfo, locals, upvalues and typeinfo, and never copies the original's JIT/feedback/lazy pointers; the original `clonefunction` handle and a collector no longer free the same arrays twice (fixes the crash after hooking).
- `cloneClosure` grows the stack size before `become` only when the donor proto needs more, never shrinking it.
- `__caesium_sunc.collectgarbage_raw` and `__caesium_sunc.hookanchors_raw` expose a full GC and the live anchor count to tests and scripts (the sandbox hides `collectgarbage`).
- `tests/test_core_e2e.cpp`: real multi-chunk hook test — hook, collect twice, call from a new chunk, restore, collect, hook a second function.

## 0.21.0 — 2026-12-17

- **sUNC Luau layer wired into the sandbox**: `sunc_lib.cpp` (97 helpers: hookfunction / restorefunction / clonefunction / hookmetamethod / isexecutorclosure / getfunctionhash, `debug.*` constants, protos, upvalues, stack, getgc / filtergc / getreg, getconnections / firesignal, cloneref / compareinstances / gethui, Drawing, WebSocket, base64, lz4, request, UNC aliases) is registered by `register_helpers` (`sunc_bind.cpp`) before the sandbox bootstrap and loaded after it, with the raw C helpers exposed in `__caesium_sunc`.
- **Luau decompiler and disassembler wired**: `decompile(fn | bytecode)` and `disassemble(fn | bytecode)` return Luau source / a readable listing for a live function prototype (`luau_decompile.cpp` + `luau_native.cpp`, VM internals through `luau_internals.hpp`).
- **hookfunction model fixed**: `hookfunction(target, hook)` returns a clone of the original that still runs the original body; `restorefunction(target)` puts the original code back.
- `tests/test_core_e2e.cpp` covers the sUNC names (hook, hash, base64, bytecode, loadstring, rawmetatable, install) and the decompiler on a live function; `ctest -C Release` 4/4 pass. Renders refreshed at 1920x1080, 1440x900 and 390x844.

## 0.20.0 — 2026-12-17

- **Visible update chip** verified on the top bar (`.update_label`, drawn outside every menu): it reads `updates`, `checking`, `up to date`, `update x.y.z`, `downloading`, `install` or `update error`; its tooltip carries the first release-note line; a click opens the update modal (`check now`, `download`, `install and restart`, `releases`).
- Rebuilt Release (`build\bin\Release`), `ctest -C Release` 4/4 suites pass and `caesium.exe --render` writes 138 frames (0 failures) at 1920x1080, 1440x900 and 390x844.

## 0.19.0 — 2026-12-16

- Add a **Luau formatter**: reindents block keywords (`function`, `if`, `for`, `while`, `do`, `repeat`, `end`, `until`, `else`, `elseif`, `then`) and multiline brackets, trims trailing spaces, preserves line endings and trailing newline, skips strings, comments and long-bracket literals, and leaves single-line `if ... else ...` expressions intact. Selection formats only the complete lines it touches; pure logic lives in `src/common/luau_format.cpp` with portable tests.
- Add **format preview**: palette `format preview...`, editor menu `format preview...` or `Shift+Alt+F` opens a modal with `indent 2` / `indent 4`, a `format on save` toggle, changed-line rows (`line N / - before / + after`), `apply`, `format all`, `format lines` and `close`. Applying records one repeatable `format` history entry.
- Add **format on save**: sidebar toggle `fmt on save · on/off` and palette `format on save on/off`; saving or idle-autosaving a tab formats it first and reports the change. The setting persists as `format_indent` and `format_on_save` in `settings.json`.
- `caesium.exe --render` now writes 138 frames at six sizes including 1440x900 and 390x844, and adds `-format` captures; the 390 layout hides the sidebar and tightens the toolbar, chrome, tab strip and status bar.

## 0.18.0 — 2026-12-16

- Add **replace preview**: the find bar gains a `preview` button (and the palette `replace preview...`) that opens a modal with the exact match count, affected lines, up to four `line N · "before" -> "after"` rows and an honest `no matches · nothing would change` state; `apply all` runs the real replace-all path, records the history entry and closes the modal. Pure logic `replace::preview` in `src/common/replace.cpp` with portable tests.
- Add **run queue history**: every finished workspace queue job is appended newest first with name, ok/failed, wall duration and local clock time, persisted in `queue_history.json` (capped at 30, junk-safe JSON). The sidebar `runs · N` button or palette `run queue history...` opens a modal listing jobs; `retry` re-queues one and starts it when idle, `clear` empties the list. Pure module `src/common/queue_history.cpp` with portable tests.
- `caesium.exe --render` adds `-replacepreview` and `-qhistory` captures at all four sizes (88 frames).

## 0.17.0 — 2026-12-16

- Add **encoding & bom** in the palette and editor scroll menu: a modal shows the detected encoding (`utf-8`, `utf-8 bom`, `utf-16 le/be`, `invalid utf-8`), BOM size, UTF-8 validity, NUL bytes, character count, non-ASCII bytes and line endings (`lf`, `crlf`, `mixed`). Actions `strip bom`, `add utf-8 bom` and `decode utf-16` rewrite the active tab only when eligible, report a lowercase status, refuse invalid UTF-8 or UTF-16 with a reason, and record repeatable `enc_*` history entries. The status bar shows a small badge for BOM/UTF-16/invalid files. Logic in `src/common/encoding.cpp` with portable tests.
- Add **autosave** (`autosave on/off` in the palette, sidebar shows the state): a changed tab that has a file path is written after 1.5 s without edits, clears its dirty flag, logs `autosaved <path>` and reports failures with a toast. Scratch tabs and unchanged files are never written.
- `caesium.exe --render` adds `-encoding` captures at all four sizes (80 frames).

## 0.16.0 — 2026-12-16

- Add case conversion tools (`uppercase`, `lowercase`, `title case`, `sentence case`, `invert case` with `Ctrl+Shift+U`/`Ctrl+Shift+L`/`Ctrl+Shift+I`) and a document statistics panel (lines, words, characters, bytes, longest line), with a one-line changelog on the update chip and `-case`/`-stats` renders.

## 0.15.0 — 2026-12-16

- Add an **edit history** of conversions: every sort, dedupe, trim, line-ending change, final-newline change, comment toggle and replace-all records its label, bytes before and after, delta, duration and local time. The sidebar `history · N` button or `edit history...` in the palette opens the list; each row has `repeat`, which applies the same conversion to the active tab (replace-all keeps its find, replacement and case flag) and records a fresh entry. `clear edit history` empties the list. The last 40 entries persist in `history.json`. Logic in `src/common/transform_history.cpp` with portable tests.
- `caesium.exe --render` adds `-history` captures at all four render sizes (1920x1080, 1366x768, 1280x720, 1024x768); the render pass also exercises `repeat` for real and fails when no fresh entry is recorded.

## 0.14.0 — 2026-12-16

- Add **sort lines by length** in the editor right-click menu and command palette: the lines touched by the selection (or the whole file when nothing is selected) are ordered shortest to longest, stable so equal lengths keep their order. CRLF line endings are measured without the carriage return, the trailing newline stays put and the selection maps onto the sorted block; an already sorted block reports `already sorted by length`. Logic in `src/common/editops.cpp` with portable tests.
- Add **remove duplicate lines** in the editor right-click menu and command palette: the block loses repeated lines while keeping the first occurrence of each line and its order. The toast reports `removed N duplicate line(s)`, a block without duplicates reports `no duplicate lines`, and nothing outside the block or the trailing newline moves. Logic in `src/common/editops.cpp` with portable tests.
- `caesium.exe --render` adds `-linetools` captures at all four render sizes (1920x1080, 1366x768, 1280x720, 1024x768), showing the result of dedupe plus length sort.

## 0.13.0 — 2026-12-16

- Add line bookmarks in the editor: `Ctrl+F2` (also the editor right-click menu and the palette) marks or unmarks the cursor line, `F2` / `Shift+F2` jump to the next and previous bookmark with wrap-around, and `clear bookmarks` drops them. Bookmarked lines are tinted with the theme accent (the RGB skin cycles the tint with its hue), the status bar shows `bm N`, bookmarks persist per tab in `tabs.json` (64 per tab, sorted and deduplicated), and every bookmark of every open tab appears in the palette as `bm tab:line` with a preview of its line. Logic in `src/common/bookmarks.cpp` with portable and Windows tests.
- Add a function outline: `Ctrl+Shift+O` opens the palette on the `fn ` rows listing every function definition in the active tab (`local function`, `function`, dotted paths and `obj:method`, `local f = function`, `M.f = function`; comments and long comments are skipped). Enter jumps to the definition. Logic in `src/common/outline.cpp` with portable and Windows tests.
- Widen the headless render pass to four sizes (1920x1080, 1366x768, 1280x720, 1024x768) and add `-bookmarks` and `-outline` captures. The chrome row and the status bar hint now scale to the window width so nothing overlaps at 1024 wide.

## 0.12.0 — 2026-12-16

- Add saveable workspace presets: the sidebar `presets · N` button and the `workspace presets...` palette row open a dialog that saves the current theme, follow-scroll, console height, font size, autoexec flag and open tab paths under a lowercase name (up to 16 presets), applies one with a click and deletes it. Presets persist in `presets.json`, appear in the palette as `apply preset: <name>`, and `export presets` / `import presets` read and write `workspace/caesium-presets.json` with the same validation as settings. Logic in `src/common/workspace_presets.cpp` with portable and Windows tests.
- Add a workspace run queue: right click a workspace script for `queue for run`, or use `queue workspace scripts` in the palette, to run several scripts one after another in the attached sandbox/core. The status bar shows `queue 2/3 · name`, results advance the queue automatically (a failed job does not stop the rest), and `clear run queue` drops the pending list; a missing, empty or oversized file fails its job with a clear error. Logic in `src/common/runqueue.cpp` with portable and Windows tests.
- `caesium.exe --render` adds `-presets` and `-queue` captures at 1920x1080 and 1366x768.

## 0.11.0 — 2026-12-16

- Add find in all tabs: `Ctrl+Shift+F`, the `find in all tabs` command palette row and a dedicated search panel scan every open tab for the query, show `tab:line:column` with a centred preview of the matching line, and jump to the match on Enter or double click. `Aa` toggles case folding, arrows move the selection, the panel caps at 300 matches and reports `N matches in M tabs`; long lines keep the hit inside the preview. The scan lives in `src/common/search.cpp` with tests on Windows and Linux.
- Add the automated Windows installer: `scripts/make-installer.ps1` stages the built binaries, the runner, the scripts and the installer payload and packs `dist/caesium-<version>-setup.exe` with the IExpress tool bundled in Windows, headless (`/N /Q`). The installer copies the app to `%LOCALAPPDATA%\Caesium`, adds a Start Menu shortcut, registers a per-user uninstall entry and opens the app; `/Q` installs silently with no window or launch, `uninstall.cmd` removes everything, and `-Verify` runs the whole silent install/uninstall against a throwaway folder in CI. `scripts/installer/` holds `install.cmd`, `run.vbs` and `uninstall.cmd`.
- Fix the save-as shortcut collision: `save as...` is now `Ctrl+Alt+S` in the palette and the shortcut map instead of sharing `Ctrl+Shift+S` with attach sandbox.
- `caesium.exe --render` starts each capture from an empty temporary data folder (a leftover `tabs.json` from the previous run changed what the first frame showed) and adds `-search` captures at 1920x1080 and 1366x768.

# Changelog

## 0.10.0 — 2026-12-16

- Add line-ending tools in the editor right-click menu and command palette: `line endings: lf`, `line endings: crlf`, `ensure final newline` and `remove final newline`. Mixed CR/LF/CRLF documents become uniform without doubling characters, idle calls report `already lf` / `already crlf`, and the status bar now shows `lf` or `crlf` for the active tab. Logic in `src/common/editops.cpp` with tests.
- Add a portable core build for Linux and macOS: the pure C++ modules compile with any C++20 compiler (`portable/CMakeLists.txt`), `test-portable` covers them, and the new `portable` CI job runs build + ctest on `ubuntu-latest`. The Win32/DirectX window, Luau core DLL, injector and WinHTTP update client remain Windows-only; see `docs/BUILD.md`.
- Move GitHub release parsing and SHA256SUMS lookup into `src/common/update_feed.cpp`, shared by the updater and tested on every platform. `scripts/verify-update.py` checks the update contract end to end against the published release.

## 0.9.0 — 2026-12-15

- Add line block tools to the editor: `move lines up` (`Alt+Up`), `move lines down` (`Alt+Down`), `indent lines` (`Ctrl+]`) and `outdent lines` (`Ctrl+[`) in the editor right-click menu and the command palette. They act on the lines the selection touches, or on the cursor line when nothing is selected; the move swaps with the neighbouring line, the indent adds or removes one 4-space step (a tab counts as one step on outdent), blank lines are skipped while indenting, the trailing newline and CRLF line endings stay put, and the selection and cursor column follow the edited text. Logic lives in `src/common/editops.cpp` with tests.
- Add sandbox ancestry helpers: `IsAncestorOf(descendant)`, `FindFirstAncestor(name)`, `FindFirstAncestorOfClass(className)` and `FindFirstAncestorWhichIsA(className)`. The core end-to-end test covers all four.

## 0.8.0 — 2026-12-15

- Add line tools to the editor: `sort lines a-z`, `sort lines z-a` and `trim trailing whitespace` in the editor right-click menu and the command palette. They act on the lines the selection touches, or on the whole file when nothing is selected; nothing outside the block moves, the trailing newline stays put, the sort is stable and the selection is mapped onto the new text. Logic lives in `src/common/editops.cpp` with tests.
- Add sandbox instance helpers: `FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `IsDescendantOf`, `ClearAllChildren`, `GetAttributes` and `GetAttributeChangedSignal(name)` (fired on every `SetAttribute`). The core end-to-end test covers all six.

## 0.7.0 — 2026-12-15

- Add auto-execute folder: `%APPDATA%\Caesium\autoexec` runs its `.lua`/`.luau` files in name order when the sandbox attaches, each logged (`autoexec · name`), with a 256 KiB per-file cap, a 32-file cap, a sidebar `autoexec on/off` row and a palette toggle persisted in `settings.json`. Scanning lives in `src/common/autoexec.cpp` with tests.
- Add editor typing helpers: Enter after a block opener indents the new line by 4 spaces; openers `( [ { ' "` insert their closer with the cursor inside; typing a closer or quote already at the cursor skips it; Backspace on an empty pair removes both. Helpers in `src/common/editops.cpp` with tests.
- Add font zoom: `Ctrl+=`, `Ctrl+-` and `Ctrl+0` (plus keypad and palette rows) change the editor font between 12 and 28 px and persist it in `settings.json`.
- Add settings export/import: palette rows write and read `workspace/caesium-settings.json` (theme, follow, console height, font size, autoexec); corrupt or out-of-range files show a clear error and leave live settings untouched. Logic in `src/common/settings_io.cpp` with tests.
- Add a sidebar `workspace · N` list of `.lua`/`.luau` files under `%APPDATA%\Caesium\workspace`; click a row to open it. Lowercase pass over context menus, palette rows and buttons. `caesium.exe --render` refreshes all twenty renders at 1920x1080 and 1366x768.

## 0.6.3 — 2026-12-15

- Add duplicate line: `Ctrl+D`, the editor right-click menu or `Duplicate line` in the palette copies the line under the cursor right below it and keeps the cursor at the same column on the copy. Last line without a trailing newline, empty text and blank lines are handled. Logic in `src/common/editops.cpp` with tests.
- Add toggle comment: `Ctrl+/` (and the right-click menu / `Toggle comment` in the palette) adds `-- ` after the indentation of every line touched by the selection, or removes it when every non-blank line is already commented. Blank lines are skipped, already-commented lines are not doubled, and the selection is mapped onto the new text. Logic in `src/common/editops.cpp` with tests.
- `caesium.exe --render` adds `-duplicate` and `-comment` captures at 1920x1080 and 1366x768, produced by the same functions the hotkeys call.

## 0.6.2 — 2026-12-15

- Add recent files: every file opened as a tab (open dialog, drag and drop, recent row) goes to a front-inserted list of eight, deduplicated by lower-case path with either slash. `Ctrl+P` shows the rows under the search (`recent · path`); Enter opens the file, and a file that has moved away is dropped with a clear error instead of leaving a dead row. Stored in `settings.json` under `recent`; helpers in `src/common/recent.cpp` with tests.
- Add Save console output (`save` next to `clear` in the output header, and `Save console output` in the palette): writes `workspace/output-YYYYMMDD-HHMMSS.txt` in `%APPDATA%\Caesium` with the same `[level] text` lines Copy output uses and says `output saved · workspace/<name>`. An empty console warns and writes nothing. Formatting in `src/common/outfmt.cpp` with tests.
- Add `Ctrl+Tab` / `Ctrl+Shift+Tab` to cycle tabs forward and back with wrap-around, also in the palette (`Next tab`, `Previous tab`); index math in `nav::cycle_index` with tests.
- Fix the command palette layout: the selected row text now uses the accent ink colour, long detail paths are cut from the front with `...` so they never print over the label, and the window height follows the visible rows so the last row is no longer clipped. `caesium.exe --render` adds `-palette` (recent files) and `-saved` (real save path) captures at 1920x1080 and 1366x768.

## 0.6.1 — 2026-12-15

- Add find and replace in the editor: `Ctrl+H` opens the find bar focused on the replace field (`Ctrl+F` still finds). The bar now shows the live match count, a `replace` button (Enter in the replace field) that swaps the current or next match and selects the inserted text, and an `all` button that replaces every match and reports how many. Case folding and matching follow the `Aa` toggle, empty searches are ignored, and replacement text is never scanned again. The engine lives in `src/common/replace.cpp` with tests.
- Add go to line: `Ctrl+G` opens a small input; a 1-based line (`12`, `:12`) moves the cursor to its first column, numbers past the last line clamp to the end, anything else shows a clear range message and keeps the box open. Esc closes it. Also in the command palette and the editor right-click menu. Parsing lives in `src/common/nav.cpp` with tests.
- The status bar shows the cursor position (`ln 12, col 5`) and the selection size (`sel N`), and its shortcut hint names `Ctrl+H replace` and `Ctrl+G line`.
- `caesium.exe --render` now also writes `caesium-1920x1080-replace.png`, `caesium-1366x768-replace.png`, `caesium-1920x1080-goto.png`, `caesium-1366x768-goto.png` and the `-replaced` pair, which runs the real replace-all path over the demo script before capture.

## 0.6.0 — 2026-12-15

- Add a completion popup: `Ctrl+Space` opens a filterable list at the cursor with snippets (`for loop`, `if block`, `task.spawn`, `pcall`), Luau keywords, globals, executor helpers (`writefile`, `readfile`, `loadstring`, `request`, ...) and member suggestions after `game:`, `task.`, `Instance.`, `string.`, `table.`, `math.` and `os.`. Enter or a double click inserts the text, replacing the typed prefix; Esc closes. The engine lives in `src/common/complete.cpp` and is covered by tests.
- Add the `rgb` theme: a dark skin whose accent, buttons, selection and borders follow a hue that cycles the full circle every 9 seconds. The hue holds still when Windows animations are turned off (`prefers-reduced-motion` equivalent), and the choice persists in settings.
- Dark default is now `carbon` (no violet accent on a fresh install). The theme picker lists lowercase names: caesium, carbon, midnight, rgb, daylight.
- Lowercase labels across the workspace: buttons, section labels (`session`, `scripts`, `output`), the follow toggle and the status hints. The status bar now names `Ctrl+Space complete`.
- `caesium.exe --render <folder>` writes `caesium-1920x1080.png` and `caesium-1366x768.png` (default dark workspace), `-rgb.png` and `-complete.png` for the rgb accent and the completion popup. Capture runs with its own temporary data folder, so it never reads or writes `%APPDATA%\Caesium`.
- Add `.github/workflows/ci.yml`: configure, Release build and `ctest` on every push and pull request.

## 0.5.0 — 2026-12-15

- Add a static lint before F5: bare `wait()`, `spawn()` and `delay()` calls warn in the console with the line and the `task.*` replacement, and lines longer than 120 characters warn too. Comments and strings are skipped and the script still runs. `tests/test_common.cpp` covers the scan.
- Add `--profile <name>` for a second window with its own settings and tabs under `%APPDATA%\Caesium\profiles\<name>`. The name is lower-cased, capped at 24 characters of letters, digits, `-` and `_`, and anything else falls back to the default folder.
- README, BUILD.md and release notes cover both.

## 0.4.0 — 2026-12-15

- Add the executor helper pack to the sandbox: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `gethui`, `getcallingscript`, `isreadonly`, `setreadonly`, `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`, `firetouchinterest`.
- Add instance signals: `Changed`, `GetPropertyChangedSignal`, `ChildAdded`, `ChildRemoved`, `AncestryChanged`, `Destroying`, `BindableEvent`, `GetAttribute` / `SetAttribute`.
- Add `docs/BUILD.md` with the full build, test and release steps, and a Quickstart section in the README.
- Core end-to-end test covers every new helper and signal.

## 0.74.0 - 2026-12-20

- **Tab rename in place.** A `rename tab...` entry in both tab context menus swaps the label for an inline edit — Enter commits, Esc cancels, click-away commits. A candidate trimmed to empty keeps the old name; trailing spaces are trimmed, interior spaces survive (`rename_tab::trimmed` / `applied` / `changed` in `src/ui/tab_rename.hpp`). A success toast names the new title. Trim, empty-keeps-old and no-op tests.
- **Hub "clear recents".** A `clear recent` button next to the hub search wipes the recently-run history (run counters stay) with a confirmation toast naming the removed count; an empty history is a no-op notice (`fx::hub_clear_recent` in `src/ui/hub_clear.hpp`). Count-and-wipe and counters-stay tests.
- Version bumped to 0.74.0 everywhere; all renders regenerated at six sizes with the new version, a new `-renametab` capture and a new `-clearrecent` capture.

## 0.73.0 - 2026-12-20

- **Duplicate tab.** `Ctrl+Shift+D` clones the active tab: content (unsaved edits included), name gaining a " (copy)" suffix, path, pin state and bookmarks, inserted right after the original and activated. Pure clone helpers `dup::duplicated_name` / `clone_tab` / `duplicate_insert_index` in `src/ui/tab_duplicate.hpp`; wiring in `App::duplicate_tab`, the chord, a `duplicate tab` palette command and both tab context menus. A success toast names the clone. Clone, independence and insert-index tests.
- **Word wrap toggle.** `Ctrl+Alt+W` flips the editor's wrap preference, persisted in `settings.json` as "word_wrap" like the other toggles — an absent key or wrong-typed value keeps the off default (`wrap::toggled` / `from_settings` / `to_settings` in `src/ui/word_wrap.hpp`); also a settings-modal checkbox and a `toggle word wrap` palette command. Persistence round-trip and junk tests.
- Version bumped to 0.73.0 everywhere; all renders regenerated at six sizes with the new version, a new `-duptab` capture and a new `-wrap` capture.

## 0.72.0 - 2026-12-20

- **Reopen closed tab.** `Ctrl+Shift+T` brings back the most recently closed tab: content (unsaved edits included), name, path, pin state and bookmarks, reinserted at the strip position it closed at — clamped over the live count when the strip kept moving. Pure LIFO stack `reopen::ClosedTabStack` (cap 10, drop-oldest; an empty pop is a no-op) and `reopen::reopen_insert_index` in `src/ui/tab_reopen.hpp`; wiring in `App::close_tab` (push) and `App::reopen_closed_tab` (pop), the chord, a `reopen closed tab` palette command and both tab context menus. A success toast names the restored tab. Stack, cap, clamp and no-op tests.
- **Title-bar uptime.** The window title gains a compact " · up 1h 02m" suffix, refreshed every 30 s (`fx::format_title_uptime` / `title_uptime_suffix` in `src/ui/title_uptime.hpp`; the minor unit zero-pads next to a major one — `1h 02m`, `2d 03h` — minutes-only reads unpadded). Formatter tests for the zero, minutes, hours and days cases.
- Version bumped to 0.72.0 everywhere; all renders regenerated at six sizes with the new version and a new `-reopen` capture showing the restored tab strip with its success toast.

## 0.71.0 - 2026-12-20

- **Activity log kind filter.** Three toggle chips (`info` / `warn` / `error`) at the top of the Activity log viewer: a lit chip shows its kind, a dim one hides it. The info chip covers the non-warning non-error kinds (info, success, update), so a future kind shows by default. Pure pass `log_kind_filter` over the palette-filtered indices (`fx::log_kind_filter` / `log_kind_group` / `LogKindChips` in `src/ui/log_filter.hpp`): stable, order-keeping, out-of-range indices dropped, an empty result falls back to the muted "nothing matches the filters" row. Mapping, hiding, composition-with-the-text-filter and all-off tests.
- **Copy log action.** The Activity log `copy` button now runs a pure join — one line per visible (filtered) entry, newest first, a `warn: ` / `error: ` prefix on those kinds so the plain text keeps the severity (`fx::action_log_copy_text` / `action_log_copy_line` in `src/ui/log_filter.hpp`) — and a success toast names the copied line count. Join, prefix and filter-pipeline tests.
- Version bumped to 0.71.0 everywhere; all renders regenerated at six sizes with the new version and the kind chips in the activity-log capture (warn dimmed, its row hidden).

## 0.70.0 - 2026-12-20

- **Hub list import/export.** `Export lists` / `Import lists` in the hub modal write/read `workspace/caesium-hub-lists.json`: favorites, recent history and run counters in the hub.json schema plus a `"schema":"caesium-hub-1"` mark. Import merges run counters as the max of the two sides, unions favorites (local order first), caps the merged recent history at 20 and leaves every unknown source key intact. Pure helpers `hub_lists_export_json`, `hub_lists_import_json`, `hub_lists_merge_runs` / `_favorites` / `_recent` in `src/ui/hub_transfer.hpp`; a foreign schema key is a refused order, a missing one (plain hub.json) is accepted. Round-trip, merge-max, union, unknown-source and junk-body tests.
- **Backup now.** A `backup now` status-bar button triggers the same save the backup reminder points at, with a success toast naming the written path and a cooldown toast inside the 60 s gate. Pure gate `backup_can_run_again` in `src/ui/backup_now.hpp`: free after exactly 60 s, never-run is free, a clock reading behind the last stamp is not. Gate tests.
- Version bumped to 0.70.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version, the hub capture showing the lists-exchange buttons and a new `-backupnow` capture showing the status-bar button with its toast.

## 0.69.0 - 2026-12-20

- **Session summary export.** A `summary` button in the Activity log footer and a `copy session summary` command in the Ctrl+K palette put one compact JSON line on the clipboard: `{"version":...,"uptime_seconds":...,"session":{"events":...,"errors":...,"warnings":...,"span_seconds":...},"toasts":{"info":...,"success":...,"error":...}}`. Key order is fixed by the builder (`fx::session_export_json` in `src/ui/session_export.hpp`), a negative uptime or span reads as zero, and the toast counts come from the same toast ring the viewer shows. Pure builder with stable-key-order and zero-case tests.
- **Script Hub sort by runs.** A `Sort by runs` checkbox in the hub modal reorders the visible rows by the per-listing run counter, most run first (`fx::hub_rows_by_runs` in `src/ui/hub_sort.hpp`); ties keep the ranked listing order, never-run listings sort as zero runs, and turning the toggle off restores the filter ranking. Stable-sort helper with tie and zero tests.
- Version bumped to 0.69.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version and the hub capture showing the ticked sort toggle with the reordered rows.

## 0.68.0 - 2026-12-20

- **Toast history in the activity log.** Faded toasts no longer vanish: `App::toast` and the script warn/error drain path record every toast into a `fx::ToastHistory` ring (the last 50, mutex-guarded append + cap in `src/ui/toast_history.hpp`), and the Activity log viewer shows a `recent toasts (N)` section at the bottom — time, tinted kind, text, newest first — with its own `clear` button. Ring tests cover the cap, the drop-oldest order, the fields and clear.
- **Keyboard-first Script Hub.** In the hub modal, Up/Down move a selection highlight over the ranked rows (accent wash behind the title line, wrapped at both ends, clamped when a shorter filter result comes back, auto-scrolled into view on move) and Enter runs the highlighted row — the top scored row when no arrow has moved it — only while a search filter is active and the search box is not the focused field. Pure helper `hub_selection_move` in `src/ui/hub_search.hpp` with clamp/wrap/empty tests.
- Version bumped to 0.68.0 everywhere; all renders regenerated at six sizes with the diagnostics capture showing the new version, the hub capture showing the selection highlight and the activity-log capture showing the recent-toasts section.

## 0.67.0 - 2026-12-20

- **Script Hub filter ranked by the palette scoring.** The hub filter box reuses `palette_score` (prefix > word start > substring) over title, game and source; ties keep the listing order and an empty result draws the muted `no scripts match this filter` row. Pure helpers `hub_row_score` / `hub_search_rows` in `src/ui/hub_search.hpp`; test-ui covers the score ladder, the gating (source, keyless, favorites-only, recently-run-only) and the empty result.
- **Script Hub run counters.** Each row shows `· N runs`; counts live in `hub.json` under `"runs"` keyed `source:id`, incremented on `Run` and never persisted when zero. Pure helpers `run_count` / `bump_run` plus the extended `meta_to_json` / `meta_from_json` in `src/common/scripthub.cpp`; `test-common` covers the counter, the round trip and the junk-value skips.
- Version bumped to 0.67.0 everywhere; renders regenerated at six sizes with the hub capture showing the run counts.

## 0.66.0 - 2026-12-20

- **Script Hub opens for real.** `draw_hub_modal()` was defined but never called after `draw_log_modal()`, so the hub window never appeared; the call is wired in and `preview_hub()` closes the Activity log modal left open by the previous capture. The `-hub` render now shows the Script Hub at all six sizes.
- **Favorites, recently-run history and filters in Script Hub.** `Star`/`Unstar` per row, `Run` pushes the listing onto a 20-entry history, both persisted to `hub.json` (`favorites`, `history`, `source:id` keys), plus `Favorites` and `Recently run` filter checkboxes and a `N starred · M recent` readout. Pure helpers in `src/common/scripthub.cpp`; `test-common` covers keys, toggling, history cap/dedupe, combined filters and the JSON round trip (49/49).
- **Export table helpers for the resolver.** `pe::export_names` / `pe::find_export` in `src/inject/pe_map.cpp` walk the export directory of a laid-out image with bounds checks, report forwarders (`KERNEL32.Foo`, RVA 0) and match the exact import string. Tests: a synthetic `MSVCP140.dll` import named `?AU_Crt_new_delete@std@@` resolves only by its full mangled name; the stripped `Query_perf_counter` fails with the full name in the error; live System32 MSVCP140, winhttp and bcrypt exports resolve from the real mapped PEs (test-inject log: `msvcp140.dll / winhttp.dll / bcrypt.dll mapped from System32 in target`), and kernel32 forwarders are detected. `test-inject` 24/24, `ctest` 5/5.
- Version bumped to 0.66.0 everywhere; 264 renders regenerated at six sizes.

## 0.65.0 - 2026-12-20

- **Close safeguard for unsaved edits.** With unsaved edits in at least one buffer, clicking the window close affordance (the title bar X, `Alt+F4`) shows a one-time confirm strip (`N unsaved edits — leave anyway?`, with `stay` and `leave anyway`) instead of losing them. Confirming starts a five-minute grace window: a quick double-close still closes, and after the grace the strip asks again. Clean buffers close without asking. The decision logic (`should_confirm_close`, `close_confirm_text` in `src/ui/close_guard.hpp`) is pure with test-ui coverage; the hook is a `WM_CLOSE` check in the window proc that raises the strip and lets the five-minute grace through.
- **Auto-tab switcher locked in with tests.** `Ctrl+Tab` cycles to the next open tab and `Ctrl+Shift+Tab` to the previous, wrapping at both ends, through the pure `next tab index` helper (`cycle_index` in `src/common/nav.cpp`); the edge tests for wrap, a single tab, two tabs and the shift direction are all in test-common.
- Version bumped to 0.65.0 everywhere; renders regenerated at all six sizes with a new `-close` capture.

## 0.64.0 - 2026-12-20

- **Word count in the status bar.** A live muted `N words · M chars` segment for the active buffer, next to the cursor readout — words are whitespace-separated runs, the character count excludes the trailing newline (a UTF-8 multibyte character counts once), and an empty buffer draws no segment at all. The counter is allocation-free and walks the same text the status bar already reads. Pure logic (`count_words`, `count_chars`, `word_count_segment` in `src/ui/word_count.hpp`) with test-ui coverage.
- **Go to line in the Ctrl+K command list.** The `Ctrl+G` modal and the Ctrl+P palette already jump; the Ctrl+K commands now carry the same `go to line` entry, dispatched through the same open path with the clamped 1-based line parsing in `src/common/nav.cpp`.
- Version bumped to 0.64.0 everywhere; renders regenerated at all six sizes.

## 0.63.0 - 2026-12-20

- **Tab pinning.** Right-click a tab (in the strip or the sidebar's open-tabs list) and choose `pin`: the tab moves to the front of the tab bar and keeps an accent bar on its left edge; `unpin` puts it back in order. Pinned tabs never drop out of the tab-limit eviction — when the model is full, `Tabs::add` evicts the oldest unpinned tab instead of refusing, and only a bar of nothing but pins shows the usual `tab limit reached`. The pin state persists in the tabs state file, and the parallel editor storage follows the reorder. The pure ordering/eviction helpers (`pinned_first_order`, `first_unpinned_index` in `src/ui/tab_pins.hpp`) have test-ui coverage.
- **Backup reminder.** While the active buffer has been dirty for 20 minutes with no durable snapshot of its current text — not saved, not autosaved, nothing in the edit-history store covering it — a muted one-time strip points at Ctrl+S (`no backup of this edit yet · it only lives in memory · ctrl+s saves`). Dismissing keeps it quiet for the rest of the session; the choice is never persisted. The decision logic (`should_remind`, `dirty_minutes` in `src/ui/backup_remind.hpp`) is pure with test-ui coverage.
- Version bumped to 0.63.0 everywhere; renders regenerated at all six sizes with new `-pins` and `-backup` captures.

## 0.62.0 - 2026-12-20

- **Font size quick-adjust ladder.** The Ctrl+= / Ctrl+- chords (and the keypad +/- variants) now walk the console/editor font size through a readable preset ladder (12, 13, 14, 16, 18, 20, 22, 24, 26, 28 px) instead of free-stepping by 2, with a muted two-second `font N px` toast naming the new size and the usual `· limit` toast at either end; a slider-restore that landed between rungs snaps to the nearest rung in the walking direction. The settings-modal buttons and slider keep their free stepping. The ladder walk, end clamps and off-ladder snapping are pure logic (`font_size_step` in `src/ui/font_zoom.hpp`) with test-ui coverage.
- **Focus mode.** `Ctrl+Alt+F`, an appearance-section toggle in the settings modal and a command in both palettes: while the main editor owns keyboard focus, the sidebar tool tiles hide outright and the banner strips dim to 55% so the script is the only thing on screen — the output filter chips and copy/clear stay, they are part of the working surface. Off again (or clicking away) restores everything instantly; the toggle is saved in settings.json as `focus_mode`. The visibility/alpha helpers (`focus_chrome_visible`, `focus_chrome_alpha` in `src/ui/focus_mode.hpp`) are pure with test-ui coverage.
- Version bumped to 0.62.0 everywhere; renders regenerated at all six sizes with a new `-focus` capture.

## 0.61.0 - 2026-12-20

- **Clipboard settings export/import.** The settings modal gains `copy settings` and `paste settings`: copy serialises the effective settings — theme, mode, reduce motion, follow, output filters, console height, font size, window and overlay opacity, format-on-save and indent, autosave, auto-attach, auto-exec — as one versioned JSON payload (`{"format":"caesium-settings","version":1,...}`) onto the clipboard; paste validates it back and only then applies, so invalid JSON, a wrong format marker or an out-of-range field shows an error toast and never touches a single field. Both are also in the Ctrl+P palette and the Ctrl+K command list. The payload struct, serialisation and strict validation live in `src/ui/settings_transfer.hpp` with test-ui coverage (round-trip, defaults round-trip, garbage rejection with the output-untouched guarantee).
- **First-run tips.** On the very first run — no `tips_seen.txt` marker next to `settings.json` — the workspace opens a short three-tips strip (Ctrl+P palette, Ctrl+K command list, Ctrl+Alt+T cycle theme) with a `got it` button that writes the marker so it is never shown again; the corner X counts as a dismissal too, and a failed marker write still keeps the strip quiet for the rest of the session. Never shown in the render harness's temp data root. The should-show state machine (`should_show_tips`) and the pinned tip list live in `src/ui/first_run.hpp` with test-ui coverage.
- Version bumped to 0.61.0 everywhere; renders regenerated at all six sizes with a new `-tips` capture.

## 0.60.0 - 2026-12-20

- **Session stats footer.** The activity log footer now sums the ring into one compact line: total events, error and warn counts, and the oldest-to-newest span formatted human (`14 events · 2 errors · 6m span`; `0 events` on an empty ring, error/warn segments appear only when nonzero, a ring crossing midnight adds a day to the span). With an active filter the line keeps the ` · N shown` / ` · nothing matches the filter` tail. Parsing, span formatting and the line assembly are pure logic in `src/ui/session_stats.hpp` with test-ui coverage.
- **Quick theme cycling.** `Ctrl+Alt+T` cycles to the next skin in the themes panel list live (wrapping from the last skin back to the first), with the same `theme · <name>` toast the panel rows fire; the chord and the command are also in the Ctrl+P palette, the Ctrl+K command list and the F1 shortcuts sheet. The wrap/clamp logic is pure (`theme_cycle_next` in `src/ui/theme_cycle.hpp`) with test-ui coverage.
- Version bumped to 0.60.0 everywhere; renders regenerated at all six sizes with the refreshed `-actionlog` capture showing the stats footer.

## 0.59.0 - 2026-12-20

- **Activity log.** A session-only ring of the last 200 user-relevant events (toasts fired, settings saved, theme changes, update checks, attach/disconnect, warn and error console lines) with a viewer: timestamped rows newest first, kind tinted, a filter box reusing the palette scoring, copy-to-clipboard and clear. Open from the sidebar `Activity` button or the Ctrl+K command list. Ring, clock formatting and filtering live in `src/ui/action_log.hpp` with test-ui coverage; nothing is persisted.
- **Update check schedule indicator.** The version pill tooltip and the updates panel show when the next automatic check fires (`next check: in 9m 41s`, `next check: due now`); the pure helpers `next_check_in`/`next_check_line` extend `src/common/update_schedule.hpp` with test-ui coverage.
- Version bumped to 0.59.0 everywhere; renders regenerated at all six sizes with a new `-actionlog` capture.

## 0.58.0 - 2026-12-20

- **Live diagnostics panel.** The sidebar tools grid, the Ctrl+P palette and the Ctrl+K command list all open a Diagnostics panel: the attached core's diagnostics reply flattened into key-value rows — pid, uptime, mode, version, init state (`ok` / `degraded` / `waiting`) and the `init_error` line when the core runs degraded, then the pipe name — refreshed every 2 s while the panel is open on the existing Diagnose/Diagnostics round-trip, with a muted "last refresh" line and a manual `refresh now` button. Detached, the panel asks for a target instead of showing stale data.
- **Status-bar uptime clock.** A toast-free `up 1h 23m` counter in the status bar (both simple and advanced layouts), counting session uptime since the workspace process started. Uptime formatting, the row layout and the refresh line are pure logic in `src/ui/diagnostics.hpp` with unit tests (`test-ui`).
- Version bumped to 0.58.0 everywhere; renders regenerated at all six sizes with a new `-diagnostics` capture.

## 0.57.0 - 2026-12-20

- **Degraded-core banner.** While the attached core reports a non-empty `init_error` in its diagnostics, a persistent warning strip sits at the top of the window (amber edge, the message, a dismiss `x` pinned to the right). Dismissing hides the current message for the session only — nothing is written to disk — and a different message re-opens the strip; a healthy report clears it. The strip eases in over 160 ms (opacity ramp plus the height settling) and reduce motion skips the animation. The dismiss state machine is pure logic in `src/ui/status_banner.hpp` with unit tests (`test-ui`).
- **Settings search.** The settings modal gains a full-width `search settings` field: an empty query shows every row, otherwise the same palette scoring that ranks Ctrl+K commands (prefix > word-start > substring, case-insensitive) filters rows and section headings by label and keywords (`opacity`, `autosave`, `attach`, ...). Keywords and row visibility live in `src/ui/settings_search.hpp` reusing `palette_score`, with unit tests (`test-ui`).
- Version bumped to 0.57.0 everywhere; renders regenerated at all six sizes with new `-banner` and `-settings-search` captures.

## 0.56.0 - 2026-12-20

- **Command palette (Ctrl+K).** Centered overlay with every command and action: switch theme (one row per skin), cycle accent preset, toggle rgb cycling, open the themes panel, open each tab, check for updates, save settings, keyboard shortcuts. Type-to-filter with prefix > word-start > substring scoring, arrow keys move the selection, Enter runs, Esc closes; every action confirms with a toast. Pure filtering/scoring logic lives in `src/ui/command_palette.hpp` with unit tests (`test-ui`).
- **Tab history.** The last visited tab is saved as `last_tab` in `settings.json`, restored clamped on launch (`clamp_last_tab` refuses junk and empty states) and shown as a toast-free `last tab: X` status-bar hint.
- Version bumped to 0.56.0 everywhere; renders regenerated at all six sizes with a new `-commands` capture.

## 0.55.0 - 2026-12-20

- **Toast notifications.** Success/info/error toasts (green tick, accent dot, red edge) stack bottom-right, auto-dismiss after ~4 s and fade out over the final 350 ms — opacity only, no transform, and `reduce motion` skips the fade. Fired when settings are saved, themes or accent presets change, RGB cycling toggles, presets/exports land and an update is found. Pure timing lives in `src/ui/toast_fx.hpp` with unit tests (`test-ui`).
- **Overlay opacity slider.** Settings > appearance gains `overlay opacity` (50-100 %): the alpha of the whole drawn menu via ImGui `style.Alpha`, independent of the window fade. Default 100 %, persisted in `settings.json` as `overlay_opacity`.
- **Keyboard shortcuts.** `Ctrl+T` cycles accent presets and `Ctrl+Shift+R` toggles RGB cycling. To keep every chord single-purpose, new tab moved to `Ctrl+N` and attach Roblox to `Ctrl+Alt+R`. The shortcuts sheet (F1) and the settings modal now carry an `info` section with the version line and the full shortcut table.
- Version bumped to 0.55.0 everywhere; renders regenerated at 1920x1080, 1440x900 and 390x844 with a new toast-corner capture.

## 0.54.0 - 2026-12-20

- **Themes panel.** New `themes` button in the topbar opens a sheet with every skin, eight accent presets (mint, violet, amber, rose, cyan, lime, magenta, steel — fixed hues applied on top of any skin) and the RGB accent cycle on one surface. The accent choice and the cycle state persist in `settings.json` (`accent`, `rgb`); RGB cycling recolours any skin's accent set over time and can be turned off from the panel or the topbar chip.
- **Update pill, always visible.** The topbar shows the update state at rest ("updates" / "checking" / "up to date"), not only when a release is waiting. The tooltip carries a one-line changelog; the click opens the updates panel with the full notes, download and install.
- **Micro-animations, reduced-motion aware.** The themes sheet enters with a 160 ms alpha ramp and a 6 px drop, the update dot breathes while a release waits, and the topbar/themes button keep the eased hover — all of it frozen instantly by the persisted `reduce motion` setting.
- Renders regenerated at 1920x1080, 1440x900 and 390x844.

## 0.53.1 - 2026-12-20

- **Boot trace for the mapped core.** `dllmain.cpp` writes `%TEMP%\caesium-<pid>-boot.log` with kernel32 only (attach, CreateThread result and error, thread entry, CaesiumStart result, exception code). When the pipe never opens on a CI runner, the test prints the core log and this boot trace.
- **ProcessPrng is never a fail-closed stub.** When `bcryptprimitives.dll!ProcessPrng` (the OS random source VCRUNTIME/MSVCP use for the security cookie and std::thread state) cannot be resolved from the mapped module, it forwards to the real `advapi32.dll!SystemFunction036` (RtlGenRandom) mapped in the target instead. A fail-closed stub there stopped the core worker thread before it opened its pipe on Windows Server 2025.
- Tests: `test-inject` 22/22 local, `ctest` 4/4.

## 0.53.0 - 2026-12-20

- **The core pipe always opens.** A failed sandbox boot used to kill the engine before the pipe server started, so the host only saw `could not reach the core pipe` with no reason. The engine now runs degraded: the pipe answers, every execute replies `{ok:false,error:"core init failed: ..."}` and Diagnose carries `init_error` — the pending "could not reach the core pipe for pid ..." reports WHY.
- **CI evidence for a silent bare target:** when the mapped core never serves the pipe, `test-manual-map` prints the target's own `%TEMP%\caesium-<pid>.log` before failing, so the next red run names the real cause.
- Tests: `ctest` 4/4 (inject 2.7 s local), `test-inject` all green.

## 0.52.4 - 2026-12-20

- **Fixes the bare-target crash on Windows Server 2025 (CI red in 0.52.3 with `target exit 0xc0000005`).** `msvcrt.dll`, mapped as a child of `winhttp.dll`'s tree, ran its DllMain outside the loader list and crashed the target. Helper modules past depth 0 now skip DllMain for `msvcrt.dll` only; the CRT/CNG family the core calls directly still runs it.
- **Write failures now report offset, size, base, pid and target exit code.**
- **Tests:** `test-inject` 22/22, `ctest` 4/4.

## 0.52.3 - 2026-12-20

- **Fixes the red CI since 0.52.0 (`map bcrypt.dll from System32 failed: WriteProcessMemory failed (GetLastError=5)`).** On Windows Server 2025, mapping `winhttp` + `bcrypt` followed deep imports (`wintrust` -> `wldp` -> `sxs` -> ...) into ~500 loader-only system DLLs and the next write failed with error 5. Real mappings now stop at depth 2; deeper missing imports get the no-op or `STATUS_UNSUCCESSFUL` stub, loaded modules still resolve to their real export, and ordinals past that depth get a fail-closed stub instead of aborting the map.
- **Mapped helper DLLs use the core image's safe write order:** allocate `PAGE_READWRITE`, write in 64 KB chunks with a short retry, then `VirtualProtectEx` per section. A failed write reports offset, size, base, pid and target exit code.
- **Tests:** `test-inject` 22/22 (bare static-CRT target maps MSVCP140, VCRUNTIME140, ucrtbase, winhttp, bcrypt from System32 and answers through the pipe), `ctest` 4/4.

## 0.52.2 - 2026-12-20

- **Import stubs no longer have a pool limit.** Every stub has one of two behaviours (success no-op, or `STATUS_UNSUCCESSFUL`), so both now live at two fixed slots in the stub page written once; any number of imports can share them. On a Windows build whose `bcrypt.dll` imports `api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation`, mapping `winhttp` + `bcrypt` + their dependency tree filled the old per-import stub pool; the next import that needed a stub returned 0 and the whole map aborted with `cannot write a stub`. That cannot happen now.
- **Dependencies already loaded in the target keep their real base** instead of a second mapped copy.
- **Tests:** `test-inject` 22/22 (bare static-CRT target maps `MSVCP140.dll`, `VCRUNTIME140.dll`, `ucrtbase.dll`, `winhttp.dll`, `bcrypt.dll` from System32 and answers through the pipe), `ctest` 4/4.

## 0.52.1 - 2026-12-20

- **Stub pool enlarged: 24,576 import stubs in a 256 KB page (was 8,192 in 128 KB).** On a Windows build whose `bcrypt.dll` imports `api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation`, mapping `winhttp` + `bcrypt` + their dependency tree filled the old 8,192-slot stub pool; the next import that needed a stub failed with `cannot write a stub`, which surfaced as `bcrypt.dll: cannot resolve api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation` and aborted the whole map. The pool now holds 24,576 stubs and the thunk area moved after them.
- **Dependencies already loaded in the target keep their real base.** When a module mapped from System32 imports something that is already loaded in the target (module list or PEB), the mapper uses that base instead of mapping a second copy.
- **Tests:** `test-inject` 22/22 (including the bare static-CRT target that maps `MSVCP140.dll`, `VCRUNTIME140.dll`, `ucrtbase.dll`, `winhttp.dll` and `bcrypt.dll` from System32), `ctest` 4/4, CI green on Windows Server 2025 and Windows 11.

## 0.52.0 - 2026-12-20

- **Manual map fixes the real Roblox failure (`MSVCP140.dll!Query_perf_counter ... cannot write a stub`, `winhttp.dll -> safe stub (fail closed)`).** The mapper now resolves every import of the core for real, before the image is written:
  - **Modules absent from the target are mapped from System32**: `MSVCP140.dll`, `MSVCP140_1/2/ATOMIC_WAIT/CODECVT_IDS`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`, `ucrtbase.dll`, `winhttp.dll`, `bcrypt.dll` and their dependency tree (relocations, imports resolved recursively up to depth 8, exports by RVA from a local instance). No `LoadLibraryW` in the target, no fail-closed stub for any import the core needs.
  - **Real modules mapped or target module list**: a module already in the target (toolhelp snapshot or PEB loader list) resolves by base + RVA; a module that is not there is mapped from its System32 PE.
  - **Delay-load imports** (data directory 13, RVA and legacy VA forms) are resolved too: `bcrypt.dll` -> `bcryptprimitives.dll`, `winhttp.dll` -> `bcryptprimitives.dll` and friends.
  - **Loader-only DllMain quirks handled in mapped modules:** `LdrDisableThreadCalloutsForDll` is a success no-op stub (the module is not in the loader list), `GetModuleHandleExW(FROM_ADDRESS/UNCHANGED_REFCOUNT, self)` answers the mapped base through a small thunk so `bcrypt.dll` DllMain succeeds, the stub/thunk page is enlarged to 128 KB (8192 slots) and stays alive after attach, and a mapped module records `msvcp140.dll: DllMain returned 0` or `the target process exited after mapping <dll>` instead of failing later with a bare access denied.
  - **API sets** (`api-ms-win-*` and `ext-ms-win-*`) ask the local loader first for the real host of this Windows build (`ucrtbase`, `kernelbase`, `user32`, ...), then the family table.
  - **Root causes found:** the stub pool was capped at 96 entries and `MSVCP140` (86), `VCRUNTIME140` (15), `VCRUNTIME140_1` (1) and (when ucrtbase is absent) the 97 `api-ms-win-crt-*` imports overflowed it -> "cannot write a stub"; and `ucrtbase.dll` / `MSVCP140.dll` were not in the map allow-list, so Roblox (no CRT DLLs loaded) could never resolve them.
- **Evidence:** new `inject-target-bare.exe` (static CRT, only `kernel32.dll` imported, like Roblox: no MSVCP140, VCRUNTIME140, ucrtbase, winhttp or bcrypt loaded) -> `manual_map_into_a_bare_target_maps_the_cpp_runtime_and_serves_the_pipe` maps all five from System32 and the core answers `print('bare map hello')` through the pipe. `test-inject` 22/22, `ctest` 4/4. The next real line in the game (Hyperion page guard after DllMain) is reported by the existing guard check.

## 0.51.0 - 2026-12-20

- **`debug.getstack(level, index)` is real.** It reads the running frame: `index 0` is the current line, then the frame's stack slots (arguments, locals and temporaries) straight from the Luau call info. New `debug.setstack(level, index, value)` writes a slot back. The sandbox now compiles scripts with line info (`debugLevel = 1`), so the line number is non-zero.
- **`getscriptfromthread(thread)` is real.** `getscriptclosure(script)` remembers which script a closure came from; a coroutine created from that closure maps back to the script (`threadfunction_raw` reads the thread's function through Luau internals).
- **Probe evidence:** `debug.getstack(1, 1..4)` -> `A B local-x 42`, `debug.setstack(1, 4, 99)` -> `y == 99`, `getscriptfromthread(coroutine.create(getscriptclosure(s)))` -> `TestScript`.
- **Still nil:** `getnamecallmethod()` (the sandbox has no userdata `__namecall` path). Documented in `docs/SUNC.md`.
- **Tests:** new block in `tests/test_core_e2e.cpp`; `ctest` 4/4, `test-inject` 20/20.

## 0.50.0 - 2026-12-20

- **API-set schema for `api-ms-win-*` imports.** Every API-set contract now resolves through its host DLL that is already loaded in the target (or mapped from System32): `api-ms-win-crt-*` → `ucrtbase.dll`, `api-ms-win-core-*` → `kernelbase.dll`, `api-ms-win-core-com/winrt*` → `combase.dll`, `api-ms-win-security/service-*` → `advapi32.dll`, `api-ms-win-eventing-*` → `sechost.dll`, `api-ms-win-shcore*` → `shcore.dll`, `api-ms-win-shell*` → `shlwapi.dll`; unknown families ask the local loader for the real host. If no host resolves, the import gets a safe stub — the map never aborts and never asks the game to load the API-set name.
- **Never abort on a missing DLL:** the winhttp/msvcrt/advapi32 System32 mapping and bcrypt module-list/stub paths stay; an absent DLL is mapped from its System32 PE, else stubbed (cleanup calls no-op, the rest fail closed).
- **Mandatory update gate kept:** check at open and every 10 min, download, SHA-256 verify, install and relaunch; inject and sandbox are locked while the build is older than latest, short changelog in the modal.
- **Instance explorer and Problems tab:** verified and re-rendered at 1920/1440/390.
- **Tests:** new API-set host checks and absent-DLL checks; `test-inject` 20/20, `ctest` 4/4. The live manual-map of the core still resolves `winhttp.dll` from System32. **Not verified against live Roblox: the next line (whitelist `NO_ACCESS`, dead thread) can only come from the game.**

## 0.49.0 - 2026-12-20

- **Manual map maps `msvcrt.dll`, `advapi32.dll` and `winhttp.dll` from System32** when the target lacks them (relocations, recursive imports resolved the same way up to depth 3, DllMain run), with real exports by RVA from a local instance. Safe stubs remain only for UI stacks and anything that cannot be mapped. No `LoadLibraryW`/`LdrLoadDll` request is ever made to the game.
- **Import trace:** `CAESIUM_MAP_TRACE=1` (opt-in, zero cost when unset) prints how each import resolved; the same trace rides in the attach error, so the next real line (whitelist `NO_ACCESS`, dead thread) is visible.
- **Pipe diagnostics:** a clear line when the manual-mapped core pipe does not appear; newline escape fixed.
- **Tests:** `inject-target` loads `advapi32` and `msvcrt` like a normal desktop process; manual-map test maps `winhttp` from System32 (test-inject 22/22).

## 0.48.0 - 2026-12-19

- **Manual map maps missing system DLLs from System32.** When the target does not have a DLL loaded (`winhttp.dll`, `advapi32.dll`, `sechost.dll`, `rpcrt4.dll`, `msvcrt.dll`, ...), the mapper no longer aborts and no longer asks the game to load it: it parses the System32 PE, relocates it, resolves its imports (recursively mapping other missing modules, up to depth 3), writes the image and runs its DllMain. Exports of a mapped module resolve by RVA from a local instance (forwarders included). UI stacks (`user32`, `gdi32`, ...) and anything that cannot be mapped fall back to a safe stub. A per-import trace is printed with `CAESIUM_MAP_TRACE=1` and carried in the attach error; the live whitelist check (`NO_ACCESS after DllMain`) still reports the next real line.
- **Mandatory update:** check at open + every 10 min + on focus, auto-download, SHA-256 verify, auto install and relaunch; inject and sandbox are locked while a newer release is pending. Short changelog in the update modal.
- **Instance explorer:** real modal with services/children tree, filter, refresh, path insert.
- **Problems tab:** real modal listing warnings and errors with counts, jump to line, copy and clear.
- **Sidebar:** new explorer and problems tiles (4th row), icons for both.
- **Lighter on weak PCs:** no new timers or pollers, event-driven explorer, short animations with reduce-motion.
- Renders regenerated.

## 0.47.0 - 2026-12-19

- **Manual map no longer dies on `winhttp.dll` either.** Ezur's 0.44.0 trace showed bcrypt resolved from the target module list and then `cannot resolve WINHTTP.dll!WinHttpAddRequestHeaders (the target refused to load winhttp.dll)`. The mapper now never aborts because the target refuses to load a DLL: any system module (winhttp, ncrypt, sechost, ...) that is not loaded in the target resolves to a safe stub in the remote stub page (`generic_stub_kind`: cleanup/release calls such as `WinHttpCloseHandle`, `Release*`, `Free*`, `Destroy*` are `STATUS_SUCCESS` no-ops; everything that opens, sends or queries fails closed with `STATUS_UNSUCCESSFUL`), with a trace line `<module>!<name> -> safe stub (<kind>, module not loaded in target)`. Non-system runtime DLLs still try a remote load first and fall back to the same stub if refused. No `LoadLibraryW` of system DLLs in the target. `test-inject` 20/20 with new generic-stub checks. **Not verified against live Roblox: the next line after this fix can only come from the game.**
- **Renders regenerated** with the 0.47.0 build.

## 0.46.0 - 2026-12-19

- **Manual map no longer dies on `bcrypt.dll`.** The mapper asked the target to `LoadLibraryW("bcrypt.dll")`; Hyperion hooks `LdrLoadDll` and refused it (`cannot resolve bcrypt.dll!BCryptDestroyHash (the target refused to load bcrypt.dll)`). Imports now resolve against modules the target already has: `remote_module_base()` reads the module snapshot and falls back to the PEB loader lists (`PebBaseInformation` -> `PEB->Ldr` InLoadOrder list with `ReadProcessMemory`), then applies the base delta to the local export. API-set CRT imports (`api-ms-win-crt-*`) resolve through the target `ucrtbase.dll`. When `bcrypt.dll` is not loaded in the target, CNG imports get safe stubs in the remote stub page: cleanup calls (`BCryptDestroyHash`, `BCryptCloseAlgorithmProvider`, `BCryptFreeBuffer`, ...) are `STATUS_SUCCESS` no-ops, hashing calls fail closed with `STATUS_UNSUCCESSFUL`. `bcrypt.dll` and `ncrypt.dll` are never loaded through `LoadLibraryW` in the target; other system modules try the target module list first. On failure the error carries a trace of how each module resolved (`bcrypt.dll from target module list, base 0x...` or `bcrypt.dll!BCryptDestroyHash -> safe stub (no-op, ...)`), so the next real line after this fix is visible in the attach status. `test-inject` 20/20 (live manual map of the core into `inject-target.exe` now exercises the stub path; new module lookup / protected module / stub kind checks). **Not verified against live Roblox.**
- **One-click update install hardened.** `apply_update()` waits for this process to exit, copies the SHA-256 verified `caesium.exe` over the running executable with up to 25 retries (2 s apart) and restarts it; delays use `ping` instead of `timeout`, which fails under a windowless `cmd`. Settings and scripts are not touched (they live in `%APPDATA%\Caesium`).
- **`--render` never attaches to a live game.** `App::set_render_mode(true)` disables wait/auto-attach during offscreen frame capture, so regenerating renders cannot inject into a running Roblox.
- **Renders regenerated** with the 0.46.0 build.

## 0.45.0 - 2026-12-19

- **Go to matching bracket (`Ctrl+B`).** New `src/common/brackets.*`: `brackets::match(text, cursor)` finds the `()`, `[]` or `{}` partner of the bracket at or directly before the cursor, in both directions, tracking nesting across all three kinds. Lua strings (`'...'`, `"..."`, `[[...]]`, `[=[...]=]`) and comments (`-- line`, `--[[...]]`, `--[=[...]=]`) are skipped so a quoted bracket never closes a real one; unbalanced, mismatched and non-code brackets fail with an English message shown as a toast. Wired to the editor context menu, the command palette (`go to matching bracket`), the F1 shortcuts sheet and the raw key chord so the editor cannot swallow it. `test-common` adds three cases (nesting and both directions, strings/comments/escapes, unmatched and mismatched input).
- **Renders.** No layout change; the headless `--render` pass was run to a temp folder to confirm all 186 frames still capture without failures, so `docs/renders` is unchanged.

## 0.44.0 - 2026-12-19

- **Injector Hyperion guard chain.** Auto mode tries `LoadLibraryW` (unload retry) → manual map → manual map with watcher threads suspended (`CAESIUM_INJECT_MODE=manual-suspend` selects the last; `hyperion_guard.*`). Post-map check 180 ms after `DllMain` with `VirtualQueryEx`: a mapped image marked `NO_ACCESS`/`PAGE_GUARD` (Hyperion page guard) fails with a clear error and is retryable. Bounded memory scan (images, private executable, no-access, guard pages) for diagnostics; watcher thread suspend/resume by module name (`RobloxPlayerBeta.dll/.exe`/Hyperion). Import resolution now also tries the full path of the local module and `System32\<module>` when the target refuses a bare `LoadLibraryW` (seen with `bcrypt.dll` on the live client). `test-inject` 19/19; `docs/AC_RESEARCH.md` new (sources and next steps). Not verified against live Roblox.
- **UI redesign.** Deep ink palette with three surface steps and electric mint accent, 58 px topbar with accent glass wash, 284 px rail, 3x3 tool tile grid with vector icons and lit toggles, `problems` chip in the console header, clipped session card text. Single version pill. 186 renders regenerated.
- **Renders regenerated** with the 0.44.0 build.

## 0.43.0 - 2026-12-19

- **Auto-update fixed.** The updater checked once at launch and then reused a 6-hour cache; with no periodic or focus re-check a release published while 0.40.0 stayed open was never seen. `UpdateService` now gets a background check every 10 minutes and a throttled re-check (at most once a minute) when the window regains focus (`src/common/update_schedule.hpp`, test in `test-portable`); the cache TTL equals the check interval. A failed check keeps the update chip visible (`update error`) so `check now` is reachable, and the cache parser tolerates a missing `checked_at`.
- **Renders regenerated** with the 0.43.0 build.

## 0.42.0 - 2026-12-19

- **Manual-mapping x64 injector.** When the client accepts the DLL and unloads it at once (Hyperion), `inject()` switches to a manual mapper (`src/inject/pe_map.*`, `src/inject/manual_map.*`): PE32+ validation with bounds checks, in-memory layout, DIR64 relocations, imports resolved inside the target (by name and ordinal), TLS callbacks, section protections and `DllMain(base, 1, 0)` through a RIP-relative stub, with hard caps and fail-closed errors. `CAESIUM_INJECT_MODE=manual|loadlibrary|auto` selects the policy. Live end-to-end test manual-maps the real core into `inject-target.exe`, connects the pipe and runs `print(...)`; `test-inject` is 14/14. Not verified against real Roblox.
- **Sandbox globals and honest sUNC probe.** New `http::post` (WinHTTP POST with retries) backs `HttpPost`, `HttpPostAsync`, `game:HttpPost`, `game:HttpPostAsync` and `request{Method="POST"}`; the `rconsole*` family is registered (windowless, `rconsoleinput` returns ""); `__caesium_sunc_report()` writes `%APPDATA%\Caesium\sunc_report.txt` and diagnostics carry `runtime.sunc` (`81 of 81 documented names callable in the sandbox; official test must run in Roblox`). Player-mode seeding of `game.PlaceId/GameId` and `Players.LocalPlayer` from the memory read is in place.
- **UI.** Window opacity setting (55-100 %, `WS_EX_LAYERED`), command palette quick actions (settings, shortcuts, RGB, simple mode, Script Hub, Environment, check updates, close other/all tabs) and a tab right-click menu (close, close other tabs, close all tabs).
- **Renders regenerated** with the 0.42.0 build.

## 0.41.0 - 2026-12-19

- **The player bridge reads Roblox memory with the live offsets.** New `player_memory` resolves `module_base + FakeDataModel.Pointer -> FakeDataModel -> RealDataModel -> DataModel`, walks the DataModel children to `Players`, reads `Player.LocalPlayer` and its name (`PlaceId`, `GameId`, `DataModel`, `Players`, `LocalPlayer`, `children_scanned`), validates every pointer and fails closed (`not in a game yet`, `still joining`). `parse_offsets_document` no longer drops large offsets (FakeDataModel.Pointer is an RVA). Diagnostics now refresh the player read every 5 s while in Player mode. Covered by a new `test-common` fixture with a fake memory image and the real live offsets (44/44).
- **Injector retries the unload race.** `inject()` retries the full `LoadLibraryW` up to 3 times (250 ms apart) when the client unloads the DLL right after accepting it; access denied or missing DLL are not retried. `docs/ATTACH_RESEARCH.md` records why plain `LoadLibraryW` does not survive Hyperion and what a manual mapper still needs.
- **UI polish and F1 shortcuts sheet.** Glass accent wash and top highlight on the topbar and session card, active script glow, an animated spinner (static with reduce motion) while waiting for a game/core, a `?` chip in the topbar (also at 390 px) and a shortcuts sheet (F1, the `?` chip or Settings > tools, Esc closes) listing every real key binding; `docs/FEATURES.md` compares caesium with Potassium, Wave, Solara, Delta and Swift and lists the open gaps; `-shortcuts` captures added.
- **Renders regenerated** with the 0.41.0 build (186 frames, including the shortcuts sheet).

## 0.40.0 - 2026-12-19

- **Build offsets are used, not just fetched.** `offsets::select_player_fields` picks the nine instance fields the player bridge reads (`DataModel.PlaceId`, `DataModel.GameId`, `Player.LocalPlayer`, `Instance.ChildrenStart/ChildrenEnd/Parent/Name`, `Workspace.CurrentCamera`, `FakeDataModel.RealDataModel`) out of the live offsets table (real values today: PlaceId 424, GameId 416, LocalPlayer 280, ChildrenStart 112, ChildrenEnd 8, Parent 96, Name 0, CurrentCamera 1232, RealDataModel 504). A table missing any of them is refused with `offsets for version-<hash> are incomplete (missing ...) - not attaching`; `runtime.offsets_table` lists count, used fields and their offsets, and RUN reports how many build offsets were loaded.
- **Offsets state in the status bar.** The UI asks the core for diagnostics every 5 s while attached and shows the offsets line (`offsets: version-<hash> from rbxoffsets (1520)`) in the status strip, amber when the build has no offsets / is incomplete / unknown (compact bar shows `no offsets`).
- **Tests.** Two new `test-common` cases (real captured fields fixture, fail-closed on missing/non-numeric fields, `ensure` returns the table from fetch and cache).

## 0.39.0 - 2026-12-19

- **Real in-game detection for every launcher.** The Roblox client's command line is only the exe path (no switches), which the old check read as a home launch, and Fishstrap/Bloxstrap/installer logs in the same folder could win as the newest log and flip the state to home/unknown. A bare launch is no longer home; only player logs count (`_player_` in the name); `Client:Disconnect` / `Replicator destroyed` during a teleport no longer return to home. Live proof on the PC: `caesium.exe --probe-state` prints `log=InGame stage=Ready game_loaded=1 ... home=0 in_game_log=1 boot=fishstrap`.
- **Offsets always match the live Roblox build.** New `offset_feed` reads the installed `Versionsersion-<hash>` folder, asks rbxoffsets.com (`/api/v1/windows/version`, `/api/v1/windows/offsets/version-<hash>/json`) with exopanda.com fallback, caches per version in `%APPDATA%\Caesium\offsets\` with a SHA-256 of the payload and a 24 h freshness, and refuses to attach when no offsets are published for that build (`... not available yet - not attaching`). Live today: `version-c1f9d027352b4852` -> 1520 offsets, `version-43c2aca1168645f1` -> 1503.
- **Renders regenerated** with the 0.39.0 build.

## 0.38.0 - 2026-12-19

- **One name, one logo.** The inner topbar no longer repeats the logo tile and the big `CAESIUM` wordmark: the Windows title bar already shows the icon and "Caesium". The topbar now starts with a small version pill (`v0.38.0`) with a soft glass sheen; target picker, attach, Simple/Advanced, RGB, settings and the update chip stay on the right.
- **Renders regenerated** with the 0.38.0 build.

## 0.37.0 - 2026-12-19

- **Game-aware status bar (`src/ui/look.cpp`).** Disconnected no longer always reads `F5 runs in the sandbox`: with a loaded game the bar says `game detected - press attach`, and during the attach handshake it shows the amber wait line (`attaching ...` or `attaching · waiting for core Ns`). The sandbox hint remains only when no game is loaded.
- **Renders.** All `docs/renders` frames regenerated with the 0.37.0 build; the pill now reads `v0.37.0` (0.36.0 frames were built before the bump and still showed `v0.35.0`).
- **Installer audit.** `scripts/make-installer.ps1`, `scripts/installer/install.cmd`, `run.vbs`, `uninstall.cmd` are pure ASCII English (shortcut `Caesium`, uninstall entry `Caesium`, messages in English).
- **Not verified here:** live Roblox attach and the official sUNC test still need Roblox on the PC.

# Changelog

## 0.53.1 - 2026-12-20

- **Boot trace for the mapped core.** `dllmain.cpp` writes `%TEMP%\caesium-<pid>-boot.log` with kernel32 only (attach, CreateThread result and error, thread entry, CaesiumStart result, exception code). When the pipe never opens on a CI runner, the test prints the core log and this boot trace.
- **ProcessPrng is never a fail-closed stub.** When `bcryptprimitives.dll!ProcessPrng` (the OS random source VCRUNTIME/MSVCP use for the security cookie and std::thread state) cannot be resolved from the mapped module, it forwards to the real `advapi32.dll!SystemFunction036` (RtlGenRandom) mapped in the target instead. A fail-closed stub there stopped the core worker thread before it opened its pipe on Windows Server 2025.
- Tests: `test-inject` 22/22 local, `ctest` 4/4.

## 0.36.0 - 2026-12-19

- **Workspace redesign (`src/ui/look.cpp`).** The window is rebuilt from one place: a thin topbar (mark, tracked wordmark, version pill, target picker, attach/sandbox, Simple/Advanced segmented switch, RGB chip, settings gear, minimise, update pill only when newer); an advanced script rail with a live status card (pulsing dot for attached, amber while waiting for the core, live countdown), script search, tab rows with accent bar and dirty dot, workspace scripts with the full right-click menu (Open, Run now, Queue, Save, Rename, Duplicate, Delete), a two-column tools grid and output filter chips; editor tabs with accent underline and ghost open/save icons; a clean output console with line/warn/error chips, follow/save/clear header controls and a log well with per-level colour dots; a status strip with attach dot, result, cursor, encoding, bookmarks, queue and version.
- **Real icons, hover motion, reduction.** All icons are vector-drawn (no glyph fonts). Hover steps ease over 160 ms (skipped with reduce motion); the Simple/Advanced thumb slides over 180 ms; the RGB chip switches the animated accent on and off and recolours the whole frame (two captures at 0 ms and 4500 ms differ). The carbon palette was retuned (`#0A0E13` well, `#2EE6C8` accent) with brighter editor line numbers.
- **Renders.** All `docs/renders` frames regenerated at six sizes; 1920/1440/390 checked for base, advanced, settings, rgb, attach-wait and attach-timeout.
- **Not verified here:** attach against a live Roblox session and the official sUNC test still need Roblox on this PC.

## 0.35.0 - 2026-12-19

- **Attach/connection feedback that never goes silent (0.35.0).** A strip under the header now shows the live attach handshake while the core pipe is being retried (`waiting for core pipe · 12 s of 45 s`, amber) and the final red state at the timeout (`core pipe timeout for pid 7040`). Toasts mark the real transitions: `attached to pid N`, `attach failed: <hint>`, `core did not open its pipe in 45 s; press attach again or use sandbox`, `disconnected`. The strip clears on attach, disconnect and every preview.
- **Renders (0.35.0).** `caesium.exe --render docs/renders` adds `-attach-wait` and `-attach-timeout` at all six sizes (1920x1080, 1440x900, 1366x768, 1280x720, 1024x768, 390x844).
- **Still to verify on a real Roblox session:** the injector path against a live Roblox Player on this PC was not run here; the handshake changes from 0.34.0 (pipe DACL, inject verify, 45 s retry) stay covered by `test-inject` and `test-common`.

## 0.34.0 - 2026-12-18

- **Attach handshake: pipe ACL for AppContainer hosts.** `common/pipe.cpp` creates the core pipe with an explicit DACL (`D:(A;;GA;;;WD)(A;;GA;;;AC)`): full access for Everyone and ALL APPLICATION PACKAGES. The default DACL gives Everyone read only, so a client inside Roblox Store/MSIX (AppContainer) or at a different integrity level got ERROR_ACCESS_DENIED with GENERIC_WRITE and the workspace stopped at `could not reach the core pipe`. The server now builds the descriptor with `ConvertStringSecurityDescriptorToSecurityDescriptorW` and frees it after `CreateNamedPipeW` (`advapi32` linked in `caesium-common`).
- **Engine opens the pipe before the slow bridge scan.** `core/engine.cpp` no longer calls `PlayerBridge::initialize` before `Engine::run()`; the bridge comes up lazily on the first execute (`ensure_bridge`) and reports `player bridge unavailable: <reason>` in the result if it fails. Player mode is detected from `RobloxPlayerBeta.dll`, `RobloxPlayer.dll`, `RobloxApp.dll` or a host path under `\Roblox\Versions\` / `\WindowsApps\...roblox`, so a renamed client module no longer drops the game process into Sandbox mode.
- **Inject verifies the module really stayed loaded.** `inject/inject.cpp` re-checks the module list right after `LoadLibraryW` returns; a module that the game unloads (or that was already resident so DllMain did not run) now reports `the DLL was accepted then unloaded immediately (refused by the game)` instead of leaving the UI to time out.
- **Attach reuses a loaded core and keeps retrying the pipe.** `ui/app.cpp`: if `caesium-core.dll` is already in the target, attach skips the inject and connects to the existing core. After a successful inject the workspace waits 15 s for the pipe and then keeps trying in the background for 45 s (400 ms steps) while the sidebar shows `waiting for core · Ns`; errors include the Windows error hint (`access denied: the game runs at a higher integrity level or in a container`, `the core has not opened its pipe yet`, ...).
- **Settings gear with every setting.** New gear button in the header (visible in Simple and Advanced) opens a Settings modal: themes, reduce motion, simple/advanced, font size, format on save, autosave, auto-execute, output filters, session (attach / sandbox / wait game / disconnect), tools (Script Hub, Environment, Presets, History, Stats, Updates, export/import settings) and the shortcut list. Rows wrap at narrow widths (390 px capture added: `-settings`).
- **Script rail: search box and full right-click menu.** The Advanced sidebar has a `search scripts` filter, and workspace scripts now offer open, run now, queue for run, save, duplicate, delete (click twice to confirm) and rename.
- **Look and feel.** Deeper house palette (`carbon`: ink `#0B0F14`, lifted hover/accent steps, brighter accent `#2EE6C8`), version shown as a pill in the header, sidebar divider and wider rail.
- **Tests.** `test-common` 37/37, `test-core-e2e` 1/1, `test-inject` 7/7 (real injection into `inject-target.exe` and pipe connect through the new DACL), `test-portable` 25/25. Renders regenerated at 1920/1440/390 and viewed.

## 0.33.0 - 2026-12-18

- **Resumable, retrying downloads.** `common/http.cpp`: `http::get` retries transient failures (transport error, 429, 5xx) up to 3 times. `http::download` keeps a `.part` file next to the target and retries up to 4 times: it sends `Range: bytes=<have>-`, appends a 206, restarts on a 200 that ignores Range and accepts a 416 when the part is already the whole file. A 403/404 is returned at once. The SHA-256 check against `SHA256SUMS.txt` still decides if the file is good. Proved by `tests/test_common.cpp` `http_download_retries_resumes_and_verifies` against a local HTTP server (503 twice then 200, 206 resume, 200 ignoring Range, 416, 404 with no retry).
- **Update check fallback without the API.** When `api.github.com` fails (rate limit, outage), `UpdateService::check_worker` fetches `https://github.com/ezurinho/caesium/releases/latest`, which redirects to the tag page; `update_feed::parse_latest_page` reads the tag and the page description and builds the `caesium.exe` and `SHA256SUMS.txt` download URLs from the tag.
- **Script hub filter and saved-list exchange.** A client-side filter box (title, game, source), source buttons (all / RoScripts / ScriptBlox), `export list` writes `workspace/hub-saved.json`, and `import list` merges it back without duplicates (`hub::matches`, `filter_entries`, `to_json`, `import_json`). The footer shows `3 of 6 scripts shown · filter: blade`.
- **Environment panel sUNC line.** `common/sunc.cpp` holds the 81 documented names from docs.sunc.io; the panel shows `sUNC: N of 81 documented names present · official test must run in Roblox (r.sunc.io); not run here`. `docs/SUNC.md` lists the reference names and repeats that the official test was not run here.
- **Hub and Environment windows fit small screens.** Both are centered and clamped to the viewport (checked at 390x844).
- **Tests.** test-common 37, test-portable 25, test-inject 7, test-core-e2e 1, all 0 failed. `caesium.exe --render docs/renders` 0 failures, including the new `-hub` and `-environment` captures at six sizes.

## 0.32.0 - 2026-12-18

- **Loaded-game detection from the Roblox client log.** `src/inject/inject.cpp`: `parse_log_state` reads the last DataModel / returnToLuaApp / disconnect line; `read_roblox_log_state` scans the newest Roblox, Bloxstrap and Fishstrap log. A loaded place now counts as in game even when the window title stays "Roblox" or is a custom Fishstrap title. `looks_like_home_launch` also treats `launchmode:app` as home unless a deeplink/placeId/gameinfo is present.
- **Environment panel.** `SandboxRuntime::describe` probes the live global table; `api` lists what scripts can really call and `missing` lists the gaps. The sidebar `env` button opens the Environment window with ok/missing rows.
- **Script hub.** `common/scripthub.cpp` parses RoScripts (trending/search/detail loadstring) and ScriptBlox (search, inline loadstring); the sidebar `hub` button opens the hub window with Search, Trending, Keyless only, Run, View code and Save; unverified scripts need a second click.
- **Workspace rename and run now.** Right click a workspace script: `rename...` (validated, renames the file and updates open tabs) and `run now`.
- **docs/SUNC.md** lists the probed functions and gaps honestly; the official in-game sUNC test was not run here.
- **Update check verified** with `scripts/verify-update.py` against the live v0.31.0 release (assets, checksum, newer compare).

## 0.31.0 - 2026-12-18

- **Scripts run at executor identity 7.** `src/core/sandbox_runtime.hpp`: the sandbox default identity is now 7 (the level real executors give scripts), so `HttpGet` and `request` work without calling `setidentity(7)` first; `setidentity(2)` still drops to the game level and makes them refuse.
- **`game:HttpGet` and the common executor globals.** `src/core/sandbox_runtime.cpp` bootstrap: the DataModel now has `game:HttpGet`, `game:HttpGetAsync` and `game.HttpGet` (they call the same HTTP helper), plus the `syn` table (`syn.request`, `syn.protect_gui`, `syn.unprotect_gui`, `syn.get_thread_identity`, `syn.set_thread_identity`, `syn.is_sirius`, `syn.context`), `http_request` and `http_get`. Scripts that call `game:HttpGet(url)` no longer fail with "attempt to call missing method 'HttpGet' of table 'game'".
- **Attach with loaded games through bootstrappers.** `src/inject/inject.hpp` / `inject.cpp`: `looks_like_home_launch` now recognises the join forms used by Bloxstrap, Fishstrap and Rbxstrap (`roblox-player:1+launchmode:play+gameinfo:...`, `+placelaunchid`); a loaded game window title (experience name) clears the home flag, so a place open from a bootstrapper is never read as the home screen. New `bootstrapper_kind(path)` tags each target `roblox`, `bloxstrap`, `fishstrap`, `rbxstrap` or `voidstrap`.
- **Four new themes.** `src/ui/theme.cpp`: Catppuccin Mocha, Tokyo Night, Gruvbox and Sakura Drift next to the existing carbon/midnight/rgb/light skins, with their own editor palettes.
- **Tests.** `tests/test_inject.cpp`: `bootstrappers_and_loaded_game_detection` (bootstrapper paths and tags, bootstrapper join command lines, loaded window beats home). `tests/test_core_e2e.cpp`: the protocol test now asserts the default identity 7, `game:HttpGet`, `game.HttpGet`, `syn.request`, `http_request` and that a bad URL returns an error instead of crashing. test-inject 6/6, test-common 35, test-portable 22, test-core-e2e 1, all 0 failed; `caesium.exe --render docs/renders` 0 failures.
- **Still not done (honest):** `PlayerBridge::execute` is still not wired into a live Roblox client, so the sandbox and the sUNC helpers run in-process and the official sUNC test script was not run inside Roblox. The Script Hub, saved-script folders and the Environment panel are not in this build; the injector is still the user-mode LoadLibrary path and no claim of being undetected is made.

## 0.30.0 - 2026-12-18

- **Wait for game toggle.** The session card now has a `wait game` button next to `sandbox`: while armed (60 s) the 2 s target poll looks for a loaded copy and attaches on its own as soon as a place finishes loading. The card shows `waiting for the game · 42s left`; `stop wait` cancels and the wait expires with `no game appeared in 60 s`.
- **One attach stage helper.** `inject::attach_stage()` in `src/inject/inject.hpp` / `inject.cpp` classifies the target list as NoProcess, HomeOnly, SecondaryOnly, AccessDenied or Ready; `attach_roblox()` uses it instead of repeating the scan, so the hint and the wait agree.
- **Longer attach retry.** `attach_roblox()` retries up to five times with a growing pause (`inject::retry_delay_ms`: 350, 700, 1200, 1800 ms) and re-scans between tries, for a client that is still loading a place.
- **Tests.** `tests/test_inject.cpp`: `attach_stage_wait_and_retry_policy` covers every stage, the backoff and the wait clamp and line. test-inject 5/5, test-common 35, test-portable 22, test-core-e2e 1.

## 0.29.0 — 2026-12-18

- **Loaded-game detection from the window title.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` now records the caption of each player's best top-level window (`window_title`, `game_window` via `looks_like_game_title`). The home screen window is titled `Roblox`; a loaded place shows the experience name (for example `Blox Fruits`), so a player whose command line could not be read still counts as in a game. `pick_target()` and `home_only_targets()` use it: a copy with a place-name window beats a home-screen copy even when its command line is unreadable.
- **Helper copies filtered out.** `is_secondary_launch()` spots crash-handler / elevated helper copies whose kernel command line starts with `\??\` (the same filter Roblox alt managers use). `pick_target()` skips them; when only helper or tray copies exist, Attach says `only Roblox helper copies are running - open the game to attach` instead of claiming Roblox is not running.
- **Picker shows the place name.** Each row in the process picker adds the window title (cut to 22 bytes on a UTF-8 boundary) and a `secondary` tag, so two copies are told apart by the place they run.
- **Tests.** `tests/test_inject.cpp`: `attach_robustness_ranks_windows_and_picks_the_game_copy` adds the secondary-launch rule, the window-title rule and the pick order across a place-name home copy and a secondary copy.
- Not verified with Roblox running a place on this PC: the new rules are tested with synthetic targets.

## 0.28.0 — 2026-12-18

- **Attach picks the real game copy.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` now records each player's top-level window (`window_rank`: visible, unowned, not a tool window; captioned beats uncaptioned, then area; minimised still counts), its creation time and whether the command line carries `--launch-to-tray`. Roblox leaves windowless tray copies behind, so the first process in the list was not always the one the user is playing. `pick_target()` ranks copies: a game with a window, then a game, then a windowed copy; tray copies are never picked, access-denied copies are skipped, ties go to the newest process then the largest window. The picker labels copies `tray` or `no window`.
- **Retry with backoff.** `attach_roblox()` retries a transient inject failure up to 3 times (350 ms apart, re-scanning targets between tries) and stops at once on a final error (access denied, missing DLL, core already loaded). `is_retryable_inject_error()` decides.
- **Reason in the target card.** The sidebar card shows the last attach outcome (`retrying attach (1/3): ...`, `inject failed: ...`, access denied with the pid) instead of a generic line.
- **Tests.** `tests/test_inject.cpp` adds `attach_robustness_ranks_windows_and_picks_the_game_copy` (tray command line, window ranking, pick order across tray/home/game/denied copies, retry rule); `test-inject` 4 tests, 0 failed. `test-common` 35, `test-portable` 22, `test-core-e2e` 1, all 0 failed. `caesium.exe --render` 0 failures; renders at 1920/1440/390 viewed.
- Not verified on a live game session: the window scan and retry were tested with synthetic targets, not with Roblox running a place on this PC.

## 0.27.0 — 2026-12-18

- **The RGB theme really cycles now.** `src/ui/app.cpp`: every custom-drawn widget read the static base theme, so only the ImGui style colours changed. The app now keeps `active_theme_` (the base theme, or the rgb theme with the current hue) and draws the whole workspace from it: header, tabs, buttons, focus, scrollbars, selection, borders and the editor's identifier colours. The hue moves through the full circle every 9 seconds.
- **Reduce motion.** Appearance has a `reduce motion` checkbox (saved in `settings.json` as `reduce_motion`, exported and imported with the settings snapshot); when on, the RGB hue holds at the base blue. The Windows "show animations" check was replaced by this explicit setting so the cycle works on every machine.
- **Hue helper and tests.** `cae::rgb_hue_at(ms, period)` in `src/common/color.cpp` wraps at the period; `tests/test_common.cpp` checks the wrap, negative times and a bad period, and the `reduce_motion` round trip (older exports still import).
- **Render proof.** `caesium.exe --render` captures `-rgb` and `-rgb2` (half a period later, pinned with `CAESIUM_RGB_AT_MS`); the 1920x1080 pair shows the accent at hue 270 and 180.
- Build and tests: `test-common` 35, `test-portable` 22, `test-core-e2e` 1 test, `test-inject` 3 tests, all 0 failed; `caesium.exe --render` 0 failures.

## 0.26.0 — 2026-12-18

- **Roblox detection works live and covers the new desktop app.** `src/ui/app.cpp`: `poll_targets()` now runs every frame (throttled to 2 s), so a player opened after the workspace appears in the picker instead of the one-time startup scan leaving it hidden. Verified on the live PC: with Roblox open on its home screen the picker shows the process and the sidebar reads `Roblox is open at the home screen`.
- **Home screen vs in a game.** `src/inject/inject.cpp` / `inject.hpp`: `roblox_kind(name, path)` classifies `player` (RobloxPlayerBeta.exe, RobloxPlayer.exe, anything under the Roblox Versions folder), `store` (Windows10Universal.exe, Roblox.exe, Roblox exes under WindowsApps) and `none` (Studio, crash handler, installers). `looks_like_home_launch(command_line)` reads the player command line through `NtQueryInformationProcess(ProcessCommandLineInformation)`: the new desktop app starts RobloxPlayerBeta.exe with no arguments on its home screen, while joining an experience passes `-j`, `-t`, `--play` or a `roblox://` deeplink.
- **Clear messages.** With only the home screen or the Store shell open, Attach says `Roblox is open at the home screen - join a game to attach` and does not inject into a process with no game loaded. With no Roblox process at all the old `Roblox Player is not running - open RobloxPlayerBeta.exe first` stays. Access-denied targets still list their reason.
- **Tests.** `tests/test_inject.cpp` adds `roblox_kind_classifies_player_store_and_home_launch` (player/store/none names and paths, home vs join command lines, the home-screen hint); `test-inject` 3 tests, 0 failed. `test-common` 35, `test-portable` 22, `test-core-e2e` 1 test, all 0 failed. `caesium.exe --render` 0 failures; renders regenerated at 1920/1440/390 and the home-screen state is visible in them.
- Still not done: Player execution (`PlayerBridge::execute` returns "not implemented", signatures ship empty), the three sUNC stubs (`getnamecallmethod`, `debug.getstack`, `getscriptfromthread`), and the PEB-unlink stealth step. See `docs/VERSUS-POTASSIUM.md`.

## 0.25.0 — 2026-12-17

- **Roblox Player detection fixed and explained.** `src/inject/inject.cpp` / `inject.hpp`: `find_roblox()` matches `RobloxPlayerBeta.exe` and `RobloxPlayer.exe` (case-insensitive). A player process that matches by name but cannot be read (for example `ERROR_ACCESS_DENIED` on an elevated client) is still listed with `access denied` in the picker instead of vanishing. The empty picker and the sidebar read `Roblox Player is not running - open RobloxPlayerBeta.exe first`; `OpenProcess` failures report `access denied ... run Caesium as administrator`. New checks in `tests/test_inject.cpp` cover both names, install paths and the hint.
- **New Caesium mark and icon.** `scripts/make-icon.py` draws the mark (dark tile, teal open ring, amber core) into `assets/caesium.ico` (7 frames, 16 to 256 px) and `assets/caesium.png`. `src/ui/caesium.rc` embeds the icon in `caesium.exe`; the window class loads the same resource for the title bar, taskbar and Alt-Tab, and the Start Menu shortcut already points at the exe icon.
- **Workspace redesign.** `src/ui/theme.cpp`: the default `carbon` theme is an ink-dark palette with a teal accent matched to the icon (syntax colours retuned). `draw_chrome` draws the logo mark, a header rule with an accent segment and the tab strip gets the same accent underline.
- **Simple / Advanced mode.** A visible segmented switch in the header (compact button on narrow windows). Simple (default) shows editor, run controls, console and status bar; Advanced adds the sidebar with session, scripts, output filters and tools. The choice is saved as `mode` in `settings.json` and restored on launch.
- **Update chip rule.** The header chip only appears when a newer release exists (`Available`, `Downloading`, `Ready`); idle, checking, up to date and failed checks stay hidden. The version in the status bar opens the updates panel for a manual check, and the sidebar has an `updates` button in Advanced mode.
- **Render colour fix.** `src/ui/main.cpp`: `--render` converts the R8G8B8A8 frame to BGRA when WIC picks that format for PNG, so saved renders no longer have red and blue exchanged. A new `-advanced` capture shows the Advanced layout at every size.
- **Comparison doc.** `docs/VERSUS-POTASSIUM.md` compares Caesium with Potassium from published figures and lists the gaps in attack order.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, `test-inject` 2 tests, all 0 failed; `caesium.exe --render` 0 failures.

## 0.24.0 — 2026-12-17

- **Decompiler: for-loop headers.** `src/core/luau_decompile.cpp`: a numeric `for` now reads `for i = start, limit[, step] do` from the Luau layout (limit A, step A+1, index A+2) with the debug local name as the loop variable; before it printed the step register as the name and the registers in the wrong order (`for 1 = a1, 1, 1 do`). A generic `for` now lists its debug-named variables and unquotes the iterator, so `for k, v in pairs(t) do` comes out instead of `for "pairs", a1, r4 in "pairs" do`.
- **sUNC: `getgenv()` sees the executor helpers.** `src/core/sandbox_runtime.cpp`: the shared `getgenv()` table now has an `__index` fallback to the global environment (writes stay in the shared table and survive across chunks), so `getgenv().cloneref`, `getgenv().writefile`, `getgenv().getgc`, `getgenv().hookfunction` and the rest resolve as sUNC scripts expect. Before, the five sandbox helpers `cloneref`, `compareinstances`, `getinstances`, `isreadonly` and `setreadonly` were `nil` through `getgenv()`.
- `tests/test_core_e2e.cpp`: new checks for the numeric `for` header (plain and with step), the generic `for` header and `getgenv()` helper lookups.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.23.0 — 2026-12-17

- **Decompiler: if/else blocks and `while` loops.** `src/core/luau_decompile.cpp`: every structured block now closes with its own `end` (before, an `if` and a `for` printed none); a then-body that ends in a forward `JUMP` past the block's end now prints `else` and the else body until the jump target; a comparison jump (`JUMPIFLE`/`JUMPIFLT`/...) whose body ends in a backward jump to the same pc now decompiles as `while ... do ... end` instead of `if ... then`.
- `tests/test_core_e2e.cpp`: a new script block decompiles an if/else function, an if-only function and a while loop and checks the output contains `if`/`else`/`end`, `if`/`end` without `else`, and `while`/`do`/`end`.
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.22.0 — 2026-12-17

- **Live sUNC connections**: `getconnections(signal)` now returns the real listener list of a sandbox signal (`Changed`, `ChildAdded`, `GetPropertyChangedSignal(name)`, `BindableEvent.Event`, ...) instead of an empty table. Every connection is an sUNC connection object: `Function`, `Enabled`, `Disable()`, `Enable()`, `Disconnect()` and `Connected`; the list is the signal's own live listener list, so `Disable` mutes the handler, `Enable` brings it back and `Disconnect` removes the entry from the next `getconnections` answer.
- `firesignal(signal, ...)` calls the connected handlers directly (through the connection objects) and skips muted ones; `replicatesignal` shares that path. A plain `{ Function = fn, Enabled = bool }` record is wrapped so every answer has the same shape.
- `tests/test_core_e2e.cpp`: new script block on a real `Changed` signal — connect, list `getconnections` (1 function, enabled), `Disable` while the name changes (handler stays silent), `Enable` (Name fires), `firesignal` (custom argument reaches the handler), `Disconnect` (`getconnections` drops to 0).
- Build and tests: `test-core-e2e` 1 test / 0 checks failed; `test-common` 35, `test-portable` 22, all 0 failed.

## 0.21.1 — 2026-12-17

- **hookfunction stays stable across chunks and collections**: the helper now anchors every hooked closure (target, installed hook, pristine original and every returned handle) in the Lua registry, a GC root, so a later chunk can keep calling the hooked function after `collectgarbage("collect")`, `restorefunction` restores the pristine original, and a second hook on a new function works.
- **clone proto owns its memory**: `cloneProto` deep-copies code, constants, line info, abslineinfo, locals, upvalues and typeinfo, and never copies the original's JIT/feedback/lazy pointers; the original `clonefunction` handle and a collector no longer free the same arrays twice (fixes the crash after hooking).
- `cloneClosure` grows the stack size before `become` only when the donor proto needs more, never shrinking it.
- `__caesium_sunc.collectgarbage_raw` and `__caesium_sunc.hookanchors_raw` expose a full GC and the live anchor count to tests and scripts (the sandbox hides `collectgarbage`).
- `tests/test_core_e2e.cpp`: real multi-chunk hook test — hook, collect twice, call from a new chunk, restore, collect, hook a second function.

## 0.21.0 — 2026-12-17

- **sUNC Luau layer wired into the sandbox**: `sunc_lib.cpp` (97 helpers: hookfunction / restorefunction / clonefunction / hookmetamethod / isexecutorclosure / getfunctionhash, `debug.*` constants, protos, upvalues, stack, getgc / filtergc / getreg, getconnections / firesignal, cloneref / compareinstances / gethui, Drawing, WebSocket, base64, lz4, request, UNC aliases) is registered by `register_helpers` (`sunc_bind.cpp`) before the sandbox bootstrap and loaded after it, with the raw C helpers exposed in `__caesium_sunc`.
- **Luau decompiler and disassembler wired**: `decompile(fn | bytecode)` and `disassemble(fn | bytecode)` return Luau source / a readable listing for a live function prototype (`luau_decompile.cpp` + `luau_native.cpp`, VM internals through `luau_internals.hpp`).
- **hookfunction model fixed**: `hookfunction(target, hook)` returns a clone of the original that still runs the original body; `restorefunction(target)` puts the original code back.
- `tests/test_core_e2e.cpp` covers the sUNC names (hook, hash, base64, bytecode, loadstring, rawmetatable, install) and the decompiler on a live function; `ctest -C Release` 4/4 pass. Renders refreshed at 1920x1080, 1440x900 and 390x844.

## 0.20.0 — 2026-12-17

- **Visible update chip** verified on the top bar (`.update_label`, drawn outside every menu): it reads `updates`, `checking`, `up to date`, `update x.y.z`, `downloading`, `install` or `update error`; its tooltip carries the first release-note line; a click opens the update modal (`check now`, `download`, `install and restart`, `releases`).
- Rebuilt Release (`build\bin\Release`), `ctest -C Release` 4/4 suites pass and `caesium.exe --render` writes 138 frames (0 failures) at 1920x1080, 1440x900 and 390x844.

## 0.19.0 — 2026-12-16

- Add a **Luau formatter**: reindents block keywords (`function`, `if`, `for`, `while`, `do`, `repeat`, `end`, `until`, `else`, `elseif`, `then`) and multiline brackets, trims trailing spaces, preserves line endings and trailing newline, skips strings, comments and long-bracket literals, and leaves single-line `if ... else ...` expressions intact. Selection formats only the complete lines it touches; pure logic lives in `src/common/luau_format.cpp` with portable tests.
- Add **format preview**: palette `format preview...`, editor menu `format preview...` or `Shift+Alt+F` opens a modal with `indent 2` / `indent 4`, a `format on save` toggle, changed-line rows (`line N / - before / + after`), `apply`, `format all`, `format lines` and `close`. Applying records one repeatable `format` history entry.
- Add **format on save**: sidebar toggle `fmt on save · on/off` and palette `format on save on/off`; saving or idle-autosaving a tab formats it first and reports the change. The setting persists as `format_indent` and `format_on_save` in `settings.json`.
- `caesium.exe --render` now writes 138 frames at six sizes including 1440x900 and 390x844, and adds `-format` captures; the 390 layout hides the sidebar and tightens the toolbar, chrome, tab strip and status bar.

## 0.18.0 — 2026-12-16

- Add **replace preview**: the find bar gains a `preview` button (and the palette `replace preview...`) that opens a modal with the exact match count, affected lines, up to four `line N · "before" -> "after"` rows and an honest `no matches · nothing would change` state; `apply all` runs the real replace-all path, records the history entry and closes the modal. Pure logic `replace::preview` in `src/common/replace.cpp` with portable tests.
- Add **run queue history**: every finished workspace queue job is appended newest first with name, ok/failed, wall duration and local clock time, persisted in `queue_history.json` (capped at 30, junk-safe JSON). The sidebar `runs · N` button or palette `run queue history...` opens a modal listing jobs; `retry` re-queues one and starts it when idle, `clear` empties the list. Pure module `src/common/queue_history.cpp` with portable tests.
- `caesium.exe --render` adds `-replacepreview` and `-qhistory` captures at all four sizes (88 frames).

## 0.17.0 — 2026-12-16

- Add **encoding & bom** in the palette and editor scroll menu: a modal shows the detected encoding (`utf-8`, `utf-8 bom`, `utf-16 le/be`, `invalid utf-8`), BOM size, UTF-8 validity, NUL bytes, character count, non-ASCII bytes and line endings (`lf`, `crlf`, `mixed`). Actions `strip bom`, `add utf-8 bom` and `decode utf-16` rewrite the active tab only when eligible, report a lowercase status, refuse invalid UTF-8 or UTF-16 with a reason, and record repeatable `enc_*` history entries. The status bar shows a small badge for BOM/UTF-16/invalid files. Logic in `src/common/encoding.cpp` with portable tests.
- Add **autosave** (`autosave on/off` in the palette, sidebar shows the state): a changed tab that has a file path is written after 1.5 s without edits, clears its dirty flag, logs `autosaved <path>` and reports failures with a toast. Scratch tabs and unchanged files are never written.
- `caesium.exe --render` adds `-encoding` captures at all four sizes (80 frames).

## 0.16.0 — 2026-12-16

- Add case conversion tools (`uppercase`, `lowercase`, `title case`, `sentence case`, `invert case` with `Ctrl+Shift+U`/`Ctrl+Shift+L`/`Ctrl+Shift+I`) and a document statistics panel (lines, words, characters, bytes, longest line), with a one-line changelog on the update chip and `-case`/`-stats` renders.

## 0.15.0 — 2026-12-16

- Add an **edit history** of conversions: every sort, dedupe, trim, line-ending change, final-newline change, comment toggle and replace-all records its label, bytes before and after, delta, duration and local time. The sidebar `history · N` button or `edit history...` in the palette opens the list; each row has `repeat`, which applies the same conversion to the active tab (replace-all keeps its find, replacement and case flag) and records a fresh entry. `clear edit history` empties the list. The last 40 entries persist in `history.json`. Logic in `src/common/transform_history.cpp` with portable tests.
- `caesium.exe --render` adds `-history` captures at all four render sizes (1920x1080, 1366x768, 1280x720, 1024x768); the render pass also exercises `repeat` for real and fails when no fresh entry is recorded.

## 0.14.0 — 2026-12-16

- Add **sort lines by length** in the editor right-click menu and command palette: the lines touched by the selection (or the whole file when nothing is selected) are ordered shortest to longest, stable so equal lengths keep their order. CRLF line endings are measured without the carriage return, the trailing newline stays put and the selection maps onto the sorted block; an already sorted block reports `already sorted by length`. Logic in `src/common/editops.cpp` with portable tests.
- Add **remove duplicate lines** in the editor right-click menu and command palette: the block loses repeated lines while keeping the first occurrence of each line and its order. The toast reports `removed N duplicate line(s)`, a block without duplicates reports `no duplicate lines`, and nothing outside the block or the trailing newline moves. Logic in `src/common/editops.cpp` with portable tests.
- `caesium.exe --render` adds `-linetools` captures at all four render sizes (1920x1080, 1366x768, 1280x720, 1024x768), showing the result of dedupe plus length sort.

## 0.13.0 — 2026-12-16

- Add line bookmarks in the editor: `Ctrl+F2` (also the editor right-click menu and the palette) marks or unmarks the cursor line, `F2` / `Shift+F2` jump to the next and previous bookmark with wrap-around, and `clear bookmarks` drops them. Bookmarked lines are tinted with the theme accent (the RGB skin cycles the tint with its hue), the status bar shows `bm N`, bookmarks persist per tab in `tabs.json` (64 per tab, sorted and deduplicated), and every bookmark of every open tab appears in the palette as `bm tab:line` with a preview of its line. Logic in `src/common/bookmarks.cpp` with portable and Windows tests.
- Add a function outline: `Ctrl+Shift+O` opens the palette on the `fn ` rows listing every function definition in the active tab (`local function`, `function`, dotted paths and `obj:method`, `local f = function`, `M.f = function`; comments and long comments are skipped). Enter jumps to the definition. Logic in `src/common/outline.cpp` with portable and Windows tests.
- Widen the headless render pass to four sizes (1920x1080, 1366x768, 1280x720, 1024x768) and add `-bookmarks` and `-outline` captures. The chrome row and the status bar hint now scale to the window width so nothing overlaps at 1024 wide.

## 0.12.0 — 2026-12-16

- Add saveable workspace presets: the sidebar `presets · N` button and the `workspace presets...` palette row open a dialog that saves the current theme, follow-scroll, console height, font size, autoexec flag and open tab paths under a lowercase name (up to 16 presets), applies one with a click and deletes it. Presets persist in `presets.json`, appear in the palette as `apply preset: <name>`, and `export presets` / `import presets` read and write `workspace/caesium-presets.json` with the same validation as settings. Logic in `src/common/workspace_presets.cpp` with portable and Windows tests.
- Add a workspace run queue: right click a workspace script for `queue for run`, or use `queue workspace scripts` in the palette, to run several scripts one after another in the attached sandbox/core. The status bar shows `queue 2/3 · name`, results advance the queue automatically (a failed job does not stop the rest), and `clear run queue` drops the pending list; a missing, empty or oversized file fails its job with a clear error. Logic in `src/common/runqueue.cpp` with portable and Windows tests.
- `caesium.exe --render` adds `-presets` and `-queue` captures at 1920x1080 and 1366x768.

## 0.11.0 — 2026-12-16

- Add find in all tabs: `Ctrl+Shift+F`, the `find in all tabs` command palette row and a dedicated search panel scan every open tab for the query, show `tab:line:column` with a centred preview of the matching line, and jump to the match on Enter or double click. `Aa` toggles case folding, arrows move the selection, the panel caps at 300 matches and reports `N matches in M tabs`; long lines keep the hit inside the preview. The scan lives in `src/common/search.cpp` with tests on Windows and Linux.
- Add the automated Windows installer: `scripts/make-installer.ps1` stages the built binaries, the runner, the scripts and the installer payload and packs `dist/caesium-<version>-setup.exe` with the IExpress tool bundled in Windows, headless (`/N /Q`). The installer copies the app to `%LOCALAPPDATA%\Caesium`, adds a Start Menu shortcut, registers a per-user uninstall entry and opens the app; `/Q` installs silently with no window or launch, `uninstall.cmd` removes everything, and `-Verify` runs the whole silent install/uninstall against a throwaway folder in CI. `scripts/installer/` holds `install.cmd`, `run.vbs` and `uninstall.cmd`.
- Fix the save-as shortcut collision: `save as...` is now `Ctrl+Alt+S` in the palette and the shortcut map instead of sharing `Ctrl+Shift+S` with attach sandbox.
- `caesium.exe --render` starts each capture from an empty temporary data folder (a leftover `tabs.json` from the previous run changed what the first frame showed) and adds `-search` captures at 1920x1080 and 1366x768.

# Changelog

## 0.10.0 — 2026-12-16

- Add line-ending tools in the editor right-click menu and command palette: `line endings: lf`, `line endings: crlf`, `ensure final newline` and `remove final newline`. Mixed CR/LF/CRLF documents become uniform without doubling characters, idle calls report `already lf` / `already crlf`, and the status bar now shows `lf` or `crlf` for the active tab. Logic in `src/common/editops.cpp` with tests.
- Add a portable core build for Linux and macOS: the pure C++ modules compile with any C++20 compiler (`portable/CMakeLists.txt`), `test-portable` covers them, and the new `portable` CI job runs build + ctest on `ubuntu-latest`. The Win32/DirectX window, Luau core DLL, injector and WinHTTP update client remain Windows-only; see `docs/BUILD.md`.
- Move GitHub release parsing and SHA256SUMS lookup into `src/common/update_feed.cpp`, shared by the updater and tested on every platform. `scripts/verify-update.py` checks the update contract end to end against the published release.

## 0.9.0 — 2026-12-15

- Add line block tools to the editor: `move lines up` (`Alt+Up`), `move lines down` (`Alt+Down`), `indent lines` (`Ctrl+]`) and `outdent lines` (`Ctrl+[`) in the editor right-click menu and the command palette. They act on the lines the selection touches, or on the cursor line when nothing is selected; the move swaps with the neighbouring line, the indent adds or removes one 4-space step (a tab counts as one step on outdent), blank lines are skipped while indenting, the trailing newline and CRLF line endings stay put, and the selection and cursor column follow the edited text. Logic lives in `src/common/editops.cpp` with tests.
- Add sandbox ancestry helpers: `IsAncestorOf(descendant)`, `FindFirstAncestor(name)`, `FindFirstAncestorOfClass(className)` and `FindFirstAncestorWhichIsA(className)`. The core end-to-end test covers all four.

## 0.8.0 — 2026-12-15

- Add line tools to the editor: `sort lines a-z`, `sort lines z-a` and `trim trailing whitespace` in the editor right-click menu and the command palette. They act on the lines the selection touches, or on the whole file when nothing is selected; nothing outside the block moves, the trailing newline stays put, the sort is stable and the selection is mapped onto the new text. Logic lives in `src/common/editops.cpp` with tests.
- Add sandbox instance helpers: `FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `IsDescendantOf`, `ClearAllChildren`, `GetAttributes` and `GetAttributeChangedSignal(name)` (fired on every `SetAttribute`). The core end-to-end test covers all six.

## 0.7.0 — 2026-12-15

- Add auto-execute folder: `%APPDATA%\Caesium\autoexec` runs its `.lua`/`.luau` files in name order when the sandbox attaches, each logged (`autoexec · name`), with a 256 KiB per-file cap, a 32-file cap, a sidebar `autoexec on/off` row and a palette toggle persisted in `settings.json`. Scanning lives in `src/common/autoexec.cpp` with tests.
- Add editor typing helpers: Enter after a block opener indents the new line by 4 spaces; openers `( [ { ' "` insert their closer with the cursor inside; typing a closer or quote already at the cursor skips it; Backspace on an empty pair removes both. Helpers in `src/common/editops.cpp` with tests.
- Add font zoom: `Ctrl+=`, `Ctrl+-` and `Ctrl+0` (plus keypad and palette rows) change the editor font between 12 and 28 px and persist it in `settings.json`.
- Add settings export/import: palette rows write and read `workspace/caesium-settings.json` (theme, follow, console height, font size, autoexec); corrupt or out-of-range files show a clear error and leave live settings untouched. Logic in `src/common/settings_io.cpp` with tests.
- Add a sidebar `workspace · N` list of `.lua`/`.luau` files under `%APPDATA%\Caesium\workspace`; click a row to open it. Lowercase pass over context menus, palette rows and buttons. `caesium.exe --render` refreshes all twenty renders at 1920x1080 and 1366x768.

## 0.6.3 — 2026-12-15

- Add duplicate line: `Ctrl+D`, the editor right-click menu or `Duplicate line` in the palette copies the line under the cursor right below it and keeps the cursor at the same column on the copy. Last line without a trailing newline, empty text and blank lines are handled. Logic in `src/common/editops.cpp` with tests.
- Add toggle comment: `Ctrl+/` (and the right-click menu / `Toggle comment` in the palette) adds `-- ` after the indentation of every line touched by the selection, or removes it when every non-blank line is already commented. Blank lines are skipped, already-commented lines are not doubled, and the selection is mapped onto the new text. Logic in `src/common/editops.cpp` with tests.
- `caesium.exe --render` adds `-duplicate` and `-comment` captures at 1920x1080 and 1366x768, produced by the same functions the hotkeys call.

## 0.6.2 — 2026-12-15

- Add recent files: every file opened as a tab (open dialog, drag and drop, recent row) goes to a front-inserted list of eight, deduplicated by lower-case path with either slash. `Ctrl+P` shows the rows under the search (`recent · path`); Enter opens the file, and a file that has moved away is dropped with a clear error instead of leaving a dead row. Stored in `settings.json` under `recent`; helpers in `src/common/recent.cpp` with tests.
- Add Save console output (`save` next to `clear` in the output header, and `Save console output` in the palette): writes `workspace/output-YYYYMMDD-HHMMSS.txt` in `%APPDATA%\Caesium` with the same `[level] text` lines Copy output uses and says `output saved · workspace/<name>`. An empty console warns and writes nothing. Formatting in `src/common/outfmt.cpp` with tests.
- Add `Ctrl+Tab` / `Ctrl+Shift+Tab` to cycle tabs forward and back with wrap-around, also in the palette (`Next tab`, `Previous tab`); index math in `nav::cycle_index` with tests.
- Fix the command palette layout: the selected row text now uses the accent ink colour, long detail paths are cut from the front with `...` so they never print over the label, and the window height follows the visible rows so the last row is no longer clipped. `caesium.exe --render` adds `-palette` (recent files) and `-saved` (real save path) captures at 1920x1080 and 1366x768.

## 0.6.1 — 2026-12-15

- Add find and replace in the editor: `Ctrl+H` opens the find bar focused on the replace field (`Ctrl+F` still finds). The bar now shows the live match count, a `replace` button (Enter in the replace field) that swaps the current or next match and selects the inserted text, and an `all` button that replaces every match and reports how many. Case folding and matching follow the `Aa` toggle, empty searches are ignored, and replacement text is never scanned again. The engine lives in `src/common/replace.cpp` with tests.
- Add go to line: `Ctrl+G` opens a small input; a 1-based line (`12`, `:12`) moves the cursor to its first column, numbers past the last line clamp to the end, anything else shows a clear range message and keeps the box open. Esc closes it. Also in the command palette and the editor right-click menu. Parsing lives in `src/common/nav.cpp` with tests.
- The status bar shows the cursor position (`ln 12, col 5`) and the selection size (`sel N`), and its shortcut hint names `Ctrl+H replace` and `Ctrl+G line`.
- `caesium.exe --render` now also writes `caesium-1920x1080-replace.png`, `caesium-1366x768-replace.png`, `caesium-1920x1080-goto.png`, `caesium-1366x768-goto.png` and the `-replaced` pair, which runs the real replace-all path over the demo script before capture.

## 0.6.0 — 2026-12-15

- Add a completion popup: `Ctrl+Space` opens a filterable list at the cursor with snippets (`for loop`, `if block`, `task.spawn`, `pcall`), Luau keywords, globals, executor helpers (`writefile`, `readfile`, `loadstring`, `request`, ...) and member suggestions after `game:`, `task.`, `Instance.`, `string.`, `table.`, `math.` and `os.`. Enter or a double click inserts the text, replacing the typed prefix; Esc closes. The engine lives in `src/common/complete.cpp` and is covered by tests.
- Add the `rgb` theme: a dark skin whose accent, buttons, selection and borders follow a hue that cycles the full circle every 9 seconds. The hue holds still when Windows animations are turned off (`prefers-reduced-motion` equivalent), and the choice persists in settings.
- Dark default is now `carbon` (no violet accent on a fresh install). The theme picker lists lowercase names: caesium, carbon, midnight, rgb, daylight.
- Lowercase labels across the workspace: buttons, section labels (`session`, `scripts`, `output`), the follow toggle and the status hints. The status bar now names `Ctrl+Space complete`.
- `caesium.exe --render <folder>` writes `caesium-1920x1080.png` and `caesium-1366x768.png` (default dark workspace), `-rgb.png` and `-complete.png` for the rgb accent and the completion popup. Capture runs with its own temporary data folder, so it never reads or writes `%APPDATA%\Caesium`.
- Add `.github/workflows/ci.yml`: configure, Release build and `ctest` on every push and pull request.

## 0.5.0 — 2026-12-15

- Add a static lint before F5: bare `wait()`, `spawn()` and `delay()` calls warn in the console with the line and the `task.*` replacement, and lines longer than 120 characters warn too. Comments and strings are skipped and the script still runs. `tests/test_common.cpp` covers the scan.
- Add `--profile <name>` for a second window with its own settings and tabs under `%APPDATA%\Caesium\profiles\<name>`. The name is lower-cased, capped at 24 characters of letters, digits, `-` and `_`, and anything else falls back to the default folder.
- README, BUILD.md and release notes cover both.

## 0.4.0 — 2026-12-15

- Add the executor helper pack to the sandbox: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `gethui`, `getcallingscript`, `isreadonly`, `setreadonly`, `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`, `firetouchinterest`.
- Add instance signals: `Changed`, `GetPropertyChangedSignal`, `ChildAdded`, `ChildRemoved`, `AncestryChanged`, `Destroying`, `BindableEvent`, `GetAttribute` / `SetAttribute`.
- Add `docs/BUILD.md` with the full build, test and release steps, and a Quickstart section in the README.
- Core end-to-end test covers every new helper and signal.
