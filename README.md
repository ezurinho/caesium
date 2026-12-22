# CAESIUM

[![Download Caesium 0.87.0](https://img.shields.io/badge/Download-Caesium%200.87.0-3BE8C8?style=for-the-badge&logo=github)](https://github.com/ezurinho/caesium/releases/latest/download/caesium-0.87.0-setup.exe)
[![Latest release](https://img.shields.io/badge/All%20releases-GitHub-0B1118?style=for-the-badge&logo=github)](https://github.com/ezurinho/caesium/releases/latest)

One click: download `caesium-0.87.0-setup.exe` and run it. Caesium lives in `%LOCALAPPDATA%\Caesium`, keeps its settings in `%APPDATA%\Caesium`, and updates itself at open and every 10 minutes (checks, downloads, verifies SHA-256, installs and restarts).

Caesium is a Roblox script workspace for Windows: a tabbed Luau editor with syntax highlighting, in-file search and themes, a live console, a real Luau sandbox with an executor-style file/console/clipboard API, and an injector that starts its core inside the target process. It is built as an honest executor foundation, not a rebrand of somebody else's DLL.

![The Caesium workspace attached to the sandbox](docs/workspace.png)
![Caesium workspace at 1920x1080](docs/renders/caesium-1920x1080.png)
![The rgb theme accent and the completion popup](docs/renders/caesium-1366x768-rgb.png)
![Completion popup with snippets and members](docs/renders/caesium-1366x768-complete.png)
![Find and replace bar over the editor](docs/renders/caesium-1366x768-replace.png)
![Go to line box](docs/renders/caesium-1366x768-goto.png)
![Duplicate line in the editor](docs/renders/caesium-1366x768-duplicate.png)
![Toggle comment on a selection](docs/renders/caesium-1366x768-comment.png)
![Command palette listing recent files](docs/renders/caesium-1366x768-palette.png)
![Find in all tabs](docs/renders/caesium-1366x768-search.png)
![Workspace presets dialog](docs/renders/caesium-1366x768-presets.png)
![Run queue progress in the status bar](docs/renders/caesium-1366x768-queue.png)
![Line bookmarks tinted in the editor](docs/renders/caesium-1366x768-bookmarks.png)
![The function outline in the command palette](docs/renders/caesium-1366x768-outline.png)
![Line tools: duplicate lines removed and sorted by length](docs/renders/caesium-1366x768-linetools.png)
![Edit history: size before and after, time and repeat](docs/renders/caesium-1366x768-history.png)
![Case conversion over a two-line selection](docs/renders/caesium-1366x768-case.png)
![Document statistics panel](docs/renders/caesium-1366x768-stats.png)
![Luau format preview with before and after rows](docs/renders/caesium-1366x768-format.png)


The 0.20.0 line adds a Luau formatter (reindent blocks and multiline brackets, trim trailing spaces, keep strings/comments and line endings intact), a format preview modal (`Shift+Alt+F`: indent 2/4, before/after rows, apply, format all/lines) and a persistent format-on-save toggle. The 0.18.0 line adds a replace preview modal (`preview` in the find bar: match count, affected lines and before/after rows with `apply all`) and a persistent run queue history (`runs · N`: finished jobs with duration, result and `retry`, stored in `queue_history.json`). The 0.17.0 line adds encoding and BOM tools (`encoding & bom...`: detect UTF-8/UTF-16/invalid, `strip bom`, `add utf-8 bom`, `decode utf-16`, status-bar badge) and idle autosave for tabs with a file path. The 0.16.0 line adds case conversion tools (`uppercase`, `lowercase`, `title case`, `sentence case`, `invert case` with `Ctrl+Shift+U`/`Ctrl+Shift+L`/`Ctrl+Shift+I`) and a document statistics panel (lines, words, characters, bytes, longest line), with a one-line changelog on the update chip. The 0.15.0 line adds an edit history of conversions with size before/after, duration and a repeat action per entry. The 0.14.0 line adds editor line tools (`sort lines by length` and `remove duplicate lines` in the right-click menu and palette). The 0.13.0 line adds line bookmarks (tinted lines, `F2`/`Shift+F2` stepping, palette jumps and a `bm N` status readout) and a function outline (`Ctrl+Shift+O` opens the palette on the active file's functions). The 0.12.0 line adds saveable workspace presets (theme, zoom, console height and open tabs, with export/import) and a sequential workspace run queue with status-bar progress. The 0.11.0 line adds find in all tabs (`Ctrl+Shift+F`), a one-command Windows installer built with the IExpress tool bundled in Windows (`scripts/make-installer.ps1`), the `Ctrl+Alt+S` save-as fix and a deterministic `--render` pass. The 0.10.0 line adds line-ending tools (`lf`, `crlf`, ensure/remove final newline) with a live `lf`/`crlf` status indicator, a portable C++ core that builds and tests on Linux/macOS, and a tested release-feed parser shared by the updater. The 0.9.0 line adds editor line-block tools (move lines up/down, indent and outdent) and sandbox ancestry helpers (`IsAncestorOf`, `FindFirstAncestor`, `FindFirstAncestorOfClass`, `FindFirstAncestorWhichIsA`), on top of the 0.8.0 line sorting, trailing-whitespace trimming and instance helpers (`FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `IsDescendantOf`, `GetAttributeChangedSignal`, `GetAttributes`, `ClearAllChildren`), the 0.7.0 auto-execute folder, editor typing helpers, font zoom, settings export/import and a workspace script list, 0.6.3 duplicate line and toggle comment, 0.6.2 recent files, output snapshots and tab cycling, 0.6.1 find and replace and go to line, and 0.6.0 completion popup and RGB theme. Release [0.87.0](https://github.com/ezurinho/caesium/releases/tag/v0.87.0) carries `caesium.exe`, `caesium-core.dll`, the `caesium-0.87.0-setup.exe` installer, a zip with the runner and the example scripts, and `SHA256SUMS.txt`. The binaries are unsigned.

## What 0.87.0 changes

- **Workspace rail search feedback and quick clear:** with a query typed the field now shows a small `x` clear button (tooltip `clear search · Esc`), Esc clears while the field is focused, and Enter opens the first visible script. The WORKSPACE header keeps the `shown/total` count, and when nothing matches the empty line names the query (`no scripts match · zzz`) using `script_filter_empty` with a clip so a long query never leaves the rail. New helper `script_first_match` in `src/ui/script_menu.hpp`; new portable test, `test-portable` 30/30, `test-ui` 137/137. New `--render` captures `-scriptfilter` and `-scriptfilter-none` at six sizes.
- **Docs fixes:** the README badge text and the installer names now match the shipped version, and the release line names the real installer instead of the old `0.24.0` one.
- Version 0.87.0 everywhere.

## What 0.86.0 changes

- **Smarter script rail search:** the workspace search box now matches like the Script Hub and the Ctrl+K palette (prefix, word start, substring), so `farm` finds `auto farm.lua` and `esp` finds `hubs/esp.lua`. With a filter typed the WORKSPACE header reads `shown/total` (`1/3`); the helpers live in `src/ui/script_menu.hpp`; `test-portable` 29/29.
- Version 0.86.0 everywhere.

## What 0.85.0 changes

- **Copy path in the script rail:** right-click a script in the workspace rail and pick `copy path`. It puts the full script path on the clipboard (no stray whitespace) and logs `path copied · <name>`. The text is built by `script_copy_path` / `script_copy_toast` in `src/ui/script_menu.hpp`; new portable test 28/28.
- Version 0.85.0 everywhere.

## What 0.84.0 changes

- **Plain release notes:** the updates panel body and the update chip tooltip drop GitHub markdown (`##`, `**`, backticks, link targets) via `notes_plain` / `notes_headline` in `common/update_feed`; the chip line is capped at 96 characters. New portable test 27/27.
- **Copy diagnostics.** Target card gains a `copy diag` button (and palette entry) that copies version, the preflight line, elevation and target counts for a bug report (`diagnostics_text` in `src/inject/preflight.hpp`, new `test-inject` 27/27).
- Version 0.84.0 everywhere.

## What 0.82.1 changes

- **Preflight fix:** `preflight_line` now reads the attach stage before the picked process, so a home-screen copy reads `preflight · home screen · join a game to attach` instead of `attach ready` (pick_target ranks home copies too); `game_detected_label` follows the same rule. New test-inject 26/26; this release replaces the asset-less v0.82.0 run whose CI stopped on that check.
- Version 0.82.1 everywhere.

## What 0.82.0 changes

- **Attach preflight.** Before every attach attempt Caesium logs and shows one line that names the loader that owns the picked copy (`roblox`, `bloxstrap`, `fishstrap`, `rbxstrap`, `voidstrap`), the signal that calls it a loaded place (`client log`, `window title`, `join command line` or `home screen`), the pid and the next step: `preflight · fishstrap · client log · pid 4820 · attach ready`. When the client refuses access the hint depends on Caesium's own elevation: `restart Caesium as administrator` when not elevated, `the client is protected` when it is. The status bar reads `disconnected · game detected · fishstrap · pid 4820 - press attach`. Pure `loader_label`, `game_signal`, `preflight_line` and `game_detected_label` in `src/inject/preflight.hpp`; tests `preflight_names_loader_signal_and_next_step`; renders at six sizes with a new `-preflight` capture.
- Version 0.82.0 everywhere.

## What 0.81.0 changes

- **Updates modal fits narrow windows**: the fixed 520x360 box is now clamped to the viewport (`fit_modal`), the release-notes area follows the box height and the footer buttons share the row width (`modal_button_width`), so nothing is clipped on the left at 390 px. Tests: `updates_modal_fits_narrow_windows`; renders at six sizes, viewed `caesium-390x844-updategate.png`.
- Version 0.81.0 everywhere.

## What 0.80.0 changes

- **Minimum supported build + visible update gate.** A build older than 0.75.0 (the loaded-module import resolver and the thread-hijack fallback) can no longer attach or run in the sandbox even offline and with no cached update answer: `attach_gate` in `src/ui/update_gate.hpp` blocks it with `update required · vX is below the minimum supported v0.75.0 · inject is locked until Caesium updates (...)`. Any newer release or pending download keeps the gate closed as before.
- **Amber `update required` chip** in the top bar when the build is below the minimum (tooltip = the gate reason), and the updates panel now prints the reason line itself.
- 348 renders at six sizes, new `-updategate` capture; `test-ui` 136/136, `test-common` 50/50, ctest 5/5; version 0.80.0 everywhere.

## What 0.80.0 changes

- **Blank-window fix.** The guarded-inject fallback could hold the UI thread for seconds, white-washing the window; inject now runs on a worker thread the frame pumps, pipe waits are 500 ms quick tries backed by the 45 s pending-core machinery, and retries re-arm off-thread.
- **Hijack budget.** At most 8 hijacked calls per inject (each one suspends a game thread — storms are what get games crashed), 3 s hijack poll, clear 'budget spent' error instead of a game crash.
- Version bumped to 0.80.0 everywhere.

## What 0.79.0 changes

- **Hyperion thread-hijack fallback (inject fix).** The manual-map path died on real Roblox clients with `manual map: DllMain failed (exit code 0xC000071C)` — Hyperion kills remote threads that start in private memory. Every remote call (imports, TLS callbacks, DllMain) now retries the same call on a hijacked main-module thread: full register/flags/xmm0-5 preservation, call, result + done flag stored, jump back to the parked RIP. Stub page re-armed executable per call; thread picked by suspended-RIP inside the main module, ntdll waiters skipped.
- Version bumped to 0.79.0 everywhere.

## What 0.78.0 changes

- **Zoom badge.** While the font-ladder zoom (`Ctrl+=` / `Ctrl+-`) sits off 100 %, a tiny `125%` chip rides the status bar next to the shortcuts hint, held two seconds after the last zoom change, then faded (plain show/hide under reduced motion). Percentage reads against the 16 px default, round-half-up, so the half-percent rungs read `88%` / `113%` / `163%` (`zoom_percent` / `zoom_percent_label` / `zoom_badge_visible` / `zoom_badge_alpha` in `src/ui/zoom_badge.hpp`).
- **Unsaved-changes dot.** A dirty tab wears a small accent dot beside its label — a pinned tab keeps its dot (pin bar left, dot right); the inline rename or an overflowing label hides it (`dots::tab_dot_visible` / `tab_dot_overflows` in `src/ui/tab_dot.hpp`).
- Version bumped to 0.78.0 everywhere; all renders regenerated at six sizes with the new version, new `-zoombadge` and `-tabdot` captures.

## What 0.77.0 changes

- **Word-count popover.** The status bar's word count segment is now clickable — a hairline underline marks it — and clicking it opens a small popover above the bar with the full character/line tally of the active buffer: words, characters, characters without spaces, lines and bytes. A click anywhere else closes it; an empty buffer draws no segment and no popover (`wc_line_count` / `wc_chars_no_spaces` / `wc_popover_rows` in `src/ui/wc_popover.hpp`).
- **Toast dismissal button.** Every toast carries a small × in its right padding band that kills just that toast — the close square wins the click over click-to-copy, order is preserved and a stale hit never drops the wrong toast (`toast_close_rect` / `toast_close_hit` / `toast_remove_at` in `src/ui/toast_dismiss.hpp`).
- Version bumped to 0.77.0 everywhere; all renders regenerated at six sizes with the new version, a new `-wcpop` capture showing the popover open above the status bar and a new `-toastdismiss` capture showing the stack with one toast already dismissed via the ×.

## What 0.76.0 changes

- **Session streak.** The title bar and the diagnostics page show a `day 3` style badge — consecutive UTC days with at least one recorded session, read from the activity day set persisted in `settings.json` as `session_days` (sorted epoch day numbers; opening Caesium records the day). Today counts only if present in the set — when the app has not been opened yet today, a live streak anchors on yesterday instead of breaking before the day is over (`epoch_day_from_civil` / `session_days_record` / `session_streak` / `session_streak_label` / `session_days_to_settings` / `session_days_from_settings` in `src/ui/session_streak.hpp`). Calendar math, anchor, gap, junk and round-trip tests.
- **Hub game filter.** A small dropdown next to the hub filter lists the distinct games across the current listings; picking one narrows the rows to that game, `All` clears. The filter only drops rows from the ranked list — stable order kept, the sort-by-runs toggle reorders whatever survives, and an empty result draws the muted `no scripts match` row like a dead text filter (`hub_games` / `hub_game_choices` / `hub_rows_by_game` in `src/ui/hub_game.hpp`). Distinct-order, pass-through, drop and empty tests.
- Version bumped to 0.76.0 everywhere; all renders regenerated at six sizes with the new version and a new `-gamefilter` capture showing the game dropdown with its pick applied; the `-diagnostics` capture now shows the session streak line.

## What 0.75.0 changes

- **Imports resolve from the DLLs the target already has loaded.** The manual map no longer maps a second System32 copy of a module that is loaded in the target (winhttp.dll mapped by hand refused its DllMain with 0xC000071C, failing the whole inject on 0.76.0). Every import is first looked up in the target's loaded module list (Toolhelp snapshot, all three PEB loader lists and Psapi), then the export table of that module is parsed inside the target process (`remote_loaded_export`: DOS/NT headers, export directory, binary search over AddressOfNames for the exact mangled string, ordinal index, forwarders followed to the loaded host). If the module name is absent but a loaded module already exports the function, a scan of every loaded module's export table finds it before anything is mapped. Only a genuinely absent module is mapped from System32; if that map or its DllMain fails, the import gets a fail-closed stub (no-op for release calls) instead of aborting the inject. `remote_module_base` now merges Toolhelp, the three PEB lists and Psapi.
- **Tests:** `loaded_target_module_exports_resolve_in_place_without_mapping` loads winhttp, bcrypt and kernel32 in the test process and checks `WinHttpAddRequestHeaders`, `WinHttpOpen`, `BCryptGenRandom` and the forwarded `HeapAlloc` resolve to the exact `GetProcAddress` address from the loaded module's export table, that the loaded-export scan finds `WinHttpAddRequestHeaders` in `winhttp.dll`, and that a missing export returns 0. `test-inject` 25/25, ctest 5/5.
- **Command palette recents.** The last 5 executed commands come back as a muted `recent` section at the top of the Ctrl+K list, newest first under an `all commands` header — deduped by command id (re-running moves the row to the front, never duplicates it), capped at 5 with drop-oldest, and persisted in `settings.json` as `palette_recents` like the other profile bits (`palette_recents_push` / `palette_recents_to_settings` / `palette_recents_from_settings` in `src/ui/palette_recents.hpp`). Push/dedupe/cap, round-trip and junk tests.
- **Click-to-copy toast.** Clicking a toast copies its text to the clipboard — the cursor turns to a hand over the toast, the click is consumed instead of falling through to what is behind it — and a tiny success-tinted `copied` tick rides next to the text for 1.2 s (`toast_rect_contains` / `toast_hit_index` / `toast_copy_tick_visible` in `src/ui/toast_copy.hpp`). In/out-of-bounds, topmost-wins and tick-window tests.
- Version bumped to 0.75.0 everywhere; all renders regenerated at six sizes with the new version, a new `-cmdrecent` capture showing the recents section in the command palette and a new `-toastcopy` capture showing the clicked toast with its tick.

## What 0.74.0 changes

- **Tab rename in place.** Right-click a tab (strip or sidebar list) and `rename tab...` swaps the label for an inline edit: Enter commits, Esc cancels, a click away commits like the modals do. A candidate trimmed to empty keeps the old name, so a stray Enter can never blank a tab; trailing spaces are trimmed, interior spaces survive. Pure helpers (`rename_tab::trimmed` / `applied` / `changed` in `src/ui/tab_rename.hpp`); a success toast names the new title. Trim, empty-keeps-old and no-op tests.
- **Hub "clear recents".** A small `clear recent` button next to the hub search wipes the recently-run history — the per-listing run counters stay — and the confirmation toast names the removed count (`cleared 3 recent runs`); an empty history is a no-op notice. Pure helper `fx::hub_clear_recent` in `src/ui/hub_clear.hpp` with count-and-wipe and counters-stay tests.
- Version bumped to 0.75.0 everywhere; all renders regenerated at six sizes with the new version, a new `-renametab` capture showing the inline rename edit and a new `-clearrecent` capture showing the wiped history with its toast.

## What 0.73.0 changes

- **Duplicate tab.** `Ctrl+Shift+D` clones the active tab: content (unsaved edits included), path, pin state and bookmarks copied, the name gaining a " (copy)" suffix, the clone inserted right after the original and activated. A pure clone helper (`dup::duplicated_name` / `clone_tab` / `duplicate_insert_index` in `src/ui/tab_duplicate.hpp`) plus the `App::duplicate_tab` wiring, the chord, a `duplicate tab` palette command and both tab context menus. A success toast names the clone. Clone, independence and insert-index tests.
- **Word wrap toggle.** `Ctrl+Alt+W` flips the editor's wrap preference, persisted in `settings.json` as "word_wrap" like the other toggles — absent key or wrong-typed junk keeps the off default (`wrap::toggled` / `from_settings` / `to_settings` in `src/ui/word_wrap.hpp`). The toggle is also a settings-modal checkbox and a `toggle word wrap` palette command; a success toast names the new state. Persistence round-trip and junk tests.
- Version bumped to 0.73.0 everywhere; all renders regenerated at six sizes with the new version, a new `-duptab` capture showing the cloned tab with its success toast and a new `-wrap` capture showing the word-wrap toast.

## What 0.72.0 changes

- **Reopen closed tab.** `Ctrl+Shift+T` brings back the most recently closed tab: content (unsaved edits included), name, path, pin state and bookmarks, reinserted at the strip position it closed at — clamped over the live count when the strip kept moving. A pure LIFO stack (`reopen::ClosedTabStack`, capped at 10 with drop-oldest; an empty pop is a no-op, `reopen::reopen_insert_index` clamps the position — `src/ui/tab_reopen.hpp`) plus the `App::close_tab` push / `App::reopen_closed_tab` pop wiring, the chord, a `reopen closed tab` palette command and both tab context menus. A success toast names the restored tab. Stack, cap, clamp and no-op tests.
- **Title-bar uptime.** The window title gains a compact " · up 1h 02m" suffix, refreshed every 30 s (`fx::format_title_uptime` / `title_uptime_suffix` in `src/ui/title_uptime.hpp`; the minor unit zero-pads next to a major one — `1h 02m`, `2d 03h` — and minutes-only reads unpadded). Formatter tests for the zero, minutes, hours and days cases.
- Version bumped to 0.72.0 everywhere; all renders regenerated at six sizes with the new version and a new `-reopen` capture showing the restored tab strip with its success toast.

## What 0.71.0 changes

- **Activity log kind filter.** Three toggle chips (`info` / `warn` / `error`) at the top of the Activity log viewer: a lit chip shows its kind, a dim one hides it, and the info chip covers the non-warning non-error kinds (info, success, update). A pure, order-keeping pass over the palette-filtered indices (`fx::log_kind_filter` / `log_kind_group` / `LogKindChips` in `src/ui/log_filter.hpp`) — out-of-range indices are dropped, and an empty result falls back to a muted "nothing matches the filters" row. Mapping, hiding, composition-with-the-text-filter and all-off tests.
- **Copy log action.** The Activity log `copy` button runs a pure join — one line per visible (filtered) entry, newest first, a `warn: ` / `error: ` prefix on those kinds (`fx::action_log_copy_text` / `action_log_copy_line` in `src/ui/log_filter.hpp`) — and a success toast names the copied line count.
- Version bumped to 0.71.0 everywhere; all renders regenerated at six sizes with the new version and the kind chips in the activity-log capture.

## What 0.70.0 changes

- **Hub list import/export.** `Export lists` / `Import lists` next to the hub's saved-list exchange carry the persisted favorites, recently-run history and per-listing run counters to `workspace/caesium-hub-lists.json` and back (`fx::hub_lists_export_json` / `hub_lists_import_json` / merge helpers in `src/ui/hub_transfer.hpp`). The file is the hub.json schema plus a `"schema":"caesium-hub-1"` mark; import merges run counters as max-of-the-two, unions favorites, keeps the local recent-history order, and leaves every key only one side knows untouched. A foreign or missing schema key is refused (missing accepted, so plain hub.json imports); junk keys and counters are skipped, never clamped. Round-trip, merge, union, unknown-source and gate tests.
- **Backup now.** A `backup now` status-bar button fires the same save Ctrl+S does, on demand, with a success toast naming the written path (`App::backup_now`). A pure 60 s gate (`fx::backup_can_run_again` in `src/ui/backup_now.hpp`) skips a second run within a minute of the last one (clock behind the stamp reads as just-ran); a cancelled Save-As dialog stamps nothing. Gate tests for the cooldown, the skew and the pinned wording.
- Version bumped to 0.70.0 everywhere; renders regenerated at six sizes with the new version in the diagnostics capture, the lists-exchange buttons in the hub capture and a new `-backupnow` capture showing the status-bar button and its toast.

## What 0.69.0 changes

- **Session summary export.** A `summary` button in the Activity log footer and a `copy session summary` command in the Ctrl+K palette put one compact JSON line on the clipboard: version, uptime seconds, the session stats (events, errors, warnings, span) and the faded-toast counts by kind. The key order is fixed by the pure builder (`fx::session_export_json` in `src/ui/session_export.hpp`), negatives read as zero, and test-ui pins the exact line for zero and non-zero sessions.
- **Script Hub sort by runs.** A `Sort by runs` checkbox in the hub modal reorders the visible rows by the persisted run counter, most run first (`fx::hub_rows_by_runs` in `src/ui/hub_sort.hpp`); ties keep the ranked listing order, never-run listings sort as zero runs, and unticking restores the filter ranking.
- Version bumped to 0.69.0 everywhere; renders regenerated at six sizes with the new version in the diagnostics capture and the ticked sort toggle with reordered rows in the hub capture.

## What 0.68.0 changes

- **Toast history.** A faded toast is no longer gone: the last 50 are kept in a `fx::ToastHistory` ring (`src/ui/toast_history.hpp`) and the Activity log viewer shows a `recent toasts (N)` section at the bottom — time, tinted kind, text, newest first — with its own `clear` button. Both the `App::toast` path and the script warn/error drain record into it.
- **Keyboard-first Script Hub.** Up/Down move a selection highlight over the ranked hub rows (wrapped at both ends, clamped when a shorter filter result comes back, scrolled into view) and Enter runs the highlighted row — the top scored one when nothing is highlighted — while a search filter is active. Pure helper `hub_selection_move` in `src/ui/hub_search.hpp` with clamp/wrap/empty tests.
- Version bumped to 0.68.0 everywhere; renders regenerated at six sizes with the new version in the diagnostics capture, the selection highlight in the hub capture and the recent-toasts section in the activity-log capture.

## What 0.67.0 changes

- **Script Hub filter ranked by the palette scoring.** The hub's filter box now ranks rows with the same `prefix > word start > substring` quality order the Ctrl+K palette uses (`palette_score` reused, not copied): a title/game/source prefix sorts above a word start above a substring, ties keep the listing order, non-matching rows disappear, and the muted `no scripts match this filter` row stays for an empty result. Pure helpers `hub_row_score` and `hub_search_rows` in `src/ui/hub_search.hpp` with test-ui coverage.
- **Script Hub run counters.** Every hub row shows how many times its listing was run (`· N runs`). Counts are keyed like the favorites (`source:id`), persisted in `hub.json` under `"runs"`, incremented on `Run` and survive restarts; a listing never run shows `0 runs` and a zero count is never written to the file. Pure helpers `run_count`, `bump_run` plus the extended `meta_to_json` / `meta_from_json` in `src/common/scripthub.cpp` with tests in `test-common`.
- Version bumped to 0.67.0 everywhere; renders regenerated at six sizes with the new run counts visible in the hub capture.

## What 0.66.0 changes

- **Script Hub now opens.** `draw_hub_modal` was defined but never called from the frame loop, so the hub button did nothing; it is drawn now. The hub capture really shows the hub (the Activity log capture used to run before it and cover it).
- **Favorites and run history in Script Hub.** Each row has a `Star` / `Unstar` button and `Run` records the listing at the top of a 20-entry history. Both live in `hub.json` in the app data folder (keys are `source:id`), survive restarts, and drive two new filter checkboxes: `Favorites` and `Recently run`, with a `N starred · M recent` readout. Pure helpers `entry_key`, `is_favorite`, `toggle_favorite`, `remember_recent`, `matches_list`, `meta_to_json`, `meta_from_json` in `src/common/scripthub.cpp` with tests in `test-common`.
- **Export table resolver for exact mangled names.** `pe::export_names` and `pe::find_export` walk a laid-out PE export directory with bounds checks, return forwarder strings (`KERNEL32.Foo`) with an RVA of 0, and match the exact import string. New tests build a synthetic `MSVCP140.dll` import carrying `?AU_Crt_new_delete@std@@` and check the exact-string resolver plus the failure when only the stripped `Query_perf_counter` name is known; a live System32 test asserts MSVCP140 exports resolve by exact mangled name and that `winhttp.dll` and `bcrypt.dll` exports (`WinHttpAddRequestHeaders`, `BCryptGenRandom`, `BCryptDestroyHash`) resolve from the real mapped PE; `kernel32.dll` forwarders report their target. `test-inject` 24/24, `test-common` 49/49, ctest 5/5.
- Version bumped to 0.66.0 everywhere; all 264 renders regenerated at six sizes.

## What 0.65.0 changes

- **Close safeguard for unsaved edits.** With unsaved edits in at least one buffer, clicking the window close affordance (the title bar X, `Alt+F4`) raises a one-time confirm strip — `N unsaved edits — leave anyway?` with `stay` and `leave anyway` buttons — instead of losing them; confirming starts a five-minute grace window, so a quick double-close still closes without asking twice, and clean buffers close without asking at all. The decision logic (`should_confirm_close`, `close_confirm_text` in `src/ui/close_guard.hpp`) is pure with test-ui coverage.
- **Auto-tab switcher verified end to end.** `Ctrl+Tab` cycles to the next open tab, `Ctrl+Shift+Tab` to the previous, wrapping at both ends; the pure `next tab index` helper (`cycle_index` in `src/common/nav.cpp`) got its single-tab and shift-direction edge tests rounded out.
- Version bumped to 0.65.0 everywhere; renders regenerated at all six sizes with a new `-close` capture.

## What 0.64.0 changes

- **Word count in the status bar.** A live muted `N words · M chars` segment for the active buffer, walked straight off the text the status bar already reads — words are whitespace-separated runs, the character count excludes the trailing newline, and an empty buffer draws no segment at all. Pure counter lives in `src/ui/word_count.hpp` with unit tests (`test-ui`).
- **Go to line in the Ctrl+K command list.** `Ctrl+G` (the modal), the Ctrl+P palette and now the Ctrl+K commands all reach the same jump: a 1-based line number scrolls the caret to that line's first column, clamped to the last line, Esc cancels.
- Version bumped to 0.64.0 everywhere; renders regenerated at all six sizes.

## What 0.63.0 changes

- **Tab pinning.** Right-click a tab (in the tab strip or the sidebar's open-tabs list) and choose `pin`: the tab moves to the front of the tab bar with an accent bar on its left edge; `unpin` restores the ordinary order. Pinned tabs never drop out of the tab-limit eviction — when the tab model is full, the oldest unpinned tab is evicted instead, and only a bar of nothing but pins refuses a new tab. The pin state persists in the tabs state file. Pure ordering/eviction logic lives in `src/ui/tab_pins.hpp` with unit tests (`test-ui`).
- **Backup reminder.** While the active buffer has been dirty for 20 minutes with no durable snapshot of its current text (not saved, not autosaved), a muted one-time strip points at Ctrl+S; dismissing keeps it quiet for the session. Pure decision logic lives in `src/ui/backup_remind.hpp` with unit tests (`test-ui`).
- Version bumped to 0.63.0 everywhere; renders regenerated at all six sizes with new `-pins` and `-backup` captures.

## What 0.62.0 changes

- **Font size quick-adjust ladder.** The Ctrl+= / Ctrl+- chords walk the console/editor font size through a readable preset ladder (12–28 px) instead of free-stepping by 2, with a muted `font N px` toast naming the new size and `· limit` at either end. The settings-modal buttons and slider keep their free stepping. Pure ladder logic lives in `src/ui/font_zoom.hpp` with unit tests (`test-ui`).
- **Focus mode.** `Ctrl+Alt+F` (also a settings-modal toggle and a command in both palettes): while the main editor owns keyboard focus, the sidebar tool tiles hide and the banner strips dim to 55% so the script is the only thing on screen; click away or toggle off and everything is back. Saved in settings.json as `focus_mode`. Pure visibility helpers live in `src/ui/focus_mode.hpp` with unit tests (`test-ui`).
- Version bumped to 0.63.0 everywhere; renders regenerated at all six sizes with a new `-focus` capture.

## What 0.61.0 changes

- **Settings export/import via the clipboard.** The settings modal gains `copy settings` (the effective settings — theme, mode, opacities, filters, editor, session toggles — as one versioned JSON payload on the clipboard) and `paste settings` (validates and applies it back: invalid JSON, a wrong format marker or an out-of-range value shows an error toast and never touches a single field). Both also live in the Ctrl+P palette and the Ctrl+K command list. Pure validation logic lives in `src/ui/settings_transfer.hpp` with unit tests (`test-ui`).
- **First-run tips.** On the very first run (no `tips_seen.txt` marker in the data dir yet) the workspace opens a short three-tips strip — Ctrl+P, Ctrl+K, Ctrl+Alt+T — with a `got it` button that writes the marker so it is never shown again; a failed marker write still keeps it quiet for the session. The should-show state machine and the tip list live in `src/ui/first_run.hpp` with unit tests (`test-ui`).
- Version bumped to 0.61.0 everywhere; renders regenerated at all six sizes with a new `-tips` capture.

## What 0.60.0 changes

- **Session stats footer.** The activity log footer sums the ring into one compact line — total events, error and warn counts, and the oldest-to-newest span (`14 events · 2 errors · 6m span`). Pure logic lives in `src/ui/session_stats.hpp` with unit tests (`test-ui`).
- **Quick theme cycling.** `Ctrl+Alt+T` jumps to the next skin in the themes panel list live (wrapping back to the first), confirmed with the usual theme toast; it is also in the Ctrl+P palette, the Ctrl+K command list and the F1 shortcuts sheet. Wrap/clamp logic in `src/ui/theme_cycle.hpp` with unit tests (`test-ui`).
- Version bumped to 0.60.0 everywhere; renders regenerated at all six sizes with the refreshed `-actionlog` capture showing the stats footer.

## What 0.59.0 changes

- **Activity log.** A new viewer (sidebar `Activity` button, Ctrl+K `open activity log...`) over a session-only ring of the last 200 user-relevant events: every toast fired, settings saves, theme and accent changes, update checks, attach and disconnect, warn/error console lines. Timestamped rows (newest first) with the kind tinted, a `filter events...` box reusing the palette's prefix > word-start > substring scoring, a `copy` button (the shown rows, one per line) and `clear`. Ring, clock formatting and filtering are pure logic in `src/ui/action_log.hpp` with unit tests (`test-ui`); the log is never persisted.
- **Update check schedule.** The version pill tooltip and the updates panel now show when the next automatic check fires: `next check: in 9m 41s` counting down to the 10-minute window, `next check: due now` once it has elapsed. Pure helpers (`next_check_in`, `next_check_line`) live in `src/common/update_schedule.hpp` with unit tests (`test-ui`).
- Version bumped to 0.59.0 everywhere; renders regenerated at all six sizes with a new `-actionlog` capture.

## What 0.58.0 changes

- **Live diagnostics panel.** A new Diagnostics panel (sidebar button, both palettes) shows the attached core's diagnostics as key-value rows — pid, uptime, mode, version, init state and the init error when the core runs degraded, then the pipe name — refreshed every 2 s while the panel is open over the existing Diagnose/Diagnostics pipe round-trip, with a muted "last refresh" line and a manual `refresh now` button. Not attached, it says so instead of showing stale data.
- **Status-bar uptime clock.** The status bar now carries a toast-free "up 1h 23m" counter (session uptime since the workspace process started), in both simple and advanced layouts. Formatting logic lives in `src/ui/diagnostics.hpp` with unit tests (`test-ui`).
- Version bumped to 0.58.0 everywhere; renders regenerated at all six sizes with a new `-diagnostics` capture.

## What 0.57.0 changes

- **Degraded-core banner.** While the attached core reports a non-empty `init_error` in its diagnostics, a persistent warning strip sits at the top of the window (amber edge, the message, a dismiss `x` on the right). Dismissing hides the current message for the session only — nothing is written to disk — and a different message re-opens the strip; a healthy report clears it. The strip eases in over 160 ms and the `reduce motion` setting skips the animation. Pure logic in `src/ui/status_banner.hpp` with unit tests (`test-ui`).
- **Settings search.** The settings modal gains a `search settings` field: an empty query shows every row, otherwise the same palette scoring that ranks Ctrl+K commands (prefix > word-start > substring, case-insensitive) filters rows and section headings by label and keywords. Reuses `palette_score` from `src/ui/settings_search.hpp` with unit tests (`test-ui`).
- Version bumped to 0.57.0 everywhere; renders regenerated at all six sizes with new `-banner` and `-settings-search` captures.

## What 0.56.0 changes

- **Command palette (Ctrl+K).** A small centered overlay lists every command and action — switch theme (one row per skin), cycle accent preset, toggle RGB cycling, open the themes panel, open each tab, check for updates, save settings and the shortcuts sheet — with type-to-filter (prefix > word-start > substring scoring), arrow-key navigation, Enter runs and Esc closes. Feedback lands as toasts. The filtering, scoring and selection wrapping are pure logic in `src/ui/command_palette.hpp` with unit tests (`test-ui`).
- **Tab history.** The last visited tab persists as `last_tab` in `settings.json` and is restored — clamped into the live tab count by `clamp_last_tab` — on launch. The status bar carries a toast-free `last tab: X` hint, updated on every switch.
- Version bumped to 0.57.0 everywhere; renders regenerated at all six sizes with a new `-commands` capture.

## What 0.55.0 changes

- **Toast notifications.** Success/info/error toasts stack in the bottom-right corner (green tick, accent dot or red edge), sit at full opacity for their life and fade out over the last 350 ms — opacity only, skipped instantly by the `reduce motion` setting. Settings saved, theme and accent changes, preset and import/export confirmations and a newly found update all pop one.
- **Overlay opacity slider.** Appearance gains `overlay opacity` (50-100 %), the alpha of the whole drawn menu (ImGui `style.Alpha`), on top of the existing window fade. Default 100 %, persisted as `overlay_opacity` in `settings.json`.
- **Accent and RGB shortcuts.** `Ctrl+T` cycles the accent presets (wraps back to the theme default, toast names the pick) and `Ctrl+Shift+R` toggles RGB cycling. New tab moved to `Ctrl+N` and attach Roblox to `Ctrl+Alt+R` so the old chords stay single-purpose; every sheet that lists shortcuts (F1, settings info section) shows the current map.
- **Info in settings.** The settings modal's shortcut list is now an `info` section: version line plus the full shortcut table.
- Renders regenerated at 1920x1080, 1440x900 and 390x844, including a new toast-corner capture.

## What 0.54.0 changes

- **Themes panel.** A `themes` button in the topbar opens a sheet with every skin, eight accent presets (fixed hues applied on top of any skin) and the RGB accent cycle on one surface. The accent choice and the cycle state persist in `settings.json` (`accent`, `rgb`).
- **Update pill, always visible.** The topbar now shows the update state at rest ("updates" / "checking" / "up to date"), not only when a release is waiting. A short changelog rides on the tooltip and the pill opens the updates panel with the full notes.
- **Micro-animations, reduced-motion aware.** The themes sheet enters with a 160 ms alpha ramp and a small drop, the update dot breathes while a release waits, and the RGB cycle recolours any skin's accent set over time — all frozen instantly by the existing `reduce motion` setting.
- **Depth pass on the chrome:** the topbar keeps its layered glass washes, hairlines and eased hovers; the themes sheet uses the same surface steps as the settings modal.

## What 0.53.1 changes

- The core worker thread no longer dies on a stubbed `ProcessPrng`: it forwards to the real `advapi32!SystemFunction036` in the target, so the pipe opens on Windows Server 2025 CI.
- A raw boot trace (`%TEMP%\caesium-<pid>-boot.log`) shows where a mapped core stopped before the engine log exists.

## What 0.53.0 changes

- **The core pipe always opens, even when the sandbox fails to boot.** A broken sandbox used to kill the engine before the pipe server started, which is where `could not reach the core pipe for pid ...` came from. The engine now runs degraded: the workspace connects, and every execute answers `{ok:false,error:"core init failed: ..."}` with the real reason (also in Diagnose as `init_error`).
- The bare-target manual-map test prints the target's own `caesium-<pid>.log` when the pipe never opens, so a red CI run names the real cause instead of a bare timeout.

## What 0.52.4 changes

- **The stub pool is 3x larger (24,576 stubs, 256 KB).** On Windows builds where `bcrypt.dll` imports `api-ms-win-service-private-l1-1-0.dll!I_QueryTagInformation`, mapping `winhttp` and `bcrypt` with their dependency tree overflowed the old 8,192-slot pool and died with `cannot write a stub`. That is fixed.
- **Already-loaded dependencies use their real base** instead of a second mapped copy.
- **Proof:** the bare static-CRT test target (only `kernel32` imported, like Roblox for the CRT and winhttp) receives the core and answers through the pipe; `test-inject` 22/22, `ctest` 4/4.

## What 0.52.0 changes

- **Manual map now injects into the real Roblox Player.** The 0.44-0.51 line died on `cannot resolve MSVCP140.dll!Query_perf_counter ... cannot write a stub` and on `winhttp.dll -> safe stub (fail closed)`: the stub pool was capped at 96 entries and the C++ runtime DLLs were not in the map allow-list.
- **Every import resolves for real before the image is written.** Modules missing from the target (`MSVCP140.dll`, `VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`, `ucrtbase.dll`, `winhttp.dll`, `bcrypt.dll` and their dependencies) are mapped from their System32 PE (relocations, delay-load imports, recursive imports, exports by RVA). Modules already in the target use base + RVA from the module list / PEB.
- **Loader-only DllMain paths work in mapped modules:** `LdrDisableThreadCalloutsForDll` succeeds, `GetModuleHandleExW(self)` answers the mapped base, and dependency DLLs of winhttp are mapped for exports only.
- **Clear next-line diagnostics:** a mapped module that refuses DllMain or kills the target is named in the error instead of a bare `cannot write a stub`.
- **Proof:** the new `inject-target-bare.exe` test target (static CRT, only `kernel32` imported - the same as Roblox for the CRT and winhttp) receives the core and answers through the pipe; `test-inject` 22/22, `ctest` 4/4.

## What 0.51.0 changes

- **sUNC debug helpers are real now.** `debug.getstack(level, index)` returns the line (`index 0`) or a stack slot of the running frame, `debug.setstack(level, index, value)` writes one back, and `getscriptfromthread(thread)` returns the script a coroutine runs when it comes from `getscriptclosure(script)`.
- Scripts compile with line info, so stack lines are non-zero. `getnamecallmethod()` still returns nil and `docs/SUNC.md` says so.

## What 0.50.0 changes

- **Manual map handles `winhttp.dll`, `msvcrt.dll` and `advapi32.dll` in a protected target.** The System32 PE mapping from 0.48.0 now also runs for the CRT and security DLLs (`msvcrt!wcsstr` was the last stubbed call that crashed the core), resolves exports by RVA from a local instance, and maps modules recursively when a mapped DLL imports another missing one. `inject-target` in the test suite now loads `advapi32` and `msvcrt` like a normal desktop process and the manual-map test maps `winhttp` from System32.
- **Opt-in import trace:** `CAESIUM_MAP_TRACE=1` prints one line per import (`winhttp.dll!WinHttpAddRequestHeaders -> mapped from System32 ...`), and a clear diagnostic is logged when the manual-mapped core pipe does not appear.
- **Manual map never aborts on a missing DLL and never asks the game to load it.** `winhttp.dll`, `advapi32.dll`, `sechost.dll`, `rpcrt4.dll`, `msvcrt.dll` and the other system DLLs missing from the target are mapped from their System32 PE (relocations, imports resolved recursively, DllMain run); their exports resolve by RVA from a local instance. `bcrypt.dll` keeps safe CNG stubs; UI stacks (`user32`, `gdi32`) and any module that cannot be mapped keep a safe stub. `CAESIUM_MAP_TRACE=1` prints how every import resolved, and the same trace rides in the attach error so the next real line is visible.
- **Mandatory update.** Caesium checks at open and every 10 minutes, on focus regain, downloads the newer release, verifies its SHA-256, installs over the running exe and restarts by itself. If a newer version exists (or the cached answer is newer than this build), inject and sandbox are locked until the update is installed, and the short changelog shows in the update modal.
- **Instance explorer** (sidebar `explorer`): services and children of the attached game with class names, a live filter, refresh, selection path and `insert` (inserts the path into the active tab, or copies it if no tab is open).
- **Problems tab** (sidebar `problems`): dedicated list of warnings and errors from the output log with counts, timestamp, level, click a row to jump to that line, copy and clear. The console `problems N` chip stays as the quick filter.
- **Lighter on weak PCs:** no extra pollers; the explorer is event-driven, the update check still runs at most once per 10 minutes, animations stay short (160-200 ms) and respect reduce-motion.
- Renders regenerated at 1920, 1440 and 390.

## What 0.47.0 changes

- **Manual map resolves `bcrypt.dll` without `LoadLibraryW`.** The mapper no longer asks the target to load `bcrypt.dll` (Hyperion refuses it through its `LdrLoadDll` hook). It reads the target's loaded modules from the module snapshot or the PEB loader lists (`PEB->Ldr`), resolves the exports there with the base delta, maps `api-ms-win-crt-*` imports through the target `ucrtbase.dll`, and when `bcrypt.dll` is absent it writes safe stubs: cleanup calls are `STATUS_SUCCESS` no-ops, hashing calls fail closed. `bcrypt.dll` and `ncrypt.dll` are never loaded with `LoadLibraryW` in the target. A failed map includes a trace line per module so the next real error is visible in the attach status.
- **Update install is one click and retries the copy.** `install and restart` waits for the old process to exit, copies the verified `caesium.exe` over it (25 tries, 2 s apart) and restarts; settings stay in `%APPDATA%\Caesium`.
- **`--render` never attaches** to a running game.

## What 0.45.0 changes

- **Go to matching bracket (`Ctrl+B`).** Places the cursor on the partner of the `()`, `[]` or `{}` bracket at or just before the cursor, in both directions. The pure helper `cae::brackets::match` (`src/common/brackets.*`) tracks nesting and skips Lua strings and comments (`'...'`, `"..."`, `[[...]]`, `[=[...]=]`, `--`, `--[[...]]`, `--[=[...]=]`), so quoted brackets never count; unbalanced, mismatched or non-code brackets show a toast instead of moving. Reachable from the editor right-click menu, the command palette and the F1 shortcuts sheet.
- **Tests.** Three new `test-common` cases cover nesting and both directions, strings/comments/escapes and the unmatched/mismatched errors.

## What 0.44.0 changes

- **Injector survives longer against Hyperion.** New strategy chain in auto mode: `LoadLibraryW` (with unload retry) → manual map → manual map with Roblox watcher threads suspended (`src/inject/hyperion_guard.*`, `CAESIUM_INJECT_MODE=manual-suspend` forces the last one). After `DllMain`, a 180 ms guard check uses `VirtualQueryEx` to detect whether the game marked the mapped image `NO_ACCESS`/`PAGE_GUARD` and fails with `the mapped image was marked NO_ACCESS by the game after DllMain (guard 0x001, Hyperion page guard)` so auto-attach can retry. Import resolution falls back to the full local module path and `System32\<module>` when a bare `LoadLibraryW` is refused. A bounded `VirtualQueryEx` walk counts images, private executable, no-access and guard pages for diagnostics; watcher threads are found via `NtQueryInformationThread` start address inside `RobloxPlayerBeta.dll/.exe`/Hyperion modules. `test-inject` is 19/19. `docs/AC_RESEARCH.md` records the sources (thorioum, wearedevs, senator-exctr, Isaeva/PoolParty) and the next steps (small loader DLL, script context) — **not verified against live Roblox**.
- **UI redesign.** Deep ink-black-blue palette with three surface steps and an electric mint accent (`src/ui/theme.cpp`), 58 px topbar with accent glass wash, 284 px script rail with 32/28 px rows and clipped session text, a 3x3 tool tile grid with real vector icons and lit toggles, and a `problems` chip in the console header that filters warnings/errors (collapses on narrow widths). Single version pill, no doubled name. 186 renders regenerated.
- **Renders regenerated** with the 0.44.0 build.

## What 0.43.0 changes

- **Auto-update actually runs while the app is open.** The updater used to check once at startup and then trust a 6-hour cache, so a release published while 0.40.0 was open never showed up. It now checks every 10 minutes, re-checks (throttled to once a minute) when the window regains focus, and the cache window equals the check interval (10 minutes) so a fresh release is never hidden. The update chip also appears on a failed check (`update error`) so the panel with `check now` stays reachable.
- **Cache parsing is null-safe** (`checked_at` missing no longer dereferences a null node).
- **Tests**: `test-portable` covers the periodic and focus schedule.
- **Renders regenerated** with the 0.43.0 build.

## What 0.42.0 changes

- **Manual-mapping injector** for the case where Hyperion unloads a `LoadLibraryW`-loaded DLL: PE32+ mapping, relocations, imports resolved inside the target, TLS callbacks and `DllMain`, with an automatic fallback and a live pipe + script test against the test target. Not verified against real Roblox.
- **Sandbox globals**: `HttpPost`/`game:HttpPost`/`request POST`, the `rconsole*` family, and `__caesium_sunc_report()` with `runtime.sunc` in diagnostics (81 of 81 documented names callable in the sandbox; the official test still must run in Roblox).
- **UI**: window opacity setting, command palette quick actions, tab close menus.
- **Renders regenerated** with the 0.42.0 build.

## What 0.41.0 changes

- **The player bridge reads Roblox memory with the live offsets.** It follows FakeDataModel -> RealDataModel -> DataModel -> Players -> LocalPlayer and reads PlaceId, GameId, DataModel and LocalPlayer with sanity checks; diagnostics refresh the read while in Player mode. See `docs/ATTACH_RESEARCH.md` for the Hyperion status.
- **Injector retries when the client unloads the DLL** right after accepting it (up to 3 attempts).
- **F1 shortcuts sheet** (also the `?` chip and Settings > tools), glass topbar/session highlights, attach spinner and `docs/FEATURES.md` gap list against Potassium, Wave, Solara, Delta and Swift.
- **Renders regenerated** with the 0.41.0 build.

## What 0.40.0 changes

- **Offsets are used, not just downloaded.** The player bridge now resolves the nine instance fields it reads (PlaceId, GameId, LocalPlayer, ChildrenStart/End, Parent, Name, CurrentCamera, RealDataModel) from the live offsets table for the installed build and refuses to attach when any is missing.
- **Offsets state in the status bar** (`offsets: version-<hash> from rbxoffsets (1520)`, amber when unavailable).
- **Renders regenerated** with the 0.40.0 build.

## What 0.39.0 changes

- **In-game detection works with Fishstrap, Bloxstrap and the normal client.** A bare exe launch is no longer treated as the home screen, launcher/installer logs are ignored, and teleport disconnects do not flip the state to home. `caesium.exe --probe-state` prints the live detector state without opening a window.
- **Live offsets per Roblox build.** Caesium reads the installed `version-<hash>`, fetches offsets from rbxoffsets.com (exopanda.com fallback), caches them with a SHA-256 and refuses to run when the build has no published offsets. See `docs/OFFSETS.md`.
- **Renders regenerated** with the 0.39.0 build.

## What 0.38.0 changes

- **Single logo and name.** The topbar drops the repeated logo tile and big wordmark; the Windows title bar keeps the icon and "Caesium" and a discreet `v0.38.0` pill sits at the left. Fixes the doubled Caesium header Ezur reported on 0.37.0.
- **Renders regenerated** with the 0.38.0 build at every resolution.

## What 0.37.0 changes

- **Status bar never says "sandbox" while a game is running.** When a loaded game is detected the bar shows `game detected - press attach`; while the attach handshake runs it shows the live amber wait line (`attaching ...` / `waiting for core Ns`) instead of `disconnected - F5 runs in the sandbox`. The sandbox hint stays only when no game is loaded.
- **In-game detection fix (0.36.x).** A running place is never read as the home screen: workspace + LocalPlayer + a loaded place win over home GUI; auto-attach retries when the place loads.
- **Renders regenerated** with the 0.37.0 build (the committed 0.36.0 frames still showed the v0.35.0 pill).

## What 0.36.0 changes

- **Full workspace redesign.** Thin topbar with the RGB cycle chip and settings gear, script rail with search, status card, tool grid and filter chips (advanced), editor tabs with accent underline, a cleaner output console with counts and coloured level dots, and a status strip with state dot and version pill. Every icon is drawn in code; hover motion is eased over 160 ms and stops with reduce motion.
- **All renders regenerated** at 1920x1080, 1440x900, 1366x768, 1280x720, 1024x768 and 390x844.
- **Not verified here:** attach against a live Roblox Player session; the handshake tests (`test-inject`, `test-common`, `test-core-e2e`) cover the pipe path.

## Quickstart

1. Download `caesium-0.87.0-setup.exe` from the [latest release](https://github.com/ezurinho/caesium/releases/latest) and run it: it installs to `%LOCALAPPDATA%\Caesium`, adds a Start Menu shortcut and opens the app. Prefer a portable copy? Download `caesium.exe`, `caesium-core.dll` and the zip and keep the exe and the DLL in one folder.
2. Run `caesium.exe --sandbox` to open the workspace with the in-process Luau runtime attached, or press **Open sandbox**.
3. Press **F5** to run the active tab. `Ctrl+T` opens a tab, `Ctrl+P` opens the command palette, `Ctrl+F` finds in the file.
4. For the Player route, start Roblox, join a game, press **Attach Roblox**, then **Diagnose**. If Roblox is open on its home screen, Caesium says so and waits for a game.

Build from source, tests and release steps: [docs/BUILD.md](docs/BUILD.md).

## What works today

- **Simple / Advanced**: a segmented switch sits in the header. Simple (default) keeps the editor, run controls, console and status bar; Advanced adds the sidebar with session, scripts, output filters and tools. The choice is saved in `settings.json`.
- **Logo and icon**: `scripts/make-icon.py` draws the mark into `assets/caesium.ico` (7 frames, 16 to 256 px). The icon is embedded in `caesium.exe` and used for the title bar, taskbar, Alt-Tab and the Start Menu shortcut.
- **Roblox Player detection**: the picker lists every `RobloxPlayerBeta.exe` and `RobloxPlayer.exe` process, marks a player whose access is denied instead of hiding it, and shows `Roblox Player is not running - open RobloxPlayerBeta.exe first` when none is open.
- **Workspace**: tabbed editor with Luau syntax highlighting, swappable themes, a filterable timestamped console, an attach pill that detaches on click, running/finished status, open/save, drag-and-drop file opening, an editor context menu, a find bar, a command palette, and a draggable console split. Tabs, the active tab, the theme and the console height persist in `%APPDATA%\Caesium`, so a restart comes back where it left off.
- **Completion popup**: `Ctrl+Space` opens a filterable list at the cursor with snippets, keywords, globals, executor helpers and members after `game:`, `task.`, `Instance.`, `string.`, `table.`, `math.` and `os.`. Enter or a double click inserts the text and replaces the prefix; Esc closes.
- **Lint before F5**: bare `wait()`, `spawn()` and `delay()` calls print a console warning with the line and the `task.*` replacement; lines over 120 characters warn too. Comments and strings are skipped and the script still runs.
- **Profiles**: `caesium.exe --profile work` opens a window with its own settings and tabs under `%APPDATA%\Caesium\profiles\work`, so two profiles run side by side; a name with a space or a slash falls back to the default folder.
- **Sandbox**: the core links Luau 0.750 and runs scripts in this process. `print`, `warn`, `task.wait/spawn/defer/delay`, `getgenv`, `getrenv`, `getidentity`, `setidentity`, `identifyexecutor`, `loadstring`, `HttpGet`, `request`, `checkcaller`, `islclosure`, `newcclosure`, `setclipboard`, `tick`, `rconsoleprint/info/warn/err/clear`, a `game`/`workspace`/`Players` stub and a workspace-scoped file API (`writefile`, `appendfile`, `readfile`, `isfile`, `isfolder`, `listfiles`, `makefolder`, `delfile`, `delfolder`, `loadfile`, `dofile`) are implemented and covered by the end-to-end test. `Instance.new` creates objects that track `Parent`, `GetChildren`, `GetDescendants`, `FindFirstChild`, `FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `FindFirstAncestor`, `FindFirstAncestorOfClass`, `FindFirstAncestorWhichIsA`, `IsDescendantOf`, `IsAncestorOf`, `ClearAllChildren`, `GetFullName`, `IsA` and `Destroy`.
- **Executor helpers (UNC names)**: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `isreadonly` / `setreadonly` (a readonly instance refuses writes with an error), `gethui`, `getcallingscript`, `queue_on_teleport` / `getqueuedscripts`, `setfpscap` / `getfpscap` and `firetouchinterest`.
- **Instance signals**: `Changed`, `GetPropertyChangedSignal(name)`, `ChildAdded`, `ChildRemoved`, `AncestryChanged` and `Destroying` fire from every write and parent move; `Connect`, `Once` and `Disconnect` work on every signal, and `Instance.new("BindableEvent")` exposes an `Event` signal. `GetAttribute` / `SetAttribute` store attributes on the instance, `GetAttributes` copies them out and `GetAttributeChangedSignal(name)` fires on every attribute write.
- **Attach**: the workspace injects `caesium-core.dll` with `OpenProcess` + `VirtualAllocEx` + `CreateRemoteThread(LoadLibraryW)`, then speaks a length-prefixed pipe protocol. A test injects into a real helper process, runs Luau and reads the result.
- **Player diagnostics**: when `RobloxPlayerBeta.dll` is present, the core loads `caesium-signatures.json`, scans the module for every pattern and resolves its pointer chain with guarded reads. The resolved table is returned by **Diagnose**.
- **Updates**: **Updates** shows installed, latest and published versions, the release notes, **check now**, **download update** and **install and restart**. The launch check uses a six-hour cache; a click always asks. A download is verified against the release's `SHA256SUMS.txt` before it is staged, and the installer waits for the app to exit before replacing the exe.

## What it does not do yet

Caesium does not execute Luau inside Roblox. The Player bridge resolves signatures and reports them; it deliberately does not call Roblox's script context. An executor needs that final step, and this build does not pretend to have it. Read [docs/limitations.md](docs/limitations.md) before installing anything.

## Install

1. Run `caesium-0.69.0-setup.exe` from the latest release. It installs per user into `%LOCALAPPDATA%\Caesium`, adds a Start Menu shortcut and a per-user uninstall entry, and opens the app. `setup.exe /Q` installs silently without launching, and `uninstall.cmd` in the install folder removes everything. From a source checkout, `pwsh -File scripts/make-installer.ps1 -Verify` builds `dist/caesium-<version>-setup.exe` with the IExpress packer included in Windows and checks the silent install/uninstall. The zip route still works: keep `caesium.exe` and `caesium-core.dll` in one folder.
2. Run `caesium.exe`. **Open sandbox** attaches to the in-process Luau runtime, so you can edit and run scripts immediately. `caesium.exe --sandbox` does the same at startup.
3. For the Player route, start Roblox, press **Attach Roblox**, then **Diagnose** to see which signatures resolved.

Shortcuts: **F5** runs the active tab, **Ctrl+Shift+F** finds in all tabs, **Ctrl+Alt+S** saves as, **Ctrl+T** opens a tab, **Ctrl+W** closes it, **Ctrl+S** saves, **Ctrl+F** opens find, **Ctrl+H** opens find and replace, **F3**/**Shift+F3** step matches, **Ctrl+G** goes to a line, **Ctrl+F2** toggles a bookmark, **F2**/**Shift+F2** step bookmarks, **Ctrl+Shift+O** lists the file's functions, **Ctrl+Shift+U** uppercases, **Ctrl+Shift+L** lowercases, **Ctrl+Shift+I** inverts case, **Ctrl+D** duplicates the line, **Ctrl+/** toggles a line comment, **Ctrl+B** jumps to the matching bracket, **Alt+Up**/**Alt+Down** move the selected lines, **Ctrl+]**/**Ctrl+[** indent and outdent them, **Ctrl+=**/**Ctrl+-**/**Ctrl+0** zoom the editor font, **Ctrl+P** opens the command palette, **Ctrl+Tab**/**Ctrl+Shift+Tab** cycle tabs, **Ctrl+Shift+S** attaches the sandbox, **Ctrl+Shift+R** attaches Roblox, **Insert** minimizes the window.

## Interface

- **Chrome**: process picker, Attach and Sandbox, a session pill with the pid that doubles as detach, the update chip (hover shows the first line of the release notes) and the theme picker.
- **Sidebar**: session card with the core version, the tab list, console filters (print / warn / error / app), copy and clear.
- **Editor**: per-tab undo, Lua syntax colours, error markers on the line the compiler reports, a right-click menu (cut/copy/paste, undo/redo, find, run, whitespace glyphs), a draggable splitter above the console.
- **Find and replace bar**: Ctrl+F opens it over the editor, Ctrl+H focuses the replace field; Enter/F3 jumps to the next match, Shift+F3 goes back, Aa toggles case, Esc closes it. The bar counts matches as you type. `replace` swaps the current or next match and selects the inserted text; `all` replaces every match and reports how many. Empty searches do nothing.
- **Bookmarks**: `Ctrl+F2` (right-click menu or palette) marks the cursor line, tinting it with the theme accent; `F2` / `Shift+F2` jump to the next and previous bookmark (wrapping), `clear bookmarks` drops them, and the status bar shows `bm N`. Bookmarks persist per tab in `tabs.json` and every one shows in the palette as `bm tab:line` with a line preview.
- **Function outline**: `Ctrl+Shift+O` opens the palette on the `fn ` rows, listing every function definition in the active tab (`local function`, `function`, `a.b.c`, `obj:method`, `x = function`). Enter jumps to the definition; comments and long comments are skipped.
- **Go to line**: Ctrl+G opens a small box; type a line (`12` or `:12`) and Enter moves the cursor there. Out-of-range numbers clamp to the last line; other text shows the valid range.
- **Duplicate line**: Ctrl+D (right-click menu or palette) copies the cursor line below itself and keeps the column; the last line without a newline works.
- **Toggle comment**: Ctrl+/ (right-click menu or palette) adds `-- ` to every selected line or removes it; blank lines are skipped, already-commented lines are not doubled, and the selection follows the edit.
- **Sort, dedupe and trim**: `sort lines a-z`, `sort lines z-a`, `sort lines by length`, `remove duplicate lines` and `trim trailing whitespace` (right-click menu or palette) act on the lines the selection touches, or on the whole file when nothing is selected. Nothing outside the block moves, the final newline is preserved, sorts are stable, duplicate removal keeps the first occurrence, and the length sort ignores the CR of CRLF lines.
- **Case conversion**: `uppercase` (`Ctrl+Shift+U`), `lowercase` (`Ctrl+Shift+L`), `title case`, `sentence case` and `invert case` (`Ctrl+Shift+I`) in the editor right-click menu and the palette act on the selection, or on the whole document when nothing is selected. Only ASCII letters change so UTF-8 and line endings keep their bytes; each conversion records an edit-history entry and `repeat` applies it again.
- **Document statistics**: `document statistics...` in the palette or the editor right-click menu opens a read-only panel for the active tab: lines, words, characters (with and without spaces), bytes, blank lines, longest line with its line number, average line length and non-ASCII character count.
- **Move and indent**: `move lines up` (`Alt+Up`), `move lines down` (`Alt+Down`), `indent lines` (`Ctrl+]`) and `outdent lines` (`Ctrl+[`) act on the lines the selection touches, or on the cursor line when nothing is selected. A move swaps the block with the neighbouring line and does nothing at the top (or bottom) of the file; indent adds one 4-space step to the non-blank lines and outdent removes up to 4 leading spaces or one tab. The selection and the cursor column follow the text, and the trailing newline stays put.
- **Status bar**: shows the cursor position (`ln 12, col 5`), selection size (`sel N`), session state, shortcut hint and version.
- **Typing helpers**: Enter after `then`/`do`/`function(...)`/`else`/`repeat` or an opening bracket adds one 4-space indent; `( [ { ' "` auto-close with the cursor inside; typing a closer already at the cursor skips over it; Backspace on an empty pair removes both.
- **Auto-execute**: `.lua`/`.luau` files in `%APPDATA%\Caesium\autoexec` run in name order when the sandbox attaches (256 KiB per file, 32 files max), each logged as `autoexec · name`. Toggle `autoexec on/off` in the sidebar row or the palette.
- **Font zoom and settings**: `Ctrl+=` / `Ctrl+-` / `Ctrl+0` set the editor font (12–28 px, saved). Palette rows `export settings` and `import settings` write and read `workspace/caesium-settings.json` with validation errors on bad files.
- **Workspace scripts**: the sidebar lists the `.lua`/`.luau` files under `%APPDATA%\Caesium\workspace` with a count; click one to open it.
- **Recent files**: every opened file is remembered (eight newest, deduplicated). The palette lists them under the search as `recent · path`; a moved file is dropped with a clear error. Stored in `settings.json`.
- **Find in all tabs**: Ctrl+Shift+F (or the `find in all tabs` palette row) scans every open tab, shows `tab:line:column` with a preview of the matching line, and Enter or a double click opens that tab at the match. `Aa` toggles case folding, arrows move the selection, the list stops at 300 matches and the status reads `N matches in M tabs`.
- **Bookmarks and outline**: the editor right-click menu and the palette carry `toggle bookmark` (`Ctrl+F2`), `next bookmark` (`F2`), `previous bookmark` (`Shift+F2`), `clear bookmarks` and `functions in file` (`Ctrl+Shift+O`).
- **Workspace presets**: the sidebar `presets · N` button or `workspace presets...` in the palette saves the current theme, zoom, console height, autoexec flag and saved tab paths under a name, applies one with a click and deletes it. Presets persist in `presets.json`, show in the palette as `apply preset: <name>`, and `export presets` / `import presets` use `workspace/caesium-presets.json`.
- **Run queue**: right click a workspace script and choose `queue for run`, or use `queue workspace scripts`, to run scripts one after another in the attached core.
- **Edit history**: the sidebar `history · N` button or `edit history...` in the palette lists the last 40 conversions (sort, dedupe, trim, line endings, final newline, comment toggle, replace all) with bytes before and after, delta, duration and local time. Each row has `repeat`, which applies the same conversion to the active tab and records a fresh entry; `clear edit history` empties it. History persists in `history.json` (40 entries max). The status bar shows `queue N/M · name`; failures are recorded and the queue continues; `clear run queue` drops the list.
- **Command palette**: Ctrl+P lists actions (run, save, attach, find, clear console, copy and save output, next/previous tab), recent files, open tabs, every function of the active tab (`fn name`), every bookmark (`bm tab:line`) and every script under `%APPDATA%\Caesium\workspace`; type to filter, arrows to move, Enter to run. Long rows cut the path from the front with `...` and never overlap the label.

![The command palette filtering commands and workspace files](docs/palette.png)
- **Drag and drop**: dropping `.lua`/`.luau`/text files on the window opens them as tabs.
- **Themes**: caesium, carbon (default), midnight, rgb and daylight. The rgb skin cycles its accent, buttons, borders, selection and editor identifiers through the hue circle every 9 seconds; Appearance has a `reduce motion` checkbox that holds the hue still. The whole workspace follows, including the editor palette, and the choice survives a restart.
- **Console**: timestamps, level colours, follow-scroll, counts for warnings and errors. `save` writes `workspace/output-YYYYMMDD-HHMMSS.txt` with the same `[level] text` lines as `copy output`.

## Scripts

`scripts/` holds five runnable examples: `hello.lua` (print, identity), `tasks.lua` (spawn/defer/delay ordering), `instance.lua` (game, Players and a parented Instance), `http.lua` (`HttpGet` behind identity 7) and `files.lua` (workspace file API, `loadfile`/`dofile`, `rconsole*`, `request`). Each one is exercised by the core test.

The same runtime is available from the command line, which is useful in CI or when the UI is not needed:

```bat
caesium-sandbox scripts\hello.lua
caesium-sandbox scripts\http.lua
caesium-sandbox --diagnose
```

It loads `caesium-core.dll`, starts the pipe, prints every `print`/`warn` line and exits non-zero when the script fails.

## Build

Requirements: Visual Studio 2022 or newer with the C++ desktop workload, CMake 3.24+, and a network connection on the first configure (Luau, Dear ImGui and the syntax editor are fetched and pinned).

```bat
cmake -S . -B build -DCAESIUM_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Outputs land in `build\bin\Release`:

- `caesium.exe` — the workspace.
- `caesium-core.dll` — the injected core.
- `caesium-sandbox.exe` — the headless script runner.
- `test-common.exe`, `test-core-e2e.exe`, `test-inject.exe` — the suites.

## Tests

- `common`: JSON, framing across one-byte reads, versions, SHA-256 vectors, signature scanning, named pipes, the edit operations (duplicate line, toggle comment, line sorting, trailing-whitespace trimming, line moving, indent and outdent, typing helpers).
- `core-e2e`: loads the real DLL, connects to its pipe, runs Luau, checks `print`, `task.spawn`, `task.defer`, `Instance.new` with parent/children semantics, a compile error, the file API (`writefile`/`appendfile`/`readfile`/`listfiles`/`loadfile`/`delfile`/`delfolder` and the path-escape guards), `rconsole*`, the `request` method/identity gates, the `HttpGet` identity gate, the instance helpers (`FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `IsDescendantOf`, `IsAncestorOf`, `FindFirstAncestor`, `FindFirstAncestorOfClass`, `FindFirstAncestorWhichIsA`, `GetAttributeChangedSignal`, `GetAttributes`, `ClearAllChildren`) and diagnostics.
- `inject`: starts a helper process, injects the core, confirms the module is listed, refuses a second injection, runs a script over the pipe and reads the output.

## Updates

The **Updates** window shows the installed version, the latest release, when the last check ran and whether the answer came from the six-hour cache. **Check now** ignores the cache. **Download update** fetches `caesium.exe`, hashes it and compares the digest with `SHA256SUMS.txt`; a mismatch deletes the staged file and shows both values. **Install and restart** writes a small script that waits for this process to exit, copies the verified exe over the current one and relaunches it. Nothing downloads without a click; the launch check only reads the release feed.

## Layout

```
src/common   JSON, frames, pipe, HTTP, SHA-256, signatures, paths
src/core     injected DLL: engine, Luau sandbox, Player signature resolver
src/inject   process discovery and LoadLibrary injection
src/sandbox  caesium-sandbox.exe, the headless script runner
src/ui       workspace: chrome, sidebar, tabs, themes, console, updates
scripts      runnable Luau examples for the sandbox
tests        unit, core end-to-end, injector end-to-end
```

## License

MIT. See [LICENSE](LICENSE).
