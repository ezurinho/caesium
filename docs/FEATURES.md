# Caesium features and the gaps left

What Caesium ships in the workspace, how it compares with the executors people
pay for, and the ordered list of gaps. Facts about other products come from
public listings checked on 2026-12-19; they are not measured here. Where a
number is unknown it says unknown. The honest limits of the attach path live in
`docs/ATTACH_RESEARCH.md`, `docs/SUNC.md` and `docs/OFFSETS.md`.

## 0.132.0 - Sharper repo agent checks and time-aware learning

- Observation (`observe`): 18 checks now, adding `doc_paths` (every backticked repo path in `README.md` and `docs/*.md` outside fenced code that starts with `src/`, `docs/`, `scripts/`, `tests/`, `.github/` or `portable/` and ends with a known extension must exist; 215 in this repo). `run_checks` times every check; the observation and its JSON carry `check_times` (name -> ms) next to `slowest_check` and `slowest_check_ms`.
- Decision rules (`decide`): `fix_docs_paths` (base 0.74) emits one candidate per file with broken paths. `recent_rate`, `context_recent_rate` and `learned_rate` are time-aware: each history row weighs `0.5^(age / kRecencyHalfLifeSeconds)` with a three-day half-life, so a fresh loss lowers the score more than an old one.
- Actions (`act`): new `fix_docs_paths` rewrites a broken path to the repo-relative path of the one file with the same basename; otherwise it reports `cannot resolve` honestly. Idempotent and dry-run safe.
- Learning (`learn`, `agent-memory.json`): `last_observation` now keeps `slowest_check` and `slowest_check_ms`; old memory files without them load cleanly. `--agent-status` and the panel observation line show the slowest check.
- Tests: `test-portable` 84/84 adds `agent_doc_paths_check_and_fix`, `agent_time_aware_recency` and `agent_check_times_and_slowest_in_memory`; `test-ui` 184/184; `test-common` 112/112, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.
- Renders: not refreshed this round because a game was running on the PC during the release window; the 588 renders from 0.131.0 stay in place.

## 0.131.0 - Sharper and faster repo agent

- Observation (`observe`): 17 checks now, adding `docs_anchors` (every markdown anchor in README and docs resolves to a heading slug in the same file or the linked file; GitHub-style lowercase slugs, `-1` suffixes for duplicate headings, fenced code skipped), `release_inputs` (installer scripts, updater, signatures, licence, README, limitations and at least one `scripts/*.lua` exist and are not empty) and `render_refs` (every `-name` capture listed in the render paragraph of `docs/BUILD.md` has a PNG in `docs/renders`). The English scan now reads through the same shared file cache as the other checks, and the observation and its JSON record the slowest check (`slowest_check`, `slowest_check_ms`).
- Decision rules (`decide`): `fix_docs_anchors` (base 0.76) emits one candidate per broken file. `learned_rate` is multiplied by `streak_factor` (1.0 with no failures, 0.92 after one, 0.84 after two or more). The explore factor after a cooldown shrinks with the failure count: `explore_factor(2) = 0.6`, `explore_factor(3) = 0.48`, `explore_factor(4+) = 0.384`. Every fifth cycle (`kExploreEveryCycles = 5`), when the top action has confidence >= 0.75 and the second candidate scores at least 70% of the top score, the close second action is marked `explore` and tried first.
- Actions (`act`): new `fix_docs_anchors` rewrites a broken anchor to the exact heading slug when a heading matches ignoring case and is unique; otherwise it reports `cannot resolve` honestly. Idempotent and dry-run safe.
- Learning (`learn`, `agent-memory.json`): `streak_factor`, `explore_factor` and `blocked_failures` are public helpers; the memory schema is unchanged and old files load fine.
- Tests: `test-portable` 81/81 adds `agent_docs_anchors_check_and_fix`, `agent_release_inputs_render_refs_and_slowest_check` and `agent_streak_penalty_and_close_second_explore`; `test-ui` 184/184; `test-common` 112/112, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.
- Renders: refreshed the 588 hidden renders at six sizes, including `-agent` and `-agentlight`.

## 0.130.0 - Sharper repo agent checks and learning

- Observation (`observe`): 14 checks now, adding `readme_flags` (every `--agent-*` flag in `src/ui/main.cpp` is listed in the README command block) and `workflows_pinned` (every `uses:` is pinned to a 40-hex commit SHA and each workflow has a `permissions:` block). The observation records the git branch and short commit read from `.git` (no subprocess) as `git`, plus `duration_ms`.
- Decision rules (`decide`): `clear_stale_blocks` (base 0.45) runs when a blocked action's check passes, ahead of `verify_repo` (base 0.25); `fix_readme_flags` (base 0.72) runs when a CLI flag is missing from the README.
- Actions (`act`): new `fix_readme_flags` inserts the missing flag lines in the README command block; new `clear_stale_blocks` removes blocked entries whose mapped check now passes. Both are idempotent and support `dry_run`.
- Learning (`learn`, `agent-memory.json`): `learned_rate` blends the Laplace kind rate (0.35), a recency-weighted kind rate over the last 12 outcomes (0.20), the Laplace context rate (0.30) and a recency-weighted context rate over the last 12 outcomes of that pair (0.15). A block's cooldown doubles for each failure past the second (6 h, 12 h, 24 h, 48 h cap); `--agent-cooldown <sec>` overrides the base. Memory now stores `cycles` and `last_observation` (version, checks, passed, failed, duration_ms, top), updated on every real cycle.
- Status: `status()`, `status_json`, `--agent-status` and the Repo agent panel show the learned rate per kind, the cycle count and the last observation line; the `memory` check is sharper (valid `retry_after`, context tries within kind tries, history rows complete).
- Tests: `test-portable` 78/78 adds `agent_readme_flags_check_and_fix`, `agent_workflows_pinned_and_sharper_memory_check`, `agent_stale_blocks_and_idle_cycle` and `agent_backoff_context_recency_and_git_head`; `test-ui` 184/184; `test-common` 112/112, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.
- Renders: refreshed the 588 hidden renders at six sizes, including `-agent` and `-agentlight`.

## 0.129.0 - Repo agent learns faster

- Observation (`observe`): 12 checks now, adding `docs_links` (relative markdown links in README, `docs/*.md` and `docs/research/*.md` resolve and use `/`). One shared file cache reads README, CMakeLists, BUILD and docs once per observation, memory is read once, and the observation and its JSON carry `duration_ms`.
- Decision rules (`decide`): `score = base * (0.25 + 0.75 * learned_rate(kind, context))`. `learned_rate` blends the Laplace kind rate (0.40), a recency-weighted rate over the last 12 outcomes with 0.75 decay (0.25) and the context rate (0.35); with no history or context data it equals `kind_rate`, so the shared contract formula holds. `fix_docs_links` rules (base 0.78) emit one candidate per broken file, so context rates and blocks are per file.
- Actions (`act`): new `fix_docs_links` repairs a broken relative link when its basename matches one file in the repo and turns `\` into `/`; it returns `cannot resolve` when no unique match exists. `fix_docs_index` now also sorts the README round list, drops duplicates and fills empty descriptions from the doc heading while keeping hand-written descriptions. Every action stays idempotent and supports `dry_run`.
- Learning (`learn`, `agent-memory.json`): `stats` and `contexts` (kind -> context) store wins, losses, tries, `streak` and last; a failure raises the streak, a success resets it. Two failures in a row for `(kind, context)` add a blocked entry with `retry_after` (six-hour cooldown); a success clears the block. After the cooldown the blocked action comes back once as an explore candidate with a 0.6 score factor; a failed retry refreshes the block and raises failures. Old memory files without `contexts` rebuild context stats from history on the next outcome.
- Status: `status()` and `status_json` include `contexts` and per-kind `confidence` (`tries / (tries + 2)`), `streak` and `rate`; `--agent-status` prints rate, confidence, streak, context rows and blocked retry times. The Repo agent panel shows confidence and streak per kind, context rows and the blocked retry time.
- Tests: `test-portable` 74/74 adds `agent_docs_links_check_and_fix`, `agent_docs_index_order_duplicates_and_descriptions`, `agent_context_recency_and_confidence` and `agent_cooldown_explore_and_blocked_fallback`; `test-ui` 184/184 updates `agent_panel_formats_status_rows`; `test-common` 112/112, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.
- Renders: refreshed the 588 hidden renders at six sizes, including `-agent` and `-agentlight` with the new learning rows.

## 0.128.0 - Repo agent

- Repo agent core (`src/agent.hpp`, `src/agent.cpp`, `cae::agent`): `observe`, `decide`, `act`, `learn`, `run_cycle`, `status`, memory load/save, `reset_memory` and JSON output. No LLM and no network. The same shared interface as the other ezurinho repos, adapted to C++.
- Observation (`observe`): `version` (CMakeLists version), `tests` (light check counts: total, passed, failed, skipped, command `repo checks`), `checks` (11 real checks: `version_consistency`, `readme_truth`, `render_count`, `docs_index`, `english`, `signatures`, `fixtures`, `settings`, `memory`, `ci_workflows`, `deps_pinned`), `ci` (`workflows present · last run unknown`), `errors` (up to 10 failing checks and failed history details), `deps` (missing, outdated, pinned; Luau 0.750, ImGui v1.93.1, editor rev) and `timestamp` (ISO 8601 UTC). The settings check runs the real `settings_io` round-trip and limits; the signatures check parses `caesium-signatures.json` and compiles each pattern with `signature::compile`; the fixtures check parses `tests/fixtures/*.json`.
- Decision rules (`decide`): ranked candidates `{id, kind, context, title, reason, base, score, expected}` with `score = base * (0.25 + 0.75 * rate(kind))` and `rate(kind) = (wins + 1) / (wins + losses + 2)`. Rules: `bump_version_consistency` (base 0.95), `init_memory` (0.92), `fix_readme_render_count` (0.85), `fix_docs_index` (0.80), `verify_repo` (0.25 when all checks pass). Blocked `(kind, context)` pairs are skipped; ties break by base then kind then context.
- Actions (`act`): sync version strings in README, `docs/RELEASE_NOTES.md`, `CHANGELOG.md`, `docs/limitations.md` and `docs/FEATURES.md` to the CMakeLists version; update the render count in README and `docs/BUILD.md` to the real PNG count in `docs/renders`; insert missing `docs/research/round-*.md` links into the README docs list in version order (title read from the doc heading); write fresh `agent-memory.json` (archiving a corrupt file to `agent-memory.archive-<ts>.json` first); re-run the checks for `verify_repo`. Every action is idempotent and `dry_run` computes changes without writing.
- Learning (`learn`, `agent-memory.json`): schema `version`, `stats` (wins, losses, tries, last), `blocked` (kind, context, failures, since) and `history` (ts, kind, context, score, ok, detail; newest 200). Two consecutive failures for the same kind and context add a blocked entry; a success clears it. Saves are atomic. `hit_rate()` is total wins / total tries (0 with no tries).
- Cycle report: `{observation, candidates, chosen, result, memory, report_line, dry_run}`; `report_line` is `agent: <chosen title or "nothing to do"> · hit rate NN% (wins/tries) · N blocked`. `status()` returns hit rate, wins, tries, per-kind stats, blocked list, last history entry and the same report line.
- UI (`src/ui/app_agent.cpp`, `src/ui/agent_panel.hpp`, `src/ui/look.cpp`, `src/ui/app.cpp`, `src/ui/app_palette.cpp`): sidebar one-line row with orbit mark and status dot, Settings `Repo agent` row, Ctrl+P and Ctrl+K entries (`repo agent...`, `run repo agent cycle`) and the Repo agent panel with the real checks, learned per-kind stats, blocked rows, last outcome and `run cycle` / `dry run` / `refresh`. Light and dark themes use the active theme colours.
- CLI (`src/ui/main.cpp`): `--agent-run`, `--agent-status`, `--agent-json`, `--agent-dry-run`, `--agent-reset` and `--agent-root <dir>`; `--agent-json` prints observation/cycle/status JSON and the GUI build borrows the parent console when needed.
- Renders: new `-agent` (carbon) and `-agentlight` (daylight) captures at six sizes (588 hidden renders, 0 failures).
- Tests: `test-portable` 70/70 with `agent_observe_reports_real_repo_checks`, `agent_learning_rate_and_ranking`, `agent_blocks_after_two_failures_and_success_clears`, `agent_memory_persists_and_caps_history`, `agent_dry_run_does_not_write`, `agent_actions_fix_version_docs_and_memory`, `agent_real_repo_cycle_writes_memory`, `agent_json_status_and_reset` and `agent_checks_catch_spanish_bad_signatures_and_fixtures`; `test-ui` 184/184 with `agent_panel_formats_status_rows`; `test-common` 112/112, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7. New `tests.bat` runs configure, build and ctest.

## 0.127.0 - API hover, read-only writes and deprecated enum items

- API hover (`api_hover_text` in `src/common/lint.cpp`, `common/api_hover.hpp`, called from `App::draw_editor_diags` in `src/ui/app_editor.cpp`): hovering a Roblox API member, enum, enum item or class name shows a tooltip with its kind, owner, type or signature and a `read-only` or `deprecated` note. Examples: `part.Anchored` -> `property 'Anchored' on Part · bool`; `part.Mass` -> `property 'Mass' on Part · float` / `read-only`; `part:FindFirstChild("x")` -> `function 'FindFirstChild' on Part · (name, recursive?) -> Instance`; `part.Destroy()` -> `function 'Destroy' on Part · ()` / `call with ':'`; `part:Remove()` -> `function 'Remove' on Part · ()` / `deprecated`; `Enum.Technology.Legacy` -> `enum item 'Legacy' on Enum.Technology` / `deprecated`; `Enum.Material.Plastic` -> `enum item 'Plastic' on Enum.Material`; `Enum.Technology:FromName("Unified")` -> `enum item 'Unified' on Enum.Technology` / `deprecated`; `Instance.new("Part")` -> `class 'Part' · inherits FormFactorPart` / `creatable with Instance.new`; `game:GetService("Players")` -> `service 'Players' · inherits Instance`. It reuses the `ApiScan` receiver resolution with its lint checks off, so the same locals, parameters, chains and lower-bound classes resolve as in the lints.
- Read-only property writes (`LintKind::ReadOnlyWrite`, `LintResult::read_only_write`): a property write (`=`, `+=` and the other compound assignments) to a member the dump marks `ReadOnly` reports `property 'Mass' on Part is read-only`. Covers `part.ClassName = "Part"`, `part.Mass = 10`, `part.Mass += 1`, a typed `BasePart` local, `workspace.Terrain = nil`, `player.AccountAge = 1` and `Instance.new("Part").ClassName = "Part"`; writable properties, reads, comparisons and `part.Size.X = 5` stay quiet. The new rule name is accepted by `--!nolint ReadOnlyWrite`.
- Deprecated enum items (`LintKind::DeprecatedApi`): `Enum.Technology.Legacy`, `Enum.SortOrder.Custom` and `Enum.Technology:FromName("Unified")` report `item 'Legacy' on Enum.Technology is deprecated`; unknown items still report `UnknownEnum` with the did-you-mean hint.
- API data (`scripts/gen-api-data.py`, `src/common/roblox_api.{hpp,cpp}`, `src/common/roblox_api_data.cpp`): new `#readonly` section (543 scriptable read-only members) and `#deprecated_enums` section (171 deprecated enum items across 25 enums). `Member` gains `read_only`; `roblox_api` gains `superclass_of()` and `is_deprecated_enum_item()`, and the root superclass `<<<ROOT>>>` is stored as empty.
- Renders: new `-apihover` capture at six sizes (576 hidden renders, 0 failures); it shows the hover tooltip on `part.Mass` over the new read-only and deprecated-enum underlines.
- Tests: `test-common` 112/112 with `lint_flags_read_only_writes_and_deprecated_enum_items` and `api_hover_shows_members_enums_and_classes`; `test-ui` 183/183 with `problems_readonly_and_deprecated_enum_rows`; `test-portable` 61/61 with `api_hover_readonly_and_deprecated_enum_items`; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.

## 0.126.0 - Roblox API lints: unknown members, enum items, dot calls and deprecated members

- API lints (`ApiScan` in `src/common/lint.cpp`, `roblox_api::all_members_of` / `all_members_with_subclasses` in `src/common/roblox_api.cpp`): the linter checks scripts against the bundled Roblox API dump. `UnknownMember` flags an unknown member on a known class (`part.Anchord = true` -> `unknown member 'Anchord' on Part; did you mean 'Anchored'?`), strict on `:` calls and property writes and near-miss only on reads (because `inst.Foo` may be a child); a lowercase first letter is accepted for reads and `:` calls. It also flags an event or property called with `:` (`part:Touched()` -> `'Touched' on Part is an event, not a method`) and a bad property name in `GetPropertyChangedSignal("Colr")`. `UnknownEnum` flags `Enum.Foo`, `Enum.Foo.Bar` and `Enum.Foo:FromName("Bar")` (skipping `GetEnumItems`, `FromName` and `FromValue` as items). `DotMethodCall` flags a function member called with `.` (`part.Destroy()` -> `method 'Destroy' is called with '.'; use ':' instead`), skipping a call that passes the receiver as the first argument. `DeprecatedApi` flags a member the dump marks deprecated (`part:Remove()`, `humanoid:LoadAnimation(...)`, `model:SetPrimaryPartCFrame(...)`, `part.destroy()`). Receivers come from `game`, `workspace`, `Instance.new("X")`, `game:GetService("X")`, `FindFirstChildOfClass("X")`, typed locals and parameters, `:Clone()` and property or method return types; a lower-bound class (a type annotation or a `FindFirstChild` result) accepts members of its subclasses. `UnknownType` messages now add a did-you-mean hint too.
- API quick fixes (`fix_replace_span` in `src/common/lint.cpp`, `ProblemFix::ApiName` / `ProblemFix::DotMethod` in `src/ui/problems_model.hpp`, `App::fix_api_name_tab` / `App::fix_dot_method_tab` in `src/ui/app_editor.cpp`): the Problems view gets a `fix` button for case-only API names (`part.anchored` -> `Anchored`, `Enum.Material.plastic` -> `Plastic`, `Instance.new("part")` -> `"Part"`) and for a dot method call (`.` -> `:`), and `fix all` applies both. A typo that is not a case-only match gets the hint but no fix button.
- API data (`scripts/gen-api-data.py`, `src/common/roblox_api_data.cpp`): deprecated members (576) and hidden scriptable members (443, such as `BasePart.Position` and `TextLabel.Font`) live in their own `#deprecated` and `#hidden` sections, so the linter accepts them and warns about the deprecated ones while completion keeps listing only the current public API. `roblox_api` gains `classes()`, `is_a()`, `all_members_of()` and `all_members_with_subclasses()`.
- Tests: `test-common` 110/110 with `lint_flags_unknown_members_and_dot_method_calls`, `lint_flags_unknown_enums_and_deprecated_api`, `lint_flags_not_method_and_bad_property_signal` and `fix_replace_span_and_api_suggestions`; `test-ui` 182/182 with `problems_api_rows_get_name_and_dot_fixes`; `test-portable` 60/60 with `api_lints_check_members_enums_and_deprecated`; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, `test-vm-hook` 6/6, ctest 7/7.

## 0.125.0 - VM hooks: hash scan, inline detour and the luau_load log

- Hash scan (`vmhook::make_fingerprint` / `hash_at` in `src/core/vm_hook.cpp`): a fingerprint is an IDA-style pattern plus the FNV-1a hash of its fixed bytes. The scanner walks the module's executable pages with `signature::find`, checks the hash at the hit before patching and reports `pattern not found` or `hash mismatch` instead of guessing. No RVA is stored.
- Inline detour (`VmHook::arm` / `disarm`): each hit gets a 14-byte absolute jump and a trampoline allocated near the target. The trampoline copies whole prologue instructions with a small x86-64 length decoder, relocates rel32 branches and RIP-relative operands, expands short branches to the long form, and refuses unknown opcodes or short loop branches. `disarm()` restores the original bytes and frees the trampolines.
- Luau targets (`vmhook::LuauHooks`): `luau_load`, `lua_resume` and `luaD_throw` with typed detours. The engine arms them in Player mode after the pipe opens, logs `vm hook: luau_load <chunk> <size> bytes` to the core log, counts the calls, reports `vm_hooks` in the diagnostics JSON and disarms on stop. `caesium-signatures.json` can override the fingerprints with a `vm_hooks` array.
- Tests: `test-vm-hook` 6/6 (`tests/test_vm_hook.cpp`): hash and fingerprint compile, the decoder on common prologues, arming a hook on a real function, the detour running and the original returning the right value through the trampoline, the prologue restored on disarm, a wrong hash refused, a missing pattern reported and the three default fingerprints.

## 0.124.0 - Big UI/UX pass: simple mode, clear inputs and clean copy

- Simple mode is truly simple (`topbar_chrome` and the attach-only fallback in `topbar_slots` in `src/ui/design.hpp`, `App::draw_chrome` in `src/ui/look.cpp`): the top bar has a two-segment `simple | adv` switch (wide bars say `simple | advanced`), the update chip only shows in Simple mode when an update needs attention, themes and help live in Advanced mode, and tiny windows drop them too. Simple mode hides the minimap, the technical status chips (offsets, result, ruler, selection, line ending, encoding, color, bookmarks, queue), the backup-now pill and the shortcut hints; the cursor, word count, problems count, uptime and version stay.
- Settings modal (`App::draw_settings_modal` in `src/ui/app.cpp`): Simple mode opens with a `simple mode · basic options only` banner and an `advanced` button and shows only the basic rows (themes, accent, reduce motion, simple mode, font size, word wrap, follow, session, Script Hub, Updates, Shortcuts, version). Advanced mode keeps every panel, fine setting and debug tool.
- Inputs read as inputs: `begin_modal` pushes `FrameBg` = `Background` (hover and active = `SurfaceRaised`), and the sidebar script filter and both tab rename fields use the same darker well.
- Toasts never clip (`App::draw_toasts`): each toast measures its text (plus the `copied` tick) and sets an explicit window size before it opens, and each toast gets its own window name (`##toast-0`, `##toast-1`, ...) so the stack stays separate windows instead of folding into one.
- Status bar: the `disconnected` segment is a button that starts the attach flow (`attach Roblox · Ctrl+Alt+R` tooltip, hover fill).
- Welcome card: up to three recent files as chips under the quick actions; click opens the file, hover shows the path.
- Clean copy and color: replace preview and tab replace preview rows show `-` old text in danger red and `+` new text in success green; the format preview colors `-` and `+` the same way; every `->` is now `→`; the Script Hub exchange buttons are `export results` / `import results` and `export stars` / `import stars`, right-aligned on wide modals with tooltips that name the file; the command palette says `theme` / `current theme`; both palettes name the query in their empty state; the Problems footer is shorter and its empty state names the query; the environment legend is shorter; `no tab open · Ctrl+N makes one`; `no .lua scripts yet · + makes one`; the tab strip hint only draws when it fits left of the run button; the shortcuts sheet descriptions no longer cut off.
- Tests: `test-ui` 181/181 with `topbar_slots_attach_only_fallback` and `topbar_chrome_keeps_simple_mode_clean`; `test-common` 106/106; `test-portable` 59/59; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 570 hidden renders at six sizes, 0 failures.

## 0.123.0 - Regex search, occurrence highlight and todos

- Regex search and replace (`rx::valid` / `rx::find` in `src/common/regex.cpp`, `regex` flag on `replace::count_matches` / `replace_all` / `replace_next` / `preview` / `find_next` in `src/common/replace.cpp`, `search::find_all` / `preview_replace` in `src/common/search.cpp`, `wsearch::replace_all` in `src/common/workspace_search.cpp`): the find bar and the Find modal get a `.*` chip for ECMAScript regular expressions next to `Aa` and `W`; `$1`..`$9`, `$&` and `$$` work in the replacement, whole word adds the same boundary check, and a bad pattern shows `bad pattern: ...` in the status line. The find bar uses `replace::find_next` for forward, backward and wrap-around.
- Occurrence highlight (`occurrences::at` in `src/common/occurrences.cpp`, drawn in `App::draw_editor_diags`): every use of the symbol under the cursor gets a soft accent wash, cached by text hash and cursor. The `occurrence_highlight` setting is on by default, with a settings row, a palette entry and a Ctrl+K command.
- Todos (`todos::scan` / `filter` / `summarize` in `src/common/todos.cpp`, `App::open_todos` / `refresh_todos` / `draw_todos_modal` / `jump_to_todo` in `src/ui/app_editor.cpp`): `todos...` lists every TODO, FIXME, HACK, NOTE, BUG and XXX comment in the open tabs or the workspace files, one row per comment with the first tag, tag colors, a filter box, `open tabs` / `workspace files` chips and click or Enter to jump to the line. Palette entry and Ctrl+K command.
- Renders: new `-regex`, `-occurrences` and `-todos` captures at six sizes.
- Tests: `test-common` 106/106 with `regex_search_and_replace`, `occurrence_spans_for_symbol` and `todos_scan_filter_and_summarize`; `test-ui` 179/179; `test-portable` 59/59 with `regex_occurrences_and_todos_portable`; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 570 hidden renders at six sizes, 0 failures.

## 0.122.0 - Go to type definition, require links and whole word search

- Go to type definition (`typedefs::is_builtin` / `aliases` / `type_at` / `resolve` in `src/common/type_defs.cpp`, `App::goto_type_definition` / `open_type_defs` / `draw_type_defs_modal` in `src/ui/app_editor.cpp`): `Alt+F12` resolves the symbol under the cursor from an explicit annotation, a Roblox class hint or a simple literal or call inference. A `type Name = ...` or `export type Name = ...` alias in the active tab or another open tab jumps to the alias line; a Roblox class or enum opens a `Type definition` modal with a filter box and rows for properties, functions, events and callbacks; a builtin type shows a toast. Palette entry and Ctrl+K command.
- Require links (`reqlinks::normalize_path` / `resolve` / `scan` in `src/common/require_links.cpp`, `App::open_require_links` / `draw_require_links_modal` / `open_require_at` in `src/ui/app_editor.cpp`): `Ctrl+Click` on a `require("...")` string opens the target file, and `require links...` lists every require in the tab with `line:col`, the raw string, the resolved target and a found or missing badge; click a row to open the file or toast `file not found`. The editor underlines every require string (accent when the file exists, warning when it is missing). Paths follow the Luau require-by-string rules (`./`, `../`, `@self/`, `@game/`, a leading `/` and bare paths; exact path, `.luau`, `.lua`, `/init.luau`, `/init.lua`; case-insensitive fallback). Palette entry and Ctrl+K command.
- Whole word search (`replace::count_matches` / `replace_all` / `replace_next` / `preview` in `src/common/replace.cpp`, `search::find_all` / `preview_replace` in `src/common/search.cpp`, `wsearch::replace_all` in `src/common/workspace_search.cpp`): the find bar and the Find modal get a `W` chip; a match must not touch a letter, digit or underscore on either side, and replace, replace all, the replace preview and the workspace search and replace follow the flag.
- Ctrl+K fix (`App::palette_activate` / `palette_activate_more` in `src/ui/app_palette.cpp`): the long command chain is split in two and a duplicated block is removed so MSVC no longer hits the block nesting limit; `go to type definition` and `require links` run from the palette and the Ctrl+K list.
- Renders: new `-typedefs` and `-requirelinks` captures at six sizes.
- Tests: `test-common` 103/103 with `type_defs_resolve_alias_class_and_builtin`, `require_links_resolve_and_scan` and `whole_word_search_and_replace`; `test-ui` 179/179; `test-portable` 58/58 with `type_defs_and_require_links_portable`; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 552 hidden renders at six sizes, 0 failures.

## 0.121.0 - Find in workspace files, bracket highlight and indent guides

- Find in workspace files (`wsearch::summarize` / `wsearch::replace_all` in `src/common/workspace_search.cpp`, `App::load_workspace_search_files` / `open_workspace_search` / `open_workspace_replace` in `src/ui/app_editor.cpp`, labels in `src/ui/search_scope.hpp`): the Find modal (`Ctrl+Shift+F`) has two scope chips, `open tabs` and `workspace files`. The workspace scope searches every `.lua` and `.luau` file in the workspace folder on disk, shows `relative:line:col` rows with a preview, and Enter or a double-click opens the file in a tab and jumps to the match. Replace all previews the rows and `apply all` rewrites the changed files with `paths::write_text`, keeps open tabs in sync (unsaved edits get the same replacement and stay dirty), rebuilds the Problems view, toasts `replaced N matches in M files` and records the change in the edit history. Palette entries and Ctrl+K commands.
- Matching bracket highlight (`brackets::highlight` in `src/common/brackets.cpp`, drawn in `App::draw_editor_diags`): the bracket at the cursor and its partner get a soft accent box; a bracket with no partner gets a warning box; brackets inside strings and comments stay quiet.
- Indent guides (`guides::for_text` in `src/common/indent_guides.cpp`, drawn in `App::draw_editor_diags`): faint vertical lines mark each indent level in the leading whitespace of indented lines (tabs advance to the next tab stop). The `indent_guides` setting is on by default, with a settings row, a palette entry and a Ctrl+K command.
- Ctrl+K command fix (`App::command_activate` in `src/ui/app_palette.cpp`): `goto declaration`, `find references`, `workspace symbols`, `call hierarchy` and `rename symbol` now run from the Ctrl+K list, and the list also has `find in all tabs` and `replace in all tabs`.
- Renders: new `-wsearch`, `-wreplace`, `-brackets` and `-guides` captures at six sizes.
- Tests: `test-common` 100/100 with `brackets_highlight_marks_pair_and_lone_bracket`, `workspace_search_summarize_and_replace` and `indent_guides_count_levels`; `test-ui` 179/179 with `search_scope_labels_cover_both_scopes`; `test-portable` 57/57 with `workspace_search_replaces_across_files` and `indent_guides_skip_blank_and_flat_lines`; `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 540 hidden renders at six sizes, 0 failures.

## 0.120.0 - Workspace symbols, call hierarchy and streamer mode

- Workspace symbols (`wsym::collect` / `wsym::filter` / `wsym::status_line` in `src/common/workspace_symbols.cpp`, `App::open_workspace_symbols` / `draw_workspace_symbols_modal` in `src/ui/app_editor.cpp`): `Ctrl+Shift+P` opens a search box over every function, method, local and for loop name in every open tab. Matches rank prefix first, then word start, then substring; Up/Down move the selection, Enter or a click jumps to the tab, line and column. Palette entry and Ctrl+K command.
- Call hierarchy (`callhier::for_symbol` in `src/common/call_hierarchy.cpp`, `App::open_call_hierarchy` / `draw_call_hierarchy_modal`): `Shift+Alt+H` lists the callers of the symbol under the cursor across the open tabs (with the enclosing function name or `top level`) and the calls made inside its body in the active tab; click a row to jump. Palette entry and Ctrl+K command.
- Streamer mode (`streamer::mask_text` / `mask_path` in `src/common/streamer.cpp`, `streamer_mode` setting, `toggle_streamer_mode`, `shown_text` / `shown_path`): replaces `<drive>:\Users\<name>` with `~` and any remaining user name with `user` in the output, toasts, activity log, copied output and recent files. Settings row, palette entry and Ctrl+K command.
- Renders: new `-wsym`, `-callhier` and `-streamer` captures at six sizes.
- Tests: `test-common` 97/97 with `workspace_symbols_collect_and_filter`, `call_hierarchy_finds_callers_and_callees` and `streamer_masks_user_and_profile_paths`. `test-ui` 178/178, `test-portable` 55/55, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 516 hidden renders at six sizes, 0 failures.

## 0.119.0 - Nine more Luau lints, two quick fixes and inlay hints

- Nine new lints (`LintKind::UnknownGlobal`, `SameLineStatement`, `MultiLineStatement`, `DuplicateFunction`, `CommentDirective`, `IntegerParsing`, `ImplicitReturn`, `TableOperations`, `FormatString` in `src/common/lint.cpp`): unknown globals (`unknown global 'typo'; consider assigning to it first`; `setfenv` scripts, table keys, members, type names and labels stay quiet); a second statement on the same line without a semi-colon (`a new statement is on the same line; add a semi-colon on the previous statement to silence`; one finding per line, function headers and type aliases stay quiet); a statement that continues on a later line at or left of its start column (`statement spans multiple lines; use indentation to silence`; table literals stay quiet); duplicate functions in one block (`duplicate function definition: 'f' also defined on line N`); comment directives (`--!strict` twice, unknown `--!nolint` rule with a did-you-mean suggestion, bad `--!optimize` level, extra `--!native` symbols, directives after the first code token); integer literals (`binary number literal exceeded available precision and was truncated to 2^64`, the hex version, and `number literal exceeded available precision and was truncated to closest representable number`); implicit returns (`function 'f' can implicitly return no values even though there's an explicit return at line N; add explicit return to silence`; `error(...)`, `assert(false)`, `while true` without break and if/else where both sides return stay quiet); table operations (`table.insert`/`remove`/`move` index 0, `table.insert(t, #t, v)` before the last element, `table.insert(t, #t + 1, v)` append, `table.move` zero destination, `table.create(n, {})` with a table literal); and format strings (`string.format` and `("%d"):format` specifiers, `string.pack` sizes, `string.match`/`gmatch`/`find`/`gsub` patterns and captures, `gsub` replacement capture indexes and `os.date` specifiers).
- Quick fix for same-line statements (`fix_same_line_statement`, `ProblemFix::SameLine`): moves the second statement to its own line with the indentation of the block it sits in.
- Quick fix for table operations (`fix_table_operation`, `ProblemFix::TableOp`): rewrites `table.insert(t, #t + 1, v)` to `table.insert(t, v)` and changes an index 0 argument to 1 for insert, remove and move. Both fixes run in `fix all` and record the change in the edit history.
- Inlay hints (`inlay::hints_for` in `src/common/inlay.cpp`, drawn in `App::draw_editor_diags`): after a local declaration with no type annotation, the editor shows the inferred type in a faint color (`local Players = game:GetService("Players")` shows `: Players`, `Instance.new("Part")` shows `: Part`, `workspace.CurrentCamera` shows `: Camera`). The hint sits at the end of the code before a trailing comment, is cached by text hash, and has an `inlay_hints` setting (on by default), a settings row, a palette entry and a Ctrl+K command.
- Renders: new `-inlay` and `-lints3` captures at six sizes. `-inlay` shows the inferred types after four local declarations; `-lints3` shows the Problems view with the new lints and the two new fix buttons.
- Tests: `test-common` 94/94 with `lint_flags_unknown_globals`, `lint_flags_same_line_and_multiline_statements`, `lint_flags_duplicate_functions_and_implicit_returns`, `lint_flags_comment_directives_and_integer_parsing`, `lint_flags_table_operations_and_format_strings`, `fix_same_line_statement_and_table_operations` and `inlay_hints_show_inferred_types`. `test-ui` 178/178 with `problems_same_line_and_table_operation_fixes`. `test-portable` 55/55, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 498 hidden renders at six sizes, 0 failures.

## 0.118.0 - Signature help, two more quick fixes and five lints

- Signature help (`sighelp::signature_at` / `sighelp::lookup` in `src/common/sighelp.cpp`, `App::draw_signature_help` in `src/ui/app_editor.cpp`): while you type arguments inside a call, a small popup under the line (above it when there is no room) shows the function name, every parameter with the active one in the accent colour and the return type. It reads functions in the file (`local function f`, `function f`, `function M.f`, `function M:f`, with parameter text and `: return` type), the Roblox API dump through the receiver (`game` is `DataModel`, `workspace` is `Workspace`, `script` is `Instance`, `Instance.new`, `IsA`, and local type hints like `local Players = game:GetService(...)` or `Instance.new("Part")`) and the builtins (globals, constructors, `task`, `string`, `table`, `math`, `os`, `coroutine`, `utf8`, `debug`, `buffer`). The popup hides while a modal or the completion list is open, follows the cursor only when the editor has focus, and caches the lookup by text hash and offset. `signature_help` setting (on by default), a settings row, a palette entry and a Ctrl+K command.
- Quick fix for `and false or` (`fix_misleading_and_or` in `src/common/lint.cpp`, `ProblemFix::DeadAndOr`): removes the dead `X and false or` / `X and nil or` prefix when the left side has no call; the Problems view only shows the button when the fix is safe (`misleading_and_or_fixable`).
- Quick fix for duplicate conditions (`fix_duplicate_condition`, `ProblemFix::DropBranch`): removes the whole duplicate `elseif` branch (whole lines when the branch sits on its own lines, just the branch when the chain is on one line). Both fixes run in `fix all` and record the change in the edit history.
- Five new lints (`LintKind::DeprecatedGlobal`, `GlobalUsedAsLocal`, `UnknownType`, `TableLiteral`, `UninitializedLocal`): deprecated globals (`wait`, `spawn`, `delay` used as values, `ypcall`, `elapsedTime`, `printidentity`, `DebuggerManager`, `stats`, `version`, `Game`; locals with the same name stay quiet); a global that is only used in one function (`global 'b' is only used in the enclosing function 'testFunc'; consider changing it to local`); unknown types and classes (`type(x) == "..."`, `typeof(x) == "..."`, `Instance.new("...")`, `obj:IsA("...")`, `game:GetService("...")` against the primitive names, Roblox datatypes and the API dump); duplicate table fields and keys (`table field 'a' is a duplicate; previously defined at line N`, `table index N is a duplicate`); and locals that are read without ever being initialized or assigned (`variable 'x' defined at line N is never initialized or assigned; initialize with 'nil' to silence`).
- Always on top (`always_on_top` setting, `apply_always_on_top` in `src/ui/app.cpp`): a settings row, a palette entry and a Ctrl+K command keep the window above other windows.
- Renders: new `-sighelp`, `-sighelp-api` and `-lints2` captures at six sizes. `-sighelp` shows `give_item(player, itemName, amount)` with `amount` highlighted; `-sighelp-api` shows `Players:GetPlayerByUserId(userId): Player`; `-lints2` shows the Problems view with 6 warnings and 2 fix buttons.
- Tests: `test-common` 87/87 with `lint_flags_deprecated_globals_and_unknown_types`, `lint_flags_table_literals_and_uninitialized_locals`, `lint_flags_global_used_as_local`, `fix_misleading_and_or_removes_the_dead_part`, `fix_duplicate_condition_removes_the_branch`, `fix_all_sequence_cleans_and_or_and_duplicate_branch`, `sighelp_finds_local_function_and_active_param` and `sighelp_reads_roblox_api_and_builtins`. `test-ui` 177/177 with `problems_new_lints_and_fixes`. `test-portable` 55/55, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 486 hidden renders at six sizes, 0 failures.

## 0.117.0 - Replace in all tabs, fix all and more lints

- Replace in all tabs (`search::preview_replace` in `src/common/search.cpp`, `App::open_tab_replace` and `App::apply_tab_replace` in `src/ui/app_editor.cpp`): the Find in all tabs modal (`Ctrl+Shift+F`) now has a replace row and a `replace all` button; `Ctrl+Shift+H` opens it with the replace field focused. Pressing `replace all` or Enter opens a preview modal (`draw_tab_replace_preview_modal` in `src/ui/app.cpp`) with the total matches, how many tabs change and up to 6 `tab:line "before" -> "after"` rows; `apply all` rewrites every open tab, keeps each cursor near its place, marks the tabs dirty, rebuilds the Problems view, toasts `replaced N matches in M tabs` and records the change in the edit history. The palette, the Ctrl+K command list, the shortcuts sheet and the settings shortcut table list the new key.
- Fix all (`App::fix_all_problems` in `src/ui/app_editor.cpp`): the Problems view has a `fix all` button (and a full-width one on narrow windows) that applies every safe fix in open tabs in one go: deprecated calls, unused locals and imports, `not X == Y` and chained comparisons. Line-based fixes run bottom-up so earlier line numbers stay valid; the toast reads `fixed N problems in M tabs` and the change is recorded in the edit history.
- Chained comparison fix (`fix_chained_comparison` in `src/common/lint.cpp`, `ProblemFix::Chain` in `src/ui/problems_model.hpp`): a `a == b == c` or `a ~= b ~= c` row gets a `fix` button that wraps the left comparison in parentheses (`(a == b) == c`). A left side that is already one parenthesized group is left alone.
- Unused import lint (`LintKind::ImportUnused`): a local initialized with `require(...)` that is never used reports `import 'M' is never used; remove it or prefix with '_'` and gets the `_` quick fix.
- Placeholder read lint (`LintKind::PlaceholderRead`): reading `_` as a value (`print(_)`, `local x = _`, `return _`) reports `reading '_' uses the placeholder value; use a real name`. Declarations, parameters, for loop names, assignment targets and table keys stay quiet.
- Renders: new `-replace-tabs`, `-replace-tabs-preview` and `-fixall` captures at six sizes. `-replace-tabs` shows the modal with `warn` -> `log` across two tabs; `-replace-tabs-preview` shows the preview rows; `-fixall` shows the Problems view with 6 warnings, 5 fix buttons and the `fix all` button.
- Tests: `test-common` 79/79 with `fix_chained_comparison_wraps_the_left_comparison`, `lint_flags_unused_import_and_placeholder_read` and `fix_all_sequence_cleans_the_fixable_lints`. `test-ui` 176/176 with `problems_chained_comparison_row_gets_chain_fix`. `test-portable` 55/55 with `search_preview_replace_counts_tabs_and_rows`. `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 468 hidden renders at six sizes, 0 failures.

## 0.116.0 - Hover info, full sticky scroll and comparison fix

- Hover info (`symbols::hover_text` in `src/common/symbols.cpp`): hovering a local, a local function, a function, a method, a parameter or a for loop variable shows a tooltip with its kind and name, the line number, a preview of the declaration line and the doc comment above it. Doc comments are consecutive `---` lines or a `--[[ ... ]]` / `--[=[ ... ]=]` block that ends on the line above the declaration; plain `--` comments stay out. The tooltip wraps at 30 font sizes and stays hidden while a modal is open.
- Full sticky scroll (`sticky::headers_above` in `src/common/sticky.hpp`, `App::sticky_rows_for` in `src/ui/app.cpp`): the block stack that holds the cursor (function, statement `if`, `for`/`while`, standalone `do`, `repeat`) is tracked with the shared tokenizer, and every header that scrolled out of the editor viewport stacks in a band above the editor, outermost first, up to 3 rows (the outermost plus the last two). The band reserves its own space so no code is covered, each row shows the line number and the header text, a click jumps to the opener line, and hovering shows `jump to line N`. A closed block above the cursor no longer shows a sticky header.
- Comparison quick fix (`fix_comparison_precedence` in `src/common/lint.cpp`, `ProblemFix::Parens` in `src/ui/problems_model.hpp`): the Problems view shows a `fix` button on a `not X == Y` row; pressing it wraps the comparison in parentheses (`not (X == Y)`), toasts `wrapped the comparison in parentheses` and records the change in the edit history. Chained comparisons (`a == b == c`) still have no fix.
- Renders: new `-hover` and `-sticky` captures at six sizes. `-hover` shows the tooltip on `distance` with its two `---` doc lines and a `--[[ ... ]]` block on the radius below; `-sticky` shows three stacked headers above a scrolled 58-line script. Hover info is off in render mode unless a capture forces it, so other renders stay clean.
- Tests: `test-common` 76/76 with `symbols_hover_text_and_doc_comments` and `fix_comparison_precedence_wraps_the_comparison`. `test-ui` 175/175 with `problems_comparison_row_gets_parens_fix`. `test-portable` 54/54 with `sticky_headers_chain_and_closed_blocks`. `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 450 hidden renders at six sizes, 0 failures.

## 0.115.0 - More Luau lints: shadowing, duplicates, ranges and comparisons

- Shared token pass: `lint_luau` now tokenizes the script once with `symbols::tokenize` after masking strings to one placeholder token (`mask_strings` in `src/common/lint.cpp`), so the new checks see punctuation, block depth, line and column while comments and string text stay out. A small block stack (`analyze_tokens`) gives each token its function nesting level and tells an `else` of an if expression from an `else` of an if statement.
- Local shadowing (`LocalShadow`, `LintResult::shadow`): a local, local function, parameter or for loop variable that shadows another local in the same function reports `variable 'x' shadows a previous declaration at line N`. Names starting with `_` stay quiet, a local inside a nested function does not shadow the outer function, and separate `else` branches or loop bodies do not count as shadowing.
- Duplicate names (`DuplicateLocal`, `LintResult::duplicate_local`): the same name twice in one `local` declaration, parameter list or `for` name list reports `duplicate name 'a' in the same declaration`; `_` names stay quiet.
- Duplicate condition (`DuplicateCondition`, `LintResult::duplicate_condition`): an `elseif` whose condition matches an earlier `if` or `elseif` in the same chain (same tokens, spaces ignored) reports `condition 'x == 1' was already checked at line N` and underlines the condition.
- Misleading `and`/`or` (`MisleadingAndOr`, `LintResult::misleading_and_or`): `a and false or b` and `a and nil or b` report `'and' followed by false or nil always picks the value after 'or'; use an if expression` on the `false` or `nil` token.
- Numeric `for` ranges (`ForRange`, `LintResult::for_range`): literal integer ranges that never run (`for i = 10, 1 do`, `for i = 1, 5, -1 do`), run once (`for i = 1, 1 do`) or have step 0 report a clear message on the `for` keyword. Non-literal bounds, floats and generic `for` loops stay quiet.
- Unbalanced assignment (`Unbalanced`, `LintResult::unbalanced`): a `local` declaration or plain assignment with more names than values (`local a, b, c = 1, 2`) or more values than names (`local a = 1, 2`) reports `3 names but 2 values; extra names get nil` or `1 name but 2 values; extra values are dropped`. Calls (`f()`, `f{}`, `f"x"`) and `...` on the right stay quiet because they can return several values; type annotations, attributes, table constructors and multi-line value lists are handled.
- Comparison precedence (`ComparisonPrecedence`, `LintResult::comparison_precedence`): `not x == y` (any comparison operator) reports `not X == Y parses as (not X) == Y; wrap the comparison in parentheses` on `not`; `a == b == c` and `a ~= b ~= c` report `comparison chained without parentheses; add parentheses to say what you mean` on the second operator. `not (x == y)`, `not a and b == c`, `(a == b) == c` and generic type annotations stay quiet.
- Problems view and underlines: every new finding carries line, column, length and token, so the Problems view lists it with the file and line, the search matches the message, and the editor draws the underline on the exact span. The new checks have no quick fix yet, so their rows show no `fix` button.
- Renders: new `-lints` capture at six sizes with a script that triggers six of the new checks, the Problems modal open and the underlines in the editor behind it.
- Tests: `test-common` 74/74 with `lint_flags_local_shadow_and_duplicate_local`, `lint_flags_duplicate_condition`, `lint_flags_misleading_and_or`, `lint_flags_for_range_mistakes`, `lint_flags_unbalanced_assignment` and `lint_flags_comparison_precedence`. `test-ui` 174/174 with `problems_new_lints_have_no_fix`. `test-portable` 53/53, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 438 hidden renders at six sizes, 0 failures.

## 0.114.0 - Symbol navigation: go to declaration, find references and rename

- Go to declaration: `F12` or Ctrl+Click on a local, a local function, a function, a method, a parameter or a for loop variable jumps to its declaration (`symbols::declaration_at` in `src/common/symbols.cpp`). The scanner tracks block depth so a local inside an `if` or a loop is not visible after the block closes, and a shadowing local stops the outer symbol. Member calls like `M.greet()` find `function M.greet(` and `M:wave()` finds `function M:wave(`; a global function called before its definition still resolves.
- Find references: `Shift+F12` opens a References modal with every use of the symbol under the cursor, declaration first, each row showing line, column and a preview of the line. Click a row to jump to that line and column. Comments, strings, member access (`obj.x`), table field keys (`{ x = 1 }`) and shadowed names are not counted.
- Rename symbol: `Ctrl+F12` opens a small rename box with the current name typed. Enter or the rename button replaces the declaration and every use in that tab, keeps the cursor near its place, toasts `renamed 'x' to 'y' in N places` and records the change in the edit history. Empty names, keywords and names with spaces or digits first get a clear message instead of a bad edit.
- Entry points: palette entries `go to declaration`, `find references` and `rename symbol...`, the Ctrl+K command list, the shortcuts sheet and the settings shortcut table.
- Ctrl+Click mapping: the mouse position inside the editor child turns into a line and byte offset with the same geometry as the lint underlines (`problem_byte_at_column` in `src/ui/problems_model.hpp`, the inverse of `problem_visual_column`).
- Modal footers: `modal_footer_hint` in `src/ui/look.cpp` ellipsizes the hint to the window width, so long footers no longer clip on narrow windows like 390 px.
- Renders: new `-references` and `-rename-symbol` captures at six sizes; both previews clear the close-confirm strip and the session banner so the shots stay clean.
- Tests: `test-common` 68/68 with `symbols_finds_local_declaration_and_references`, `symbols_handles_parameters_and_for_vars`, `symbols_rename_replaces_every_use_and_rejects_bad_names` and `symbols_finds_member_function_declaration`. `test-ui` 173/173 with the new `problem_byte_at_column` checks. `test-portable` 53/53, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 432 hidden renders at six sizes, 0 failures.

## 0.113.0 - Editor diagnostics: underlines, status bar chip, unused-name fix and built-in write lint

- Live underlines in the editor: the active tab is linted as you type, and every finding draws on the code itself: a small gutter bar, a soft wash and a zigzag under the token (or the whole trimmed line for code after a return), and the message on hover (`draw_editor_diags` in `src/ui/app_editor.cpp`). Columns follow tabs and UTF-8 so the marks sit on the right glyphs (`problem_visual_column`, `problem_line_span` in `src/ui/problems_model.hpp`).
- Status bar problems chip: `N errors M warnings` with a red or amber dot, right after the word count; a click opens the Problems view and the tooltip names `Ctrl+Shift+M` and `F8`. It hides on the compact bar and when there is no room next to the right-side pills.
- Quick fix for unused locals: the `fix` button on an unused variable or local function row now prefixes the name with `_` in that tab (`fix_unused_name` in `src/common/lint.cpp`, `fix_unused_name_tab` in `src/ui/app_editor.cpp`) and says `renamed 'x' to '_x'`. Deprecated call rows keep the wait/spawn/delay rewrite.
- New lint: writes to built-in globals (`math = {}`, `string = 1`; `table.insert = {}` is left alone, `math == nil` and `function os() end` stay quiet) report `built-in global 'X' is overwritten here; consider using a local or changing the name` (`BuiltinWrite`, `LintResult::builtin_write`).
- Findings carry their span: `LintFinding` gains `column`, `length` and `token`, so the Problems view search also matches the token and the editor knows what to underline.
- Renders: new `-underlines` capture at six sizes; the Problems preview script now shows an unused local, a deprecated call and unreachable code, and both previews clear a stale selection so the shots stay clean.
- Tests: `test-common` 64/64 with `lint_reports_columns_and_tokens`, `lint_unreachable_reports_the_trimmed_span`, `lint_flags_builtin_global_writes` and `fix_unused_name_prefixes_the_declaration`. `test-ui` 173/173 with `problems_unused_row_gets_underscore_fix` and `problem_line_span_trims_the_line`. `test-portable` 53/53, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 420 hidden renders at six sizes, 0 failures.

## 0.112.0 - Problems view: live lint, filters, quick fix and F8

- Problems view rebuilt: it now shows two sources in one list. Every open tab is checked live with the linter (`editor_problems`), so unused locals, deprecated calls, unreachable code and long lines show up before pressing F5. The output log adds its errors and warnings (`output_problems`); a lint line the run printed is dropped while the live row for the same tab line is visible. Rows are sorted errors first, then by file and line (`sort_problems`).
- Header: three single-select chips (`all N`, `errors N`, `warnings N`), a search field (`filter by file, line or text`), `copy` (visible rows, location first, one per line) and `clear` (removes warnings and errors from the output only). The subtitle counts both groups. On narrow windows the copy and clear buttons move to their own row under the search field.
- Rows and jump: each row shows a severity dot, the location (`script.lua:9`, `game.lua:12`, `line 7` or `output`) and the message. Click a row to close the panel and jump to that line; a file named by the output (`script.lua:9`) switches to the matching open tab first (`tab_index_for_file`, folder and `.lua`/`.luau` ignored), and no match keeps the active tab. Messages with no line show a small notice instead.
- Quick fix: a `fix` button on every deprecated call row rewrites every `wait`, `spawn` and `delay` call in that tab (`fix_deprecated_tab`, the same rewrite as the palette command) and refreshes the list. Hovering the button names the tab.
- Keys and entry points: `F8` steps through the sorted problem list and jumps to each row (Shift+F8 steps back, wrap-around), `Ctrl+Shift+M` toggles the view, and the palette (`problems...`), the Ctrl+K command list (`open problems...`) and the sidebar problems tile all open it. The sidebar tile shows a count badge (red when an error is in the output, amber for warnings only) and its tooltip now says `live checks on open tabs and the output`. The shortcuts sheet and the settings shortcut table list the new keys.
- Lint engine (`src/common/lint.cpp`): new `LocalUnused` check (variables and local functions that are never used; names starting with `_` stay quiet; typed locals, attributes and member access are handled), new `UnreachableCode` check (a statement right after a `return` with a value or a `break`; closers, bare returns and wrapped expressions stay quiet), `LintFinding::kind` marks which check reported a row so the view knows what gets a fix, `LintResult` gains `unused` and `unreachable` totals, and findings are sorted by line. The old deprecated-call and long-line checks keep their messages.
- Render fix: the toast, click-to-copy, dismiss and word-count captures no longer inherit the open Problems modal from the previous capture (`preview_toasts` and `preview_wc_popover` close it), so those four renders show the workspace again.
- Tests: `test-common` 60/60 with `lint_flags_unused_locals_and_functions`, `lint_handles_typed_and_attributed_locals`, `lint_flags_code_after_return_or_break` and `lint_finding_kind_marks_the_check` (existing lint fixtures use `_` names or use their locals so the old checks still assert the same lines). `test-ui` 171/171 with `problem_ref_reads_file_and_line`, `problems_merge_editor_and_output_rows`, `problems_filter_search_and_counts` and `problems_step_index_wraps_and_matches_tabs`. `test-portable` 53/53, `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 414 hidden renders at six sizes including the new `-problems` and `-problems-errors`, 0 failures.

## 0.111.0 - Decompiler fixes: conditions, loops, boolean values and tables

- Decompiler conditions: `and`/`or` chains of comparisons with constant operands loaded between the jumps, OR groups closed by a positive comparison (`JUMPIFNOTEQ` to the end), negated terms (`if not player or not player.Character then`), `(a or b) and c` with the OR group parenthesised, and `(a and b) or c` (jump-if-not-a to the `c` check, jump-if-b to the body, then the `c` test). Before, `if a == 1 or b == 2` inverted the first term and `a and b or c` became nested ifs.
- Decompiler loops: a conditional jump to the loop exit prints `if cond then break end`; one to the back edge prints `if cond then continue end`; a plain JUMP to the loop exit or back edge prints `break` / `continue` (before, `if i == 3 then found = k break end` lost the break). Generic for blocks now end after `FORGLOOP`, so jumps to the loop instruction no longer print `break`. `repeat ... until` chains with constants loaded between the jumps print `until a and b` / `until (n <= i) and (i < 0)`, and a while loop whose header jumps to the exit is no longer read as a repeat.
- Decompiler values: `RETURN` with B = 1 prints a bare `return` (before, `return <first register>`); `local x = if a then b else c` prints `(if a then b else c)` and nested if-expressions recurse; comparison results (`local x = a > 1`, `return a == b`, `local ok = a > 1 and b < 5`, `a > 1 or b < 5`, `a > 1 and b < 5 and c == 3`, `t.ok = a > 1 and b < 5`) print real expressions instead of an empty broken `if`; short-circuit values (`local x = a and f()`, `a or f()`, `print(a and b or "none")`) print `(a and f())` / `(a and b or "none")`.
- Decompiler calls and tables: `NAMECALL` records which register holds a method call so `obj:FindFirstChild("A"):GetChildren()` does not pass `obj` twice; a string base is parenthesised (`("value: %*"):format(x)`), which makes the output valid Luau; table constructors with computed fields keep collecting (`local cfg = { enabled = true, name = (a or "default"), count = ((0 < b) and b or 0) }`); every function ends with `end`, so `loadstring(decompile(fn))` compiles.
- Tests: `test-core-e2e` has a new `decomp3` block with 25 checks (conditions, break, continue, repeat chains, method chain, if-expressions, and/or values, comparison values, assignment in an if, table with computed fields, generic for with break, guard with bare return, nested loops with break, string method call) plus a `loadstring` check that all 25 decompiled functions compile. `test-common` 56/56, `test-core-e2e` 2/2, `test-portable` 53/53, `test-ui` 167/167, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 408 hidden renders at six sizes, 0 failures.

## 0.110.0 - Live instance explorer and modern instance layout

- Live instance explorer: the core walks the game's DataModel tree and the panel lists it. `Explorer` (message type 13) asks the core; in player mode the bridge reads the DataModel through the live offsets table and returns the rows (`depth`, `class`, `name`, `path`, `service`), the service count and the scanned count; in the sandbox it answers `the explorer needs a live Roblox session`. The tree covers 3 levels and up to 400 rows (64 children per node), collected breadth-first so every service shows up even when the cap hits inside Workspace, then emitted depth-first so each node is followed by its children. Paths read `game:GetService("Workspace")` for services, `parent.Name` for plain identifiers and `parent["Name"]` (quotes escaped) for anything else.
- Modern instance layout: `playermem` now reads `Instance.NameContainer` -> MSVC `std::string` (length at `+0x10`, pointer at `+0` for 16 or more chars, inline bytes otherwise), `Instance.ClassDescriptor` -> `+ ClassName` -> string, and `Instance.ChildrenStart` -> children container (`start` at `+0`, `end` at `+ChildrenEnd`, 16-byte shared_ptr entries). The layout is picked from the offsets table: tables with `Instance.NameContainer`, `Instance.ClassDescriptor` and `Instance.ClassName` use the modern layout, older tables keep the old inline name and 8-byte child array. `select_player_fields` picks the three new fields when present and skips them when absent.
- Explorer UI: `open_explorer()` opens the modal, clears the filter and asks the core; the refresh button asks again; the reply fills the rows and the status line (`live · N instances · M services`). The subtitle adds the match count while a filter is typed, the list shows a `no matches` empty state, and the palette (`instance explorer...`), the Ctrl+K command list and the sidebar tool tile all open it. If the modal is open before the attach finishes, the tree is requested as soon as the core connects.
- Tests: `test-common` 56/56 with new `player_memory_reads_the_modern_instance_layout_and_walks_the_tree` (fake modern image: name containers, class descriptors, children containers, heap strings, DFS order, paths, depth and node caps, `child_path` quoting), the offsets test now expects 12 picked fields and checks the three new ones plus a table without them still picks 9, and the frame test round-trips the explorer frame. `test-core-e2e` 2/2 (the sandbox test sends `Explorer` and checks the `ok:false` reply). `test-portable` 53/53, `test-ui` 167/167, `test-inject` 35/35, `test-update` 3/3, ctest 6/6; 408 hidden renders at six sizes including `-explorer-filter`, 0 failures.

## 0.109.0 - Inject fix: thread pool callback path

- Thread pool callback path (PoolParty variant 7): the injector posts a `TP_DIRECT` packet to the target's thread pool completion port, so an existing pool worker calls the mapped code. No new thread is created (Hyperion kills new threads that start in private memory with `0xC000071C`) and no game thread is suspended or redirected. The pool is found through the target's `TpWorkerFactory` handles: `NtQueryInformationProcess(ProcessHandleInformation)` lists the handles, `DuplicateHandle` + `NtQueryObject` finds the `TpWorkerFactory` type, `NtQueryInformationWorkerFactory` gives `StartParameter` (`FULL_TP_POOL`), and `FULL_TP_POOL.CompletionPort` at `+0x40` is duplicated into a local `IoCompletion` handle. The stub and the zeroed `TP_DIRECT` (Callback at `+0x38`) live in the stub page at `+0x1000` / `+0x2000`; `NtSetIoCompletion` queues the packet and the injector polls the stub's done flag. The hijack path stays as the fallback when the target has no pool worker. `CAESIUM_POOL_OFF=1` skips the pool path, `CAESIUM_POOL_ONLY=1` uses only the pool path.
- Mapped pages re-armed before every call: the injector remembers the executable sections of the mapped image and of every mapped helper DLL and re-protects them before each pool or hijack call, because Hyperion turns non-whitelisted executable pages `NO_ACCESS` asynchronously.
- `manual_inject` opens the target with `PROCESS_DUP_HANDLE` so the pool handles can be duplicated.
- Tests: new `inject-target-pool.exe` target (owns a real thread pool, no thread runs in the main module) and `manual_map_pool_callback_path_runs_on_a_thread_pool_worker` (`CAESIUM_HIJACK_ONLY=1` + `CAESIUM_POOL_ONLY=1`, maps the core and serves the pipe through the pool path). The two hijack tests set `CAESIUM_POOL_OFF=1` so they still exercise the hijack poll. `test-inject` 35/35, `test-common` 55/55, `test-portable` 53/53, `test-ui` 167/167, `test-core-e2e` 2/2, `test-update` 3/3, ctest 6/6; 402 hidden renders at six sizes, 0 failures.

## 0.108.0 - Editor minimap and bracket pair colors

- Minimap: a thin code preview on the right of the editor. Each line is one small bar, placed by its indentation and sized by its length, colored by line kind (plain, comment, string, keyword). A rounded accent box shows the lines visible in the editor. A click or drag on the map jumps to that line and focuses the editor. Short files keep compact rows; long files sample lines so the whole script always fits. The map hides on narrow windows (under about 460 px of editor width) and on the welcome panel. Toggle it with `Ctrl+Alt+M`, the `minimap` settings row, or the palette commands `toggle minimap` / `toggle minimap on|off`. Saved in `settings.json` as `"minimap"`; default is on.
- Minimap module: `src/common/minimap.hpp/.cpp` holds the pure math: row layout and sampling, line under a y offset, visible line range from the editor scroll, bar geometry for one line and the line class (plain, comment, string, keyword).
- Bracket pair colors: the editor's Lua language definition now uses a custom tokenizer (`src/common/luau_tokens.hpp/.cpp`) that reads comments, strings (short quotes and long `[[...]]` brackets), numbers (hex, decimals, exponents), names, punctuation and brackets. Brackets cycle through four colors by nesting depth, so an opener and its matching closer share a color; strings and comments never change the depth and `--` colors to the end of the line.
- Tests: `test-portable` 53/53 with new `minimap_layout_fits_short_and_long_files`, `minimap_viewport_and_bars` and `luau_tokens_reads_names_strings_numbers_and_brackets`. `test-common` 55/55, `test-ui` 167/167, `test-core-e2e` 2/2, `test-inject` 34/34, `test-update` 3/3, ctest 6/6; 402 hidden renders at six sizes including `-minimap` and `-minimap-off`, 0 failures.

## 0.107.0 - Decompiler rewrite and clean sandbox exit

- Sandbox exit crash fixed: `caesium-sandbox.exe` no longer crashes on exit. The sandbox destructor called `FreeLibrary(caesium-core.dll)` while the engine thread was still leaving `run()`, which pulled the code out from under it (0xC0000005 on exit in 0.105.0 and 0.106.0). The module now stays loaded until the process exits, and `CaesiumShutdown` waits for the worker thread (up to 2 s) before closing its handle.
- Decompiler locals and parameters: scripts compiled in the sandbox now keep local names (`debugLevel = 2`), so `decompile(fn)` prints real parameter and local names, `local s = 0`, `local i = 1`, and assignments like `s = (s + i)` instead of register numbers. The disassembler also prints a `locals:` line with each name, register and start/end pc.
- Decompiler control flow: `if`/`else`/`end` blocks close at the right place and indent correctly; `while` loops print `while (i <= n) do ... end`; `repeat ... until` loops print `repeat ... until (n <= i)`; numeric and generic `for` loops print `for i = 1, a do`, `for i = 1, a, 2 do`, `for k, v in pairs(t) do` and `for i, v in ipairs(t) do` with the real loop variable names. Comparison jumps read the right register from the AUX word, `JUMPXEQK` reads the NOT bit and constant index correctly, and `==` negation prints `~=` instead of `not (a == b)`.
- Decompiler expressions and tables: `NEWTABLE`/`DUPTABLE`/`SETLIST`/`SETTABLE`/`SETTABLEKS`/`SETTABLEN` fold into table literals (`local t = { a = 1, b = 2 }`, `local t = { 10, 20, 30 }`), field writes print `t.c = 3` and `obj.Name`, method calls print `obj:Fire(v)` (NAMECALL sets the self register and CALL skips it), `CALLFB` is handled like `CALL`, multiple results print `local q, r = math.modf((a / b))`, varargs print `select("#", ...)` and `return n, ...`, and nested functions print with correct indentation.
- Decompiler bytecode path: the serialized chunk decoder now reads child prototypes as function ids (not inline), reads debug names as string ids, and copies live table constants and import names, so `decompile(compilebytecode(src))` works for chunks with strings, tables and child functions.
- Tests: `test-core-e2e` now has 2 tests: the existing protocol test (with new decompiler checks for locals, tables, lists, repeat, methods, closures and calls) and a new `sandbox_cli_diagnose_exits_clean` test that runs `caesium-sandbox.exe --diagnose` hidden, checks exit code 0 and checks the JSON has `version` and `mode: sandbox`. test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 2/2, test-inject 34/34, test-update 3/3, ctest 6/6; 390 hidden renders at six sizes, 0 failures.

## 0.106.0 - UI polish: depth, hierarchy and clearer states

- Top bar: the target picker is a rounded field with a status dot (green with a breathing ring when a loaded game is found, amber on the home screen, faint when nothing is running) and the same 32 px height as its buttons. The live session pill gets a breathing ring; the brand mark gets a soft accent glow; the version pill, mode switch thumb and update chip get top highlights.
- Sidebar: a vertical surface gradient, a hairline rule after every section label, rounded icon tiles on workspace script rows, rounded icon containers on the tool tiles (accent tinted when the toggle is on), and a soft accent glow behind the active tab row. The tab list stops above the pinned tool grid and the `Workspace` section is skipped when there is no room, so a long tab list never draws over the tools.
- Tab strip and console: the active tab gets a soft accent wash under a 3 px rounded bar; inactive tabs get a hover border; the run button gets a top highlight. The console header gets a sheen and a hairline, the log well gets an inner shadow, warning and error rows get a tinted background and a 2 px left bar, and the empty state is a rounded tile with a terminal or filter glyph.
- Status bar, dialogs and inputs: a breathing ring on the live dot, accent borders on the backup-now, version and color-swatch chips, a 2 px accent top line on every dialog and palette, a border and glow bar on the selected palette row, and one accent focus ring around every focused text field.
- Welcome panel and toasts: a faint dot grid, a soft rounded card with a top highlight, an accent glow behind the brand mark and a short accent line under the tagline; toasts get a 1 px top highlight.
- Simple and advanced modes: the header switch (`simple | advanced`) is visible at every width and saves the choice in `settings.json`. Simple keeps the basic workspace (no sidebar, no rgb chip, no rgb cycle toggle, basic settings rows only); advanced shows every panel, fine setting and debug tool (focus mode, window and overlay opacity, Environment, Diagnostics, Activity, Presets, History, Stats, settings export/import, full shortcut table). The settings search hides advanced rows in simple mode and the section headers follow.
- Tests: test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; 390 hidden renders at six sizes including `-settings-advanced`, 0 failures.

## 0.105.0 - Editor helpers: quick fix, breadcrumbs, color swatches

- Quick fix: `fix deprecated calls` in the palette (Ctrl+P and Ctrl+K) and the editor context menu rewrites bare `wait(`, `spawn(` and `delay(` calls to `task.wait(`, `task.spawn(` and `task.delay(`. The linter and the fix share one finder, so the count matches the findings; `return wait(1)` and `print(wait(1))` are now flagged too, and backtick interpolated strings are skipped. The fix lands in the edit history and can be repeated.
- Breadcrumbs: a slim clickable bar above the editor shows the block headers that hold the cursor (`local function farm(place) > for ... do > if ... then`); clicking a crumb jumps to its opener line. The scanner skips strings, comments, long brackets and one-line `if ... then ... else ...` expressions. The sticky header shifts down by the bar height and now also recognizes `repeat` and standalone `do`.
- Color swatches: `colors in file...` lists every `Color3.fromRGB`, `Color3.new`, `Color3.fromHSV` and `Color3.fromHex` literal with a swatch, `#RRGGBB` hex, line and column, and the literal text; a row click jumps to the line and `copy` puts the hex on the clipboard. The status bar shows a swatch chip with the hex while the cursor line holds a color; clicking it copies the hex.
- Replace preview is linear: the line counter walks forward with the matches instead of rescanning from byte 0 for every hit.
- Tests: test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; 384 hidden renders at six sizes including `-colors` and `-crumbs`.

## 0.104.0 - Pipe security and UI modules

- Pipe token: the host writes a random 32-byte token to `%APPDATA%\Caesium\session-<pid>.token` before it loads or injects the core. The core requires that token in the first frame (`Auth`, 12). A wrong token or a skipped Auth gets an error and a disconnect; the core keeps the pipe and accepts the next client. The file stays while the core runs so the workspace can reconnect; stale files for dead processes are removed on start.
- Pipe rights: the DACL grants the current user and ALL APPLICATION PACKAGES individual rights (read/write data, read/write attributes, synchronize) instead of `GENERIC_READ | GENERIC_WRITE`. No client gets `FILE_CREATE_PIPE_INSTANCE`. The client opens the pipe with `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`.
- UI split: `app.cpp` went from 9,445 lines to 5,032. Shared helpers live in `ui/app_util.cpp`, the script hub in `ui/app_hub.cpp`, the palettes and presets in `ui/app_palette.cpp`, and the editor actions (find/replace, bookmarks, goto, tab search, encoding, format, completion) in `ui/app_editor.cpp`. The five dead `#if 0` blocks from 0.36.0 (946 lines) are removed. Behavior is unchanged.
- Tests: token round trip and compare, DACL rights (no pipe-instance right), auth rejection (wrong token and skipped Auth) inside `test-core-e2e`, and the sandbox CLI plus the inject tests send Auth. test-common 52/52, test-portable 43/43, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6.

## 0.103.0 - Sandbox scheduler, Roblox datatypes, API completion

- Sandbox scheduler: `task.wait` yields the script thread and the engine wakes it after the real delay; `task.spawn` runs until the first yield; `task.defer` runs at the end of the cycle; `task.delay` waits real time; `task.cancel` stops a waiting thread. A script that waits at top level returns its `Result` with a `pending` count and keeps running while the pipe is idle; the new `Drain` message waits for the queue and `caesium-sandbox.exe --wait <seconds>` sends it. Errors in spawned threads go to the console.
- Roblox datatypes: `Vector3`, `Vector2`, `Color3`, `UDim`, `UDim2`, `Enum`, `BrickColor`, `CFrame`, `TweenInfo`, `NumberRange`, `NumberSequence`, `ColorSequence`, `Ray`, `Region3`, `Rect`, `Random`, `PhysicalProperties`, `Font`, `Axes`, `Faces`, `Vector3int16` and `Vector2int16` with real math and `typeof` names. `Enum` items come from the API dump; `Value` is the 1-based position in the dump list.
- Instance: `Instance.new(className, parent)` takes a parent, `Clone` copies data and children, `IsA` knows the common superclasses, and common classes get default properties.
- Completion: services, creatable classes, enum names and items, and class members come from the Roblox API dump (978 classes, 7,335 members, 682 enums); local type hints come from the open document; typing `.`, `:`, `"` or `'` opens the list when there is something to suggest; inserting inside `GetService("...")` or `Instance.new("...")` closes the call.

## Workspace (UI, editor, tools)

- One dark carbon + teal skin, RGB accent that really cycles, ten colour themes (caesium, carbon,
  midnight, light, catppuccin, tokyo, gruvbox, sakura, plus rgb), reduce-motion switch, 160–180 ms eased hover/selection/tab motion.
- Degraded-core banner (0.57.0): a dismissible warning strip at the top of the
  window while the attached core reports a non-empty `init_error`; dismiss is
  per message and per session, never persisted.
- Live diagnostics panel (0.58.0): key-value rows for the attached core's
  diagnostics (pid, uptime, mode, version, init state, init error, pipe),
  refreshed every 2 s while open plus a manual refresh button and a muted
  "last refresh" line.
- Activity log (0.59.0): a session-only ring of the last 200 user-relevant
  events (toasts, settings saves, theme changes, update checks,
  attach/disconnect, warn/error lines) with a viewer — timestamped newest-first
  rows, a palette-scored filter box, copy-to-clipboard and clear; never
  persisted.
- Clipboard settings export/import (0.61.0): `copy settings` puts the
  effective settings as a versioned JSON payload on the clipboard, `paste
  settings` validates it back — invalid JSON or an out-of-range field shows
  an error toast and never applies.
- First-run tips (0.61.0): a three-tips strip (Ctrl+P, Ctrl+K, Ctrl+Alt+T) on
  the very first run, dismissed for good by a `tips_seen.txt` marker.
- Close safeguard (0.65.0): with unsaved edits in at least one buffer, the
  window close affordance raises a one-time `N unsaved edits — leave anyway?`
  confirm strip (stay / leave anyway) instead of losing them; confirming
  starts a five-minute grace window so a quick double-close still closes,
  and clean buffers close without asking; pure logic in
  `src/ui/close_guard.hpp`.
- Word count (0.64.0): a live muted "N words · M chars" status-bar segment
  for the active buffer — whitespace-separated runs, trailing newline
  excluded, nothing drawn on an empty buffer; pure counter in
  `src/ui/word_count.hpp`.
- Go to line in the Ctrl+K command list (0.64.0): the Ctrl+G modal and the
  Ctrl+P palette now share the jump with the commands list.
- Tab pinning (0.63.0): right-click a tab (strip or sidebar list) and `pin`
  to move it to the front of the tab bar (accent bar on the left edge);
  pinned tabs never drop out of the tab-limit eviction; pure
  order/eviction logic in `src/ui/tab_pins.hpp`.
- Backup reminder (0.63.0): a muted one-time strip while the active buffer
  has been dirty for 20 minutes with no durable snapshot of its current
  text; dismissal holds for the session; pure decision logic in
  `src/ui/backup_remind.hpp`.
- Font size ladder (0.63.0): Ctrl+= / Ctrl+- step the console/editor font
  through a readable preset ladder (12–28 px) with a muted size toast;
  pure walk/clamp logic in `src/ui/font_zoom.hpp`.
- Focus mode (0.63.0): Ctrl+Alt+F — while the editor owns keyboard focus,
  the sidebar tool tiles hide and the banner strips dim to 55%; saved as
  settings.json `focus_mode`; pure helpers in `src/ui/focus_mode.hpp`.
- Session stats footer (0.60.0): the activity log footer sums the ring into
  one compact line — total events, error/warn counts and the
  oldest-to-newest span ("14 events · 2 errors · 6m span"); never persisted.
- Quick theme cycling (0.60.0): Ctrl+Alt+T cycles to the next skin in the
  themes panel list live (wrapping back to the first), with a theme toast.
- Update check schedule (0.59.0): the version pill tooltip and the updates
  panel show when the next automatic check fires ("next check: in 9m 41s" or
  "next check: due now").
- Status-bar uptime clock (0.58.0): a toast-free "up 1h 23m" counter since
  workspace process start.
- Settings search (0.57.0): the settings modal filters its rows and section
  headings with the palette's prefix > word-start > substring scoring; empty
  query shows everything.
- Glass surfaces (0.41.0): accent wash and top highlight on the top bar, the
  session card and the shortcuts sheet; active script row sheen; rotating
  spinner while waiting for a game or the core pipe (held still with reduce
  motion); key-cap pills in the shortcuts sheet.
- Top bar: one version pill (the window title already carries the name and
  icon), target picker, attach / sandbox, connected pill, Simple / Advanced
  segmented switch (saved), RGB chip, `?` shortcuts chip, gear, update chip
  only when a newer release exists, minimise.
- Sidebar (Advanced): session card (state, pid, mode, core version, wait
  countdown, auto-attach retries), script search, open tabs, workspace list
  with right-click menu (open, run now, queue for run, save, duplicate,
  rename, delete with confirm), tool grid (presets, history, runs, script hub,
  environment, updates, autoexec, autosave, format on save), output filters
  and copy/clear.
- Editor: tabs, line numbers, Luau syntax highlight, current-line highlight,
  Ln/Col, bookmarks (Ctrl+F2, F2 / Shift+F2), bracket matching, autocomplete
  popup (Ctrl+Space) with Roblox API members, services, classes and enums plus
  local type hints, Lua lint, Luau formatter preview, case tools, line
  tools, sort/dedupe/trim, duplicate line, move lines, indent/outdent, CRLF/LF,
  final newline, encoding/BOM badge, zoom, find / replace / replace preview,
  find in all tabs, go to line, function outline, command palette (Ctrl+P:
  files, recent, symbols, commands), run queue with history, document stats,
  edit history, save output snapshot, workspace presets, settings export /
  import, quick fix for deprecated calls, clickable breadcrumbs above the
  editor, Color3 swatches with hex and copy, status-bar color chip.
- Console: timestamped lines, levels, filter chips, error line highlighted in
  the editor, errors painted red, follow toggle, save and clear.
- Keyboard shortcuts sheet (0.41.0): F1 or the `?` chip opens a two-column
  sheet (single column at 390 px) with every chord; Settings > tools also
  opens it. Esc closes it.
- Script Hub: RoScripts and ScriptBlox, client-side filter and source buttons,
  saved-list export/import. Keyless.
- Environment panel: executor globals probe, sUNC names line
  (`N of 81 documented names present · official test must run in Roblox`).
- Attach: normal, Fishstrap and Bloxstrap clients; in-game detection from the
  process and player log (bare launch no longer reads as home, launcher logs
  rejected, teleports do not read as home); auto-attach with retries; core
  pipe with a DACL that AppContainer clients can open; 45 s pipe wait with
  countdown.
- Updates: automatic check at open, every 10 minutes and on focus; chip with
  one-line changelog only when the tag is newer; API first then redirect
  fallback; download with retries, `.part` + `Range` resume and SHA-256
  against `SHA256SUMS.txt` plus the GitHub asset digest. The plan covers
  `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe` and
  `caesium-signatures.json` and fails closed on any missing or mismatched
  file. Install re-hashes the staged files, backs up the old ones, checks
  every installed file with `certutil`, and rolls back when a copy fails or
  the new build does not start.
- Offsets: installed build hash read from `Versions\version-<hash>`, live
  table from rbxoffsets.com with exopanda fallback, per-version cache with
  SHA-256, status-bar line, fail-closed `not attaching` when the build has no
  table or a needed field is missing.

## Side by side (2026-12-19)

| | Caesium 0.41.0 | Potassium 2.7.x | Wave | Solara | Delta | Swift |
|---|---|---|---|---|---|---|
| Price | free, source on GitHub | $22.99 lifetime | ~$4.99 weekly | free | free (iOS) | unknown |
| Runs scripts inside Roblox | attach path exists, blocked by Hyperion unload on protected builds (see ATTACH_RESEARCH) | yes | yes | yes (external) | yes | claimed |
| sUNC | 81 documented names probed in the environment; official in-game test not run | 100% (WEAO) | 100% | 96% | 98% | 87% (claimed) |
| UNC | not measured | 99% | 99% | unknown | 99% | unknown |
| Functions measured in the environment | sandbox environment (Luau stdlib + task + helpers); not 241 | 241 (RoScripts Singer) | unknown | unknown | unknown | unknown |
| Decompiler | own bytecode decompiler, partial | yes, faithful | yes | unknown | yes | unknown |
| Multi-instance | one target picker; one session | yes | yes | unknown | unknown | unknown |
| Editor | tabs, Lua highlight, autocomplete popup, lint, formatter, bookmarks, outline, palette | Monaco: autocomplete, diagnostics, folding, minimap, sticky scroll, bracket colours | unknown | tabbed editor, script search, themes | unknown | unknown |
| Script Hub | RoScripts + ScriptBlox, keyless | yes | yes | built-in search | unknown | unknown |
| Extras | offsets feed, update feed, sUNC probe, Environment panel, export/import, problems view with quick fix | AI, MCP | Wave AI, Drawing overlays, multi-client attach | themes | mobile | unknown |

Sources: <https://potassium.pro/>, <https://roscripts.io/executors/potassium>,
<https://potassium-executor.com/changelog.html>,
<https://roblox-executors.com/compare>,
<https://executor-library.com/executors>,
<https://scriptblox.com/executors>,
<https://www.roshare.net/executors>,
<http://resync.club/blog/roblox-executors-compared>,
<https://www.rbxscripts.net/executors>, <https://docs.sunc.io/>.

## UI ideas taken from the community (0.41.0)

- `Disyamee/GlassUI` — glass surfaces: accent wash grad, top highlight lines,
  tinted cards. Caesium draws them from primitives in `src/ui/look.cpp`; no
  blur pass and no extra dependency.
- `dalerank/imspinner` — spinner ideas: the three-arc rotating spinner in the
  session card and status bar, static with reduce motion.
- `Elytrion/imgui-customs`, `cmdwtf/imgui_toggle` — Material-style segmented
  switch and eased hover weights already used in the top bar.
- `pthom/imgui_bundle` — command palette and markdown ideas; the palette is
  already there (Ctrl+P).
- `Patitotective/ImThemes`, `Madam-Herta/Moonlight`, `UntitledImGuiTheme` —
  palette direction for the carbon + teal default and the ten colour themes.
- `dawnpetal/VelocityUI` — the dark-first workspace hierarchy used as the
  reference for the rail + tabs + editor + console layout.

## Gaps, in the order to attack them

1. **Player execution past Hyperion.** `LoadLibraryW` is unloaded
   (`the DLL was accepted then unloaded immediately`). Public sources point to
   manual mapping without an LDR entry plus persistence, or an external
   read-only path. 0.109.0 adds a thread pool callback path (`TP_DIRECT`
   packet on the target's pool completion port) that runs the mapped code on
   an existing pool worker without a new thread or a hijacked game thread; the
   hijack path stays as the fallback. Still unproven on a live client: the
   guard's page watcher can mark mapped pages `NO_ACCESS` after DllMain. See
   `docs/ATTACH_RESEARCH.md`.
2. **sUNC official in game.** The Environment probe counts names. The official
   test script (`r.sunc.io`) must run in a real session; the three sandbox
   stubs named in `docs/VERSUS-POTASSIUM.md` are still open.
3. **Editor: minimap, folding, sticky scroll, bracket colours.** Potassium's
   Monaco set. 0.108.0 adds the minimap and bracket pair colours; 0.113.0
   adds live lint underlines, a hover message and the status bar problems
   chip; 0.114.0 adds go to declaration, find references and rename symbol;
   0.116.0 adds hover info with doc comments and full sticky scroll (the
   enclosing block headers stack in a band above the editor). 0.117.0 adds
   replace in all tabs with a preview and apply all. 0.118.0 adds signature
   help while typing arguments. 0.119.0 adds inlay hints after local
   declarations. 0.120.0 adds workspace symbols (`Ctrl+Shift+P`) and call
   hierarchy (`Shift+Alt+H`). 0.121.0 adds find and replace across the
   workspace files on disk, a matching bracket highlight and indent guides.
   0.122.0 adds go to type definition (`Alt+F12`), require links (`Ctrl+Click`
   and the `require links...` modal) and a whole word chip in the find bar and
   the Find modal. 0.123.0 adds a regex chip (`.*`) with `$1` captures, an
   occurrence highlight for the symbol under the cursor and a `todos...` modal
   for TODO, FIXME, HACK, NOTE, BUG and XXX comments. Folding is still not in
   the bundled editor and would need a custom layer; semantic tokens from the
   Luau LSP list are still open.
4. **Instance explorer.** A tree of `game` from the bridge with live property
   reads. 0.110.0 wires the panel to the core: `Explorer` walks the DataModel
   tree (3 levels, 400 rows) with the modern instance layout and the panel
   lists class, name and Lua path with filter, refresh and insert. Still
   open: property and value reads, and a live-client check of the layout.
5. **Problems view.** Done in 0.112.0: two sources in one list (live lint on
   every open tab plus the errors and warnings from the output), severity
   chips, search, copy and clear, click a row to jump to the right tab and
   line, a one-click fix for deprecated calls, `F8` / `Shift+F8` stepping, a
   `Ctrl+Shift+M` toggle, palette and Ctrl+K entries, and a count badge on the
   sidebar tile. The linter adds unused locals, unused local functions and
   unreachable code to the deprecated-call and long-line checks. Still open:
   quick fixes for the other checks and lints that need full parsing (types,
   unknown globals, shadowing). 0.113.0 adds live underlines and hover
   messages in the editor, a problems count chip in the status bar, a
   one-click `_` fix for unused locals and the built-in global write lint.
   0.115.0 adds seven more lints (local shadowing, duplicate names, duplicate
   conditions, misleading `and`/`or`, numeric `for` ranges, unbalanced
   assignments and comparison precedence) with exact spans. 0.116.0 adds a
   quick fix for `not X == Y` (wraps the comparison in parentheses). 0.117.0
   adds replace in all tabs with a preview, a `fix all` button, a quick fix
   for chained comparisons, the unused import lint and the placeholder read
   lint. 0.118.0 adds quick fixes for `and false or` and duplicate conditions
   and five more lints (deprecated globals, a global used as a local, unknown
   types and classes, duplicate table fields and keys, uninitialized locals).
   0.119.0 adds nine more lints (unknown globals, same-line and multi-line
   statements, duplicate functions, comment directives, integer parsing,
   implicit returns, table operations and format strings) with quick fixes
   for same-line statements and table operations. Still open from the Luau
   list: `DeprecatedApi` (the public API dump has no deprecated flags on
   classes or members).
6. **Multi-instance picker.** The injector lists processes and the top bar
   picks one target; several attached sessions at once (one pipe per pid) are
   not routed yet. Streamer mode is done in 0.120.0 (user name and profile
   paths masked in the output, toasts, activity log, copied output and recent
   files); purchase guard and multi-instance routing are still open.
7. **Decompiler completeness.** 0.111.0 fixes conditions (`and`/`or` chains,
   comparisons, `not a or not b`, `(a and b) or c`), `break`/`continue`, bare
   `return`, method call chains, if-expressions, `and`/`or` values, comparison
   results, repeat-until chains, tables with computed fields and the missing
   function `end`; the covered inputs live in `tests/test_core_e2e.cpp` (the
   `decomp3` block). A 0.121.0 sandbox check showed mixed `(a and b) or (c and
   d)` with calls, `next, t` and `t` generic-for iterators already decompile to
   valid Luau (nested `if`s or De Morgan form), and Luau has no `goto`
   statement. The only difference left is cosmetic: `local ok = (a and b) or
   (c and d)` prints with double parentheses.
8. **Drawing / overlay API.** `Drawing` names exist in the sUNC probe; the
   real overlay window is not implemented.
- Toast history (0.68.0): the last 50 faded toasts stay queryable in a
  mutex-guarded append + cap ring (`src/ui/toast_history.hpp`); the Activity
  log viewer shows a `recent toasts (N)` section at the bottom (time, tinted
  kind, text, newest first) with its own `clear` button.
- Hub list import/export (0.70.0): `export lists` / `import lists` next to the saved-list exchange carry the persisted favorites, recently-run history and per-listing run counters to `workspace/caesium-hub-lists.json` and back (the hub.json schema plus a `"schema":"caesium-hub-1"` mark); import merges run counters as the max of the two sides, unions favorites and leaves unknown source keys intact (`fx::hub_lists_export_json` / `hub_lists_import_json` / merge helpers in `src/ui/hub_transfer.hpp`).
- Backup now (0.70.0): a `backup now` status-bar button fires the same save the backup reminder points at, with a success toast naming the written path; a pure 60 s gate (`fx::backup_can_run_again` in `src/ui/backup_now.hpp`) skips a second run within a minute of the last one.
- Tab rename in place (0.74.0): a `rename tab...` entry in both tab context menus swaps the label for an inline edit — Enter commits, Esc cancels, click-away commits; a candidate trimmed to empty keeps the old name, trailing spaces are trimmed and interior spaces survive (`rename_tab::trimmed` / `applied` / `changed` in `src/ui/tab_rename.hpp`); a success toast names the new title.
- Hub clear recents (0.74.0): a `clear recent` button next to the hub search wipes the recently-run history — the per-listing run counters stay — with a confirmation toast naming the removed count; an empty history is a no-op notice (`fx::hub_clear_recent` in `src/ui/hub_clear.hpp`).
- Command palette recents (0.75.0): the last 5 executed commands come back as a muted `recent` section at the top of the Ctrl+K list — newest first, deduped by command id, capped with drop-oldest, persisted in settings.json as `palette_recents` (`palette_recents_push` / `palette_recents_to_settings` / `palette_recents_from_settings` in `src/ui/palette_recents.hpp`).
- Click-to-copy toast (0.75.0): clicking a toast copies its text to the clipboard — hand cursor over the toast, the click consumed instead of falling through — and a tiny success-tinted `copied` tick rides next to the text for 1.2 s (`toast_rect_contains` / `toast_hit_index` / `toast_copy_tick_visible` in `src/ui/toast_copy.hpp`).
- Session streak (0.76.0): the title bar and the diagnostics page show a `day 3` style badge — consecutive UTC days with at least one recorded session, read from the activity day set persisted in settings.json as `session_days`; today counts only if present, and an unopened-today streak anchors on yesterday instead of breaking early (`epoch_day_from_civil` / `session_days_record` / `session_streak` / `session_streak_label` / `session_days_to_settings` / `session_days_from_settings` in `src/ui/session_streak.hpp`).
- Hub game filter (0.76.0): a small dropdown next to the hub filter lists the distinct games across the current listings — picking one narrows the rows to that game, `All` clears; the filter only drops rows from the ranked list, stable order kept, an empty result drawing the muted row (`hub_games` / `hub_game_choices` / `hub_rows_by_game` in `src/ui/hub_game.hpp`).
- Word-count popover (0.77.0): the status bar's word count segment is clickable and opens a small popover above the bar with the full character/line tally of the active buffer — words, characters, characters without spaces, lines and bytes; a click anywhere else closes it, an empty buffer draws no segment and no popover (`wc_line_count` / `wc_chars_no_spaces` / `wc_popover_rows` in `src/ui/wc_popover.hpp`).
- Toast dismissal button (0.77.0): a small × in each toast's right padding kills just that toast — the close square wins the click over click-to-copy, order is preserved, a stale hit never drops the wrong toast (`toast_close_rect` / `toast_close_hit` / `toast_remove_at` in `src/ui/toast_dismiss.hpp`).
- Zoom badge (0.78.0): a tiny `125%` chip rides the status bar next to the shortcuts hint while the font-ladder zoom sits off 100 % — held two seconds after the last zoom change, then faded, plain show/hide under reduced motion; the percentage reads against the 16 px default, round-half-up, so the half-percent rungs read `88%` / `113%` / `163%` (`zoom_percent` / `zoom_percent_label` / `zoom_badge_visible` / `zoom_badge_alpha` in `src/ui/zoom_badge.hpp`).
- Unsaved-changes dot (0.78.0): a dirty tab wears a small accent dot beside its label — a pinned tab keeps its dot (pin bar left, dot right); the inline rename or an overflowing label hides it (`dots::tab_dot_visible` / `tab_dot_overflows` in `src/ui/tab_dot.hpp`).
- Duplicate tab (0.73.0): `Ctrl+Shift+D` (also in the tab context menus and the Ctrl+K palette) clones the active tab — content, path, pin state and bookmarks — with the name gaining " (copy)", inserted right after the original and activated (`dup::duplicated_name` / `clone_tab` / `duplicate_insert_index` in `src/ui/tab_duplicate.hpp`); a success toast names the clone.
- Word wrap toggle (0.73.0): `Ctrl+Alt+W` flips the editor's wrap preference, persisted in settings.json as "word_wrap" like the other toggles — absent or wrong-typed key keeps the off default (`wrap::toggled` / `from_settings` / `to_settings` in `src/ui/word_wrap.hpp`); also a settings-modal checkbox and a `toggle word wrap` palette command, with a success toast naming the new state.
- Reopen closed tab (0.72.0):
- Title-bar uptime (0.72.0): the window title gains a compact " · up 1h 02m" suffix, refreshed every 30 s; the minor unit zero-pads next to a major one (`1h 02m`, `2d 03h`), minutes-only reads unpadded (`fx::format_title_uptime` / `title_uptime_suffix` in `src/ui/title_uptime.hpp`).
- Activity log kind filter (0.71.0): three toggle chips (`info` / `warn` / `error`) at the top of the viewer; a dim chip hides its rows, the info chip covers the non-warning non-error kinds (info, success, update) and an empty result falls back to a muted "nothing matches the filters" row (`fx::log_kind_filter` / `log_kind_group` / `LogKindChips` in `src/ui/log_filter.hpp`).
- Copy log action (0.71.0): the Activity log `copy` button joins one line per visible (filtered) entry, newest first, with a `warn: ` / `error: ` severity prefix, and a success toast names the copied line count (`fx::action_log_copy_text` / `action_log_copy_line` in `src/ui/log_filter.hpp`).
- Session summary export (0.69.0): a `summary` button in the Activity log
  footer and a Ctrl+K `copy session summary` command put one compact JSON
  line on the clipboard (version, uptime, session events/errors/warns/span,
  toast counts by kind); pure builder `session_export_json` in
  `src/ui/session_export.hpp` with a fixed key order.
- Script Hub sort by runs (0.69.0): a `Sort by runs` checkbox reorders the
  visible rows by the persisted run counter, most run first, ties keeping
  the ranking order; pure stable-sort helper `hub_rows_by_runs` in
  `src/ui/hub_sort.hpp`.
- Keyboard-first Script Hub (0.68.0): Up/Down move a wrapped, clamped
  selection highlight over the ranked rows and Enter runs the highlighted
  row (top scored when none is set) while a search filter is active; pure
  helper `hub_selection_move` in `src/ui/hub_search.hpp`.
- Script Hub filter scoring and run counters (0.67.0): the hub's filter box
  ranks rows with the command-palette scoring (prefix > word start >
  substring over title, game and source, ties in listing order) and every
  row shows its persisted run count (`· N runs`, `hub.json` `"runs"`,
  incremented on Run); pure helpers in `src/ui/hub_search.hpp` and
  `src/common/scripthub.cpp`.
- Script Hub favorites and history (0.66.0): the hub window is drawn again
  from the frame loop; each row has `Star`/`Unstar`, `Run` records the
  listing in a 20-entry history, both kept in `hub.json`, and `Favorites`
  / `Recently run` filter checkboxes read it; pure helpers in
  `src/common/scripthub.cpp`.
- Exact mangled export lookup (0.66.0): `pe::export_names` / `pe::find_export`
  in `src/inject/pe_map.cpp` read the export directory of a laid-out image
  (bounds checked, forwarders reported with RVA 0) so a C++ import like
  `?AU_Crt_new_delete@std@@` matches only itself.
- Loaded-module import resolution (0.75.0): manual-map imports resolve against the DLLs the target already has loaded: `remote_module_base` merges Toolhelp, the three PEB loader lists and Psapi, `remote_loaded_export` parses the loaded module's export table inside the target (exact mangled names, ordinals, forwarders) and `scan_loaded_export_in_target` checks every loaded module for the function before any System32 mapping; a map or DllMain failure falls back to a fail-closed stub instead of aborting the inject.
- Mandatory update gate (0.80.0): a build below the minimum supported
  version (0.75.0) is refused at attach and sandbox even offline and with
  no cached answer; a newer release or pending download keeps the gate
  closed as before. The top bar shows an amber `update required` chip
  (tooltip = the reason) and the updates panel prints the reason line
  (`fx::attach_gate` / `fx::gate_chip_label` in `src/ui/update_gate.hpp`,
  `is_below_min_supported` in `src/common/version.cpp`).
- Narrow-window modals (0.81.0): the updates modal shrinks with the window
  instead of a fixed 520x360 box (`fx::fit_modal`, `fx::modal_button_width`,
  `fx::modal_child_height` in `src/ui/modal_layout.hpp`), so the mode line and
  the `check now` / `download` / `releases` buttons stay visible at 390 px.

- Attach preflight (0.82.0): every attach logs and the target card shows one
  line naming the loader (`roblox`, `bloxstrap`, `fishstrap`, `rbxstrap`,
  `voidstrap`), the signal that marks the picked copy as a loaded place
  (`client log`, `window title`, `join command line`, `home screen`), the pid
  and the next step (`preflight_line`, `game_detected_label` in
  `src/inject/preflight.hpp`); access denied names the fix depending on whether
  Caesium is elevated.
- Preflight fix (0.82.1): `preflight_line` and `game_detected_label` read the
  attach stage first, so a home-screen copy never reads `attach ready`.
- Plain release notes (0.83.0): `notes_plain` and `notes_headline` in
  `common/update_feed` drop markdown markers from GitHub bodies; the updates
  panel body and the update chip tooltip show clean text, chip line capped at
  96 characters.
- Copy diagnostics (0.84.0): the target card has a `copy diag` button (also a command palette entry) that copies the version, the attach preflight line, elevation and target counts for a bug report; `diagnostics_text` in `src/inject/preflight.hpp`.
- Copy script path (0.85.0): right-click a script in the workspace rail and pick `copy path` to put its full path on the clipboard with no stray whitespace (`script_copy_path` / `script_copy_toast` in `src/ui/script_menu.hpp`).
- Script rail ranking and match count (0.86.0): the workspace rail filter ranks like the Script Hub and Ctrl+K palette (prefix, word start, or substring) and the header shows `shown/total` while filtering (`script_filter_match` / `script_filter_count` / `script_filter_label` in `src/ui/script_menu.hpp`).
- Rail search feedback (0.87.0): the search field draws an `x` clear button inside its edge, Esc clears the field, Enter opens the first visible script, and the no-match state names the query (`script_first_match` / `script_filter_empty` in `src/ui/script_menu.hpp`).
- Background inject and hijack budget (0.88.0): `inject::inject` runs on a worker thread so the window keeps pumping during a guarded inject; hijacked calls are capped per inject and pipe connects use 500 ms quick tries.
- Recently closed files (0.89.0): closing a tab with a path remembers it in a deduped stack of 8; the palette's `reopen closed file` (`Ctrl+Alt+O`) restores the latest and reports `file is gone` if it vanished (`recent_files_push` / `recent_file_label` in `src/ui/recent_files.hpp`).
- Line-length ruler chip (0.89.0): a small `col 80` chip rides the status bar whenever the active line crosses column 80 (tabs count as 4, exactly 80 does not cross) (`ruler_mark` / `ruler_overhang` in `src/ui/line_ruler.hpp`).
- Idle auto-save (0.90.0): the active tab saves itself after the edit goes quiet for the autosave interval (`auto_save` setting, default on); scratch tabs and pathless tabs are skipped and the `autosaved <name>` toast fires only when the write cleared the dirty flag (`auto_save_should_fire` / `auto_save_label` in `src/ui/auto_save.hpp`).
- Session word count (0.90.0): with more than one tab open the status bar left side shows the running total across tabs as `123w 4567c` (`session_word_line` in `src/ui/session_words.hpp`).
- Close other tabs (0.91.0): the tab context menu's `close other tabs` closes every non-pinned tab except the clicked one through the regular close path and toasts the count (`close_other_indices` in `src/ui/close_others.hpp`).
- Close-guard summary (0.91.0): the close-confirmation dialog adds a muted line naming what is at stake (`1 of 5 tabs has unsaved edits`) (`close_guard_session_summary` in `src/ui/close_guard.hpp`).
- Crash recovery snapshots (0.92.0): every dirty tab writes `recovery-<name>.lua` in the Caesium temp directory at most every 10 s, a save deletes its recovery file, and the next start toasts `N unsaved tabs recovered`; the palette gains `open last recovery file` and `clear recovery files` (`recovery_file_name` / `recovery_should_snapshot` in `src/ui/recovery.hpp`).
- Runs next to the streak (0.92.0): the title-bar streak badge and diagnostics streak line add the session total (`1 run` / `N runs`, `hub_runs_label` in `src/ui/session_streak.hpp`).
- Inject fix, network stack (0.93.0): the PSAPI module list merges unconditionally so a module the game loaded resolves against the real copy; a genuinely absent network-stack module is never manual-mapped and its import gets the fail-closed stub.
- WinHTTP loads at runtime (0.94.0): `core.dll` no longer statically imports `winhttp.dll`; all 13 functions resolve at first use in `src/common/http.cpp`, and script HTTP fails cleanly with `winhttp.dll is not available in this process` when the host lacks it.
- Hyperion thread hijack end to end (0.95.0): the hijack stub's `done` flag displacement counts the trailing imm32, the injector polls up to 5 s every 40 ms for a thread parked in the main image or engine/Hyperion modules, mapped images register `.pdata` with `RtlAddFunctionTable` for SEH, and protected targets go straight to hijack.
- Hijack watcher pause (0.96.0): `hijacked_call` suspends the watcher threads for the whole hijack window and resumes them on every exit path; a timed-out hijack reports the stub page's live protection through `VirtualQueryEx` when it shows NOACCESS/PAGE_GUARD.
