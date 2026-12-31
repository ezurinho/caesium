0.132.0 - Repo agent sharper: new doc_paths check (every backticked repo path in README and docs exists; 215 in this repo) and new fix_docs_paths action (rewrites a broken path to the one file with the same basename, reports cannot resolve otherwise); time-aware recency in the recent and learned rates (each history row weighs 0.5^(age / 3 days), so fresh outcomes matter more than old ones); per-check timings in the observation (check_times) and the slowest check saved in memory and shown by --agent-status and the panel; the real run fixed the stale player memory path in docs/SUNC.md (now src/common/player_memory.hpp) and added the new round note to the README docs index. Real run: agent: verify repo checks · hit rate 100% (20/20) · 0 blocked. Tests: test-portable 84/84 (3 new agent tests), test-ui 184/184, test-common 112/112, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; the 588 renders from 0.131.0 stay in place (renders skipped while a game was running on the PC); research in docs/research/round-0.132.0.md.
0.131.0 - Repo agent sharper and faster: new docs_anchors check (markdown anchors in README and docs resolve to heading slugs, GitHub-style with duplicate suffixes), new release_inputs check (installer scripts, updater, signatures, licence, README, limitations and the Lua examples exist and are not empty), new render_refs check (every -name capture named in docs/BUILD.md has a PNG in docs/renders); new fix_docs_anchors action rewrites a broken anchor to the exact heading slug when the heading matches ignoring case and reports cannot resolve otherwise; learning multiplies learned_rate by a failure-streak factor (0.92 after one failure, 0.84 after two or more), shrinks the explore factor with the failure count (0.6, 0.48, 0.384) and every fifth cycle tries a close second action (at least 70% of the top score, top confidence >= 0.75) to learn about it; the English scan shares the file cache and the observation records the slowest check (slowest_check, slowest_check_ms). Real run: agent: verify repo checks · hit rate 100% (16/16) · 0 blocked. Tests: test-portable 81/81 (3 new agent tests), test-ui 184/184, test-common 112/112, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; 588 hidden renders at six sizes; research in docs/research/round-0.131.0.md.
0.130.0 - Repo agent sharper: new readme_flags check (every --agent-* flag in src/ui/main.cpp is listed in the README command block) and new fix_readme_flags action (adds the missing flag lines, idempotent, dry run); new workflows_pinned check (every uses: is pinned to a 40-hex commit SHA and each workflow has a permissions block); sharper memory check (valid retry_after, context tries never exceed kind tries, history rows have ts, kind and context); new clear_stale_blocks action clears blocked actions whose check now passes; learning adds context-aware recency (learned_rate = 0.35 kind + 0.20 recent kind + 0.30 context + 0.15 recent context), a cooldown that doubles per extra failure (6 h, 12 h, 24 h, 48 h cap) with --agent-cooldown <sec>, memory keeps the cycle count and the last observation (version, checks, passed, failed, duration, chosen action), and status, JSON, CLI and the panel show the learned rate, cycles and last observation; observation reads the git branch and short commit from .git as git. Real run: agent: verify repo checks · hit rate 100% (12/12) · 0 blocked. Tests: test-portable 78/78 (4 new agent tests), test-ui 184/184, test-common 112/112, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; 588 hidden renders at six sizes; research in docs/research/round-0.130.0.md.
0.129.0 - Repo agent learns faster: new docs_links check (relative links in README and docs resolve and use /) and new fix_docs_links action (repairs a broken link by unique basename match, normalizes backslashes, reports cannot resolve honestly, runs per file); sharper docs_index (sorted, no duplicates, description required) and fix_docs_index (insert, sort, dedupe, fill empty descriptions, keep hand-written ones); learning blends the Laplace kind rate with a recency-weighted rate over the last 12 outcomes and a per-context rate, keeps a failure streak that resets on success, blocks a (kind, context) pair for a six-hour cooldown and retries it once as an explore candidate with a 0.6 score factor, picks the next ranked action while the top one is blocked, and rebuilds context stats from old history; status and the panel show per-kind confidence tries/(tries+2), streak, context rows and blocked retry times; observation shares one file cache and records duration_ms. Real run: agent: verify repo checks · hit rate 100% (8/8) · 0 blocked. Tests: test-portable 74/74 (4 new agent tests), test-ui 184/184, test-common 112/112, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; 588 hidden renders at six sizes; research in docs/research/round-0.129.0.md.
0.128.0 - Repo agent: a self-learning agent with no LLM that observes the repo's light checks, decides with rules, fixes safe failures and learns from every outcome in agent-memory.json. New src/agent.hpp and src/agent.cpp (cae::agent: observe, decide, act, learn, run_cycle, status, memory and JSON helpers); CLI flags --agent-run, --agent-status, --agent-json, --agent-dry-run, --agent-reset and --agent-root; the sidebar one-line row, Settings row, Ctrl+P and Ctrl+K entries and the Repo agent panel with run cycle and dry run. Real checks: version consistency, README truth, render count, docs index, simple English, signatures, fixtures, settings, memory, CI workflows and pinned dependencies. Safe actions: sync version strings, update the render count, add missing round docs to the README index, write fresh memory and verify repo checks. Learning: Laplace rate (wins+1)/(wins+losses+2), block after two failures for the same kind and context, a success clears the block, history capped at 200. New -agent and -agentlight renders at six sizes (588 total). Tests: test-common 112/112, test-ui 184/184, test-portable 70/70, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; research in docs/research/round-0.128.0.md.
0.127.0 - API hover, read-only writes and deprecated enum items. Hovering a Roblox API member, enum, enum item or class name now shows a tooltip with its kind, owner, type or signature and a `read-only` or `deprecated` note (`part.Mass` -> `property 'Mass' on Part · float` / `read-only`, `Enum.Technology.Legacy` -> `enum item 'Legacy' on Enum.Technology` / `deprecated`, `Instance.new("Part")` -> `class 'Part' · inherits FormFactorPart`). The tooltip uses the same receiver resolution as the API lints and works offline from the bundled API dump. The linter gets two more API checks: a write to a read-only property (`part.ClassName = "Part"`, `part.Mass = 10`, `workspace.Terrain = nil` -> `property 'Mass' on Part is read-only`) and a deprecated enum item (`Enum.Technology.Legacy`, `Enum.SortOrder.Custom`, `Enum.Technology:FromName("Unified")`). The API data now keeps 543 read-only members and 171 deprecated enum items in their own `#readonly` and `#deprecated_enums` sections. Tests: test-common 112/112, test-ui 183/183, test-portable 61/61, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; research in docs/research/round-0.127.0.md.
0.126.0 - Roblox API lints: unknown members, enum items, dot calls and deprecated members. The linter now checks scripts against the bundled Roblox API dump: an unknown member on a known class (`part.Anchord = true` -> `unknown member 'Anchord' on Part; did you mean 'Anchored'?`), an unknown enum or enum item (`Enum.Material.plstic`, `Enum.Materail`, `Enum.Material:FromName("plstic")`), a method called with `.` instead of `:` (`part.Destroy()`), an event or property called with `:` (`part:Touched()`), a bad property name in `GetPropertyChangedSignal("Colr")`, and a deprecated member (`part:Remove()`, `humanoid:LoadAnimation(...)`, `model:SetPrimaryPartCFrame(...)`). Receivers come from `game`, `workspace`, `Instance.new("X")`, `game:GetService("X")`, `FindFirstChildOfClass("X")`, typed locals and parameters, `:Clone()` and property or method return types; reads stay quiet unless the name is a near miss, `:` calls and writes are strict, and a lowercase first letter is accepted for reads and `:` calls. The Problems view gets a `fix` button for case-only API names and for a dot method call, and `fix all` applies both. The API data now keeps deprecated and hidden scriptable members (such as `BasePart.Position` and `TextLabel.Font`) in their own sections so they stay valid. Tests: test-common 110/110, test-ui 182/182, test-portable 60/60, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, test-vm-hook 6/6, ctest 7/7; research in docs/research/round-0.126.0.md.
0.125.0 - VM hooks: hash scan and inline detour (first step of #28). New `src/core/vm_hook.{hpp,cpp}` finds `luau_load`, `lua_resume` and `luaD_throw` in `RobloxPlayerBeta.dll` by byte pattern and FNV-1a hash (no hardcoded RVA), checks the hash before patching, installs a 14-byte absolute jump and builds a trampoline with a small x86-64 length decoder (rel32 and RIP-relative relocation, short branch expansion, fail closed on unknown opcodes), and restores the prologue on disarm. In Player mode the engine arms the hooks after the pipe opens, logs every `luau_load` chunk name and script size to the core log, counts `lua_resume` and `luaD_throw`, reports `vm_hooks` in diagnostics and disarms on stop. `caesium-signatures.json` can override the fingerprints with a `vm_hooks` array. Running a script inside Roblox is not wired yet. New `test-vm-hook` 6/6; test-common 106/106, test-ui 181/181, test-portable 59/59, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 7/7; research in docs/research/round-0.125.0.md.
0.124.0 - Big UI/UX pass: simple mode, clear inputs and clean copy. Simple mode is truly simple: the top bar has a two-segment `simple | adv` switch (wide bars say `simple | advanced`), the update chip only shows when an update needs attention, themes and help live in Advanced mode, and Simple mode hides the minimap, the technical status chips, the backup-now pill and the shortcut hints. The settings modal opens with a `simple mode · basic options only` banner and an `advanced` button and shows only the basic rows; Advanced mode keeps every panel and option. Modal text fields sit on a darker well so an unfocused field still reads as a field. Toasts measure their text so the first frame never clips, and each toast has its own window name so the stack stays separate. The `disconnected` status segment is a button that attaches. The welcome card lists up to three recent files. Replace and format previews color `-` lines red and `+` lines green, and every `->` is now `→`. The Script Hub buttons are `export results` / `import results` and `export stars` / `import stars`, right-aligned with tooltips. The command palette says `theme` instead of `skin`, both palettes name the query in their empty state, the Problems footer is shorter, and the shortcuts sheet descriptions no longer cut off. Tests: test-common 106/106, test-ui 181/181, test-portable 59/59, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 570 hidden renders at six sizes, 0 failures; research in docs/research/round-0.124.0.md.
0.123.0 - Regex search, occurrence highlight and todos. The find bar and the Find modal get a `.*` chip for ECMAScript regular expressions next to `Aa` and `W`; `$1`..`$9`, `$&` and `$$` work in the replacement, whole word adds the same boundary check, and a bad pattern shows `bad pattern: ...` in the status line. The editor now highlights every use of the symbol under the cursor with a soft accent wash (`occurrence_highlight` setting, on by default, with a settings row, a palette entry and a Ctrl+K command). `todos...` lists every TODO, FIXME, HACK, NOTE, BUG and XXX comment in the open tabs or the workspace files, with tag colors, a filter box, `open tabs` / `workspace files` chips and click or Enter to jump to the line. New `-regex`, `-occurrences` and `-todos` renders. Tests: test-common 106/106, test-ui 179/179, test-portable 59/59, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 570 hidden renders at six sizes, 0 failures; research in docs/research/round-0.123.0.md.
0.122.0 - Go to type definition, require links and whole word search. Alt+F12 resolves the symbol under the cursor: a `type Name = ...` or `export type Name = ...` alias in the active tab or another open tab jumps to the alias line, a Roblox class or enum opens a Type definition modal with a filter box and every property, function, event and callback, and a builtin type shows a toast. Ctrl+Click on a `require("...")` string opens the target file, and `require links...` lists every require in the tab with line:col, the resolved target and a found or missing badge; the editor underlines every require string (accent when the file exists, warning when it is missing) and paths follow the Luau require-by-string rules (./, ../, @self/, @game/, a leading / and bare paths; exact path, .luau, .lua, /init.luau, /init.lua). The find bar and the Find modal get a W chip for whole word search, and replace, replace all, the replace preview and the workspace search and replace follow it. The Ctrl+K chain is split so MSVC no longer hits the block nesting limit, and go to type definition and require links run from the palette and the Ctrl+K list. New `-typedefs` and `-requirelinks` renders. Tests: test-common 103/103, test-ui 179/179, test-portable 58/58, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 552 hidden renders at six sizes, 0 failures; research in docs/research/round-0.122.0.md.
0.121.0 - Find in workspace files, bracket highlight and indent guides. The Find modal (Ctrl+Shift+F) now has two scope chips: open tabs and workspace files. The workspace scope searches every .lua and .luau file in the workspace folder on disk, shows relative:line:col rows with a preview, and Enter or a double-click opens the file in a tab and jumps to the match. Replace all previews the rows and apply all rewrites the changed files on disk, keeps open tabs in sync, toasts `replaced N matches in M files` and records the change in the edit history. The editor now highlights the bracket at the cursor and its partner with a soft accent box (a lone bracket gets a warning box) and draws faint indent guides in the leading whitespace, with an `indent_guides` setting, a settings row, a palette entry and a Ctrl+K command. The Ctrl+K list now runs goto declaration, find references, workspace symbols, call hierarchy and rename symbol, and lists find in all tabs and replace in all tabs. New `-wsearch`, `-wreplace`, `-brackets` and `-guides` renders. Tests: test-common 100/100, test-ui 179/179, test-portable 57/57, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 540 hidden renders at six sizes, 0 failures; research in docs/research/round-0.121.0.md.
0.120.0 - Workspace symbols, call hierarchy and streamer mode. Ctrl+Shift+P opens a search box over every function, method, local and for loop name in every open tab; matches rank prefix first, then word start, then substring, and Up/Down, Enter or a click jumps to the tab, line and column. Shift+Alt+H shows the call hierarchy of the function under the cursor: who calls it across the open tabs (with the enclosing function name or top level) and what that function calls, with clickable rows. Streamer mode is a settings toggle, palette entry and Ctrl+K command that hides your Windows user name and profile paths (C:\Users\you\... becomes ~\...) in the output, toasts, activity log, copied output and recent files. New `-wsym`, `-callhier` and `-streamer` renders. Tests: test-common 97/97, test-ui 178/178, test-portable 55/55, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 516 hidden renders at six sizes, 0 failures; research in docs/research/round-0.120.0.md.
0.119.0 - Nine more Luau lints, two quick fixes and inlay hints. The linter now flags unknown globals, a second statement on the same line without a semi-colon, a statement that continues at or left of its start column, duplicate functions in one block, bad comment directives (with a did-you-mean suggestion), integer literals that overflow or lose precision, functions that can fall off the end while another path returns a value, table.insert/remove/move/create mistakes and bad string.format, string.pack, string.match/gsub and os.date formats. The Problems view gets quick fixes for same-line statements (moves the statement to its own line with the block indentation) and table operations (`table.insert(t, #t + 1, v)` becomes `table.insert(t, v)`, index 0 becomes 1), and both run in `fix all`. The editor shows inlay hints: after a local declaration with no type, the inferred type appears in a faint color (`local Players = game:GetService("Players")` shows `: Players`), with an `inlay_hints` setting, a settings row, a palette entry and a Ctrl+K command. New `-inlay` and `-lints3` renders. Tests: test-common 94/94, test-ui 178/178, test-portable 55/55, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 498 hidden renders at six sizes, 0 failures; research in docs/research/round-0.119.0.md.
0.118.0 - Signature help, two more quick fixes and five lints. While you type arguments inside a call, a small popup under the line shows the function name, every parameter with the active one highlighted and the return type; it reads functions in the file, the Roblox API dump through the receiver (game, workspace, script, Instance.new, IsA, local type hints) and the builtins (task, string, table, math, os, coroutine, utf8, debug, buffer), and has a signature_help setting, a settings row, a palette entry and a Ctrl+K command. The Problems view gets quick fixes for dead `and false or` / `and nil or` parts and duplicate `elseif` branches, and both run in `fix all`. The linter now flags deprecated globals (wait, spawn, delay as values, ypcall, elapsedTime, printidentity, DebuggerManager, stats, version, Game), a global that is only used in one function, unknown types and classes (type, typeof, Instance.new, IsA, GetService), duplicate table fields and keys, and locals that are never initialized or assigned. New always-on-top toggle in settings, the palette and the Ctrl+K list. New `-sighelp`, `-sighelp-api` and `-lints2` renders. Tests: test-common 87/87, test-ui 177/177, test-portable 55/55, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 486 hidden renders at six sizes, 0 failures; research in docs/research/round-0.118.0.md.
0.117.0 - Replace in all tabs, fix all and more lints. The Find in all tabs modal (Ctrl+Shift+F) now has a replace row and a replace all button; Ctrl+Shift+H opens it with the replace field focused. Replace all opens a preview with the total matches, how many tabs change and up to 6 tab:line "before" -> "after" rows; apply all rewrites every open tab, marks them dirty, rebuilds the Problems view, toasts `replaced N matches in M tabs` and records the change in the edit history. The Problems view gets a `fix all` button that applies every safe fix in open tabs (deprecated calls, unused locals and imports, `not X == Y` and chained comparisons) and a quick fix for chained comparisons (`a == b == c` becomes `(a == b) == c`). The linter now flags unused imports (`import 'M' is never used; remove it or prefix with '_'`) and reading the `_` placeholder (`reading '_' uses the placeholder value; use a real name`). New `-replace-tabs`, `-replace-tabs-preview` and `-fixall` renders. Tests: test-common 79/79, test-ui 176/176, test-portable 55/55, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 468 hidden renders at six sizes, 0 failures; research in docs/research/round-0.117.0.md.
0.116.0 - Hover info, full sticky scroll and comparison fix. Hovering a local, function, method, parameter or for loop variable shows a tooltip with its kind, name, line, declaration preview and doc comment (`---` lines or a `--[[ ... ]]` block above it). The block headers that hold the cursor now stack in a band above the editor when they scroll out of view (outermost first, up to 3 rows, click a row to jump to its opener line), and the band reserves its own space so no code is covered. The Problems view `fix` button now also wraps a `not X == Y` comparison in parentheses. New `-hover` and `-sticky` renders. Tests: test-common 76/76, test-ui 175/175, test-portable 54/54, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 450 hidden renders at six sizes, 0 failures; research in docs/research/round-0.116.0.md.
0.115.0 - More Luau lints: shadowing, duplicates, ranges and comparisons. The linter now flags a local that shadows another local in the same function, the same name twice in one declaration, a repeated condition in an if/elseif chain, `and false or` / `and nil or`, numeric for loops that never run or run once or have step 0, unbalanced local or plain assignments (calls and `...` stay quiet), and `not X == Y` or chained `==`/`~=` comparisons without parentheses. Every finding carries its line, column, length and token, so the Problems view lists it and the editor underlines the exact span. New `-lints` render. Tests: test-common 74/74, test-ui 174/174, test-portable 53/53, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 438 hidden renders at six sizes, 0 failures; research in docs/research/round-0.115.0.md.
0.114.0 - Symbol navigation: go to declaration, find references and rename. F12 or Ctrl+Click on a local, a function, a method, a parameter or a for loop variable jumps to its declaration; Shift+F12 opens a References list with every use of the symbol under the cursor (line, column and a line preview, click a row to jump); Ctrl+F12 opens a rename box that renames the declaration and every use in the tab, keeps the cursor near its place and records the change in the edit history. The scanner skips comments, strings, member access, table field keys and shadowed names, and member calls find their `function M.name(` or `function M:name(` declaration. Palette entries, the Ctrl+K list, the shortcuts sheet and the settings table list the new keys. Modal footer hints now ellipsize on narrow windows instead of clipping. New `-references` and `-rename-symbol` renders. Tests: test-common 68/68, test-ui 173/173, test-portable 53/53, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 432 hidden renders at six sizes, 0 failures; research in docs/research/round-0.114.0.md.
0.113.0 - Editor diagnostics: live underlines, status bar chip, unused-name fix and built-in write lint. The active tab is linted as you type and every finding draws on the code itself: a gutter bar, a soft wash and a zigzag under the token (or the whole trimmed line for code after a return), with the message on hover; columns follow tabs and UTF-8. The status bar shows a `N errors M warnings` chip with a red or amber dot that opens the Problems view (hidden on the compact bar and when space is tight). The Problems view `fix` button now also prefixes an unused local or local function with `_` (toast `renamed 'x' to '_x'`), and the linter flags writes to built-in globals like `math = {}` with a clear message. Findings carry column, length and token so search matches the token too. The new `-underlines` capture joins the render set and the problems previews clear a stale selection. Tests: test-common 64/64, test-ui 173/173, test-portable 53/53, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 420 hidden renders at six sizes, 0 failures; research in docs/research/round-0.113.0.md.
0.112.0 - Problems view: live lint, filters, quick fix and F8. The Problems panel now shows two sources in one list: live lint on every open tab (deprecated wait/spawn/delay calls, unused locals and local functions, code after a return or break that never runs, lines over 120 characters) plus the errors and warnings from the output, with a run lint line dropped while the live row for the same tab line is visible. Header chips (all, errors, warnings), a search field, copy of the visible rows and clear of the output problems; each row shows a severity dot, its location (script.lua:9, game.lua:12, line 7, output) and the message. Click a row to jump to the right tab and line, press fix on a deprecated call to rewrite every wait, spawn and delay call in that tab, press F8 to step through the list (Shift+F8 back), Ctrl+Shift+M to toggle the view; the palette, the Ctrl+K command list and the sidebar tile open it too, and the tile wears a count badge. The linter gains the unused-local and unreachable-code checks and marks each finding with its kind. The toast and word-count renders no longer inherit the Problems modal. Tests: test-common 60/60, test-ui 171/171, test-portable 53/53, test-core-e2e 2/2, test-inject 35/35, test-update 3/3, ctest 6/6; 414 hidden renders at six sizes, 0 failures; research in docs/research/round-0.112.0.md.
0.111.0 - Decompiler fixes: conditions, loops, boolean values and tables. The decompiler now prints real code for the patterns common Roblox scripts use: and/or conditions with comparisons (`if (a == 1) or (b == 2) then`, `if (a and b) or c then`, `if not player or not player.Character then`, `while a and b do`), break and continue inside loops (including a plain JUMP to the loop exit or back edge, and generic for loops that end after FORGLOOP), bare `return`, method chains without a doubled self argument (`obj:FindFirstChild("A"):GetChildren()`), parenthesised string bases (`("value: %*"):format(x)`), if-expressions (`local x = (if a then b else c)` and nested ones), short-circuit and/or values (`a and f()`, `a and b or c`), comparison results (`local ok = a > 1 and b < 5`, `return a == b`, three-term chains), repeat-until chains with constants between the jumps, table literals with computed fields (`local cfg = { enabled = true, name = (a or "default"), count = ((0 < b) and b or 0) }`), and every function now ends with `end` so `loadstring(decompile(fn))` compiles. Tests: test-common 56/56, test-core-e2e 2/2 (new decomp3 block: 25 checks plus a loadstring compile check for all 25 functions), test-portable 53/53, test-ui 167/167, test-inject 35/35, test-update 3/3, ctest 6/6; 408 hidden renders at six sizes, 0 failures; research in docs/research/round-0.111.0.md.
0.110.0 - Live instance explorer and modern instance layout. The instance explorer panel now shows the real game tree: the workspace sends the new Explorer frame (type 13) to the core, the player bridge walks the DataModel through the live offsets table and returns up to 400 rows over 3 levels (services, their children and grandchildren) with class, name and a Lua path, and the panel lists them with a filter (match count in the subtitle, no-matches empty state), refresh and insert-at-cursor. The memory reader now understands the modern instance layout: Instance.NameContainer -> MSVC std::string (length at +0x10, heap pointer for 16 or more chars), Instance.ClassDescriptor -> ClassName -> string, and Instance.ChildrenStart -> children container with 16-byte shared_ptr entries; offset tables without those fields keep the old inline name and 8-byte child array. The explorer opens from the palette (instance explorer...), the Ctrl+K command list and the sidebar tool tile; in the sandbox it answers that a live Roblox session is needed. Tests: test-common 56/56 (new modern layout and tree walk test, offsets test now 12 fields, explorer frame round trip), test-core-e2e 2/2 (sandbox Explorer reply), test-portable 53/53, test-ui 167/167, test-inject 35/35, test-update 3/3, ctest 6/6; 408 hidden renders at six sizes including -explorer-filter, 0 failures; research in docs/research/round-0.110.0.md.
0.109.0 - Inject fix: thread pool callback path. Hyperion kills every new thread that starts in private memory with 0xC000071C, and the hijack path also fails when no game thread is parked in the main executable (menus, loading screens). The injector now queues a TP_DIRECT packet on the target's thread pool completion port: the pool's own worker calls the mapped code, so no new thread is created and no game thread is suspended or redirected. It finds the pool through the target's TpWorkerFactory handles (handle list -> duplicate -> type name -> worker factory info -> FULL_TP_POOL.CompletionPort) and posts with NtSetIoCompletion; the hijack path stays as the fallback. The mapped image and mapped helper DLL code pages are re-armed before every call, and manual_inject opens the target with PROCESS_DUP_HANDLE. CAESIUM_POOL_OFF=1 skips the pool path, CAESIUM_POOL_ONLY=1 uses only it. Tests: test-inject 35/35 (new inject-target-pool.exe target and manual_map_pool_callback_path_runs_on_a_thread_pool_worker), test-common 55/55, test-portable 53/53, test-ui 167/167, test-core-e2e 2/2, test-update 3/3, ctest 6/6; 402 hidden renders at six sizes, 0 failures; research in docs/research/round-0.109.0.md.
0.108.0 - Editor minimap and bracket pair colors. A thin code preview now sits on the right of the editor: one small bar per line (placed by indentation, sized by length, colored by line kind: plain, comment, string, keyword), a rounded box for the visible lines, and a click or drag on the map jumps to that line. It hides on narrow windows and on the welcome panel; toggle it with Ctrl+Alt+M, the minimap settings row, or the palette, and it is saved in settings.json as minimap (default on). The editor now colorizes bracket pairs by nesting depth: an opener and its matching closer share a color, cycling through four colors, with a new Lua tokenizer (common/luau_tokens) for comments, strings (short quotes and long brackets), numbers (hex, decimals, exponents), names, punctuation and brackets. Tests: test-portable 53/53 (new minimap and tokenizer tests), test-common 55/55, test-ui 167/167, test-core-e2e 2/2, test-inject 34/34, test-update 3/3, ctest 6/6; 402 hidden renders at six sizes including -minimap and -minimap-off, 0 failures; research in docs/research/round-0.108.0.md.
0.107.0 - Decompiler rewrite and clean sandbox exit. caesium-sandbox.exe no longer crashes on exit: the sandbox destructor called FreeLibrary(caesium-core.dll) while the engine thread was still leaving run(), and CaesiumShutdown now waits for the worker thread before closing its handle. The decompiler now prints real parameter and local names (scripts compile with debugLevel 2), local declarations and assignments, if/else/end with correct indentation, while loops, repeat ... until loops, numeric and generic for loops with real loop variable names, table literals ({ a = 1, b = 2 }, { 10, 20, 30 }), field writes (t.c = 3, obj.Name), method calls (obj:Fire(v)), multiple results (local q, r = math.modf((a / b))), varargs (select("#", ...), return n, ...) and nested functions; comparison jumps read the right register from the AUX word, JUMPXEQK reads the NOT bit and constant index, and == negation prints ~=. The serialized bytecode path now reads child protos as function ids, debug names as string ids, and live table constants and import names, so decompile(compilebytecode(src)) works for chunks with strings, tables and child functions. The disassembler prints a locals line. test-core-e2e now has 2 tests including sandbox_cli_diagnose_exits_clean (runs caesium-sandbox.exe --diagnose hidden, exit code 0, JSON has version and mode sandbox); test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 2/2, test-inject 34/34, test-update 3/3, ctest 6/6; 390 hidden renders at six sizes, 0 failures; research in docs/research/round-0.107.0.md.
0.106.0 - UI polish: depth and clearer states across the workspace. The top bar target picker is a rounded field with a status dot (green with a breathing ring when a loaded game is found, amber on the home screen, faint when nothing runs) and the same height as its buttons; the live session pill gets a breathing ring; the brand mark gets a soft accent glow. The sidebar gets a surface gradient, a hairline rule after every section label, rounded icon tiles on workspace scripts, rounded icon containers on the tool tiles and a glow behind the active tab row; the tab list stops above the pinned tool grid so it never draws over the tools. The active tab gets a soft accent wash under a 3 px bar, the console header gets a sheen and a hairline, warning and error rows get a tinted background with a left bar, and the empty state gets a rounded glyph tile. Dialogs and palettes get a 2 px accent top line, the selected palette row gets a border and glow bar, every focused input gets one accent ring, the welcome panel gets a dot grid and a soft card, and toasts get a top highlight. Simple and advanced modes: the header switch (simple | advanced) is visible at every width and saves the choice in settings.json; simple keeps the basic workspace (no sidebar, no rgb chip, no rgb cycle toggle, basic settings rows only) and advanced shows every panel, fine setting and debug tool (focus mode, window and overlay opacity, Environment, Diagnostics, Activity, Presets, History, Stats, settings export/import, full shortcut table); the settings search hides advanced rows in simple mode and the section headers follow. test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; 390 hidden renders at six sizes including -settings-advanced, 0 failures; research in docs/research/round-0.106.0.md.
0.105.0 - Editor helpers: a quick fix that rewrites deprecated wait/spawn/delay calls to task.wait/task.spawn/task.delay (the linter now also flags calls inside expressions like return wait(1) and skips backtick strings); a clickable breadcrumb bar above the editor with the block headers that hold the cursor (function, if, for, while, do, repeat; strings, comments and one-line if expressions skipped; sticky header now also knows repeat and do); Color3 swatches: a colors in file... list with swatch, #RRGGBB hex, line, column, literal text, copy button and click-to-jump, plus a status-bar swatch chip for the cursor line that copies the hex; replace preview is now linear instead of rescanning from byte 0 for every match. test-common 55/55, test-portable 50/50, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; 384 hidden renders at six sizes including -colors and -crumbs; research in docs/research/round-0.105.0.md.
0.104.0 - Pipe security and a smaller UI code base: the workspace pipe now asks for a random session token in the first frame (Auth, message type 12); the host writes it to %APPDATA%\Caesium\session-<pid>.token before it loads or injects the core, the core rejects a wrong token or a missing Auth frame and keeps accepting clients, and stale token files are cleaned on start. The pipe DACL now grants individual read/write data and attribute rights instead of GENERIC_READ|GENERIC_WRITE, so clients cannot create pipe instances (FILE_CREATE_PIPE_INSTANCE shares the FILE_APPEND_DATA bit); the client opens the pipe at identification level. app.cpp is split into app_util.cpp, app_hub.cpp, app_palette.cpp and app_editor.cpp (9,445 lines to 5,032 in app.cpp). New tests for the token round trip, the DACL rights and the auth rejection path; test-common 52/52, test-portable 43/43, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; research in docs/research/round-0.104.0.md.
0.103.0 - Sandbox scheduler, Roblox datatypes and API-aware completion: task.wait yields the script thread and the engine wakes it after the real delay, task.spawn runs until the first yield, task.defer runs at the end of the cycle, task.delay waits real time, task.cancel stops a waiting thread; scripts that wait at top level return a Result with a pending count and keep running, and the new Drain message (caesium-sandbox.exe --wait <seconds>) waits for the queue; Vector3, Vector2, Color3, UDim, UDim2, Enum, BrickColor, CFrame, TweenInfo, NumberRange, NumberSequence, ColorSequence, Ray, Region3, Rect, Random, PhysicalProperties, Font, Axes, Faces, Vector3int16 and Vector2int16 work with real math and typeof names; Instance.new takes a parent, Clone copies children, IsA knows superclasses and common classes get default properties; completion reads the Roblox API dump (978 classes, 7,335 members, 682 enums) for services, classes, enums and class members, plus local type hints from the open document, auto-opens on . : " ', and closes GetService("...") / Instance.new("...") calls; test-common 51/51, test-portable 43/43, test-ui 167/167, test-core-e2e 1/1, test-inject 34/34, test-update 3/3, ctest 6/6; research in docs/research/round-0.103.0.md.
0.102.0 - Auto-update replaces every app file, not only the exe: caesium.exe, caesium-core.dll, caesium-sandbox.exe and caesium-signatures.json are downloaded, checked against SHA256SUMS.txt and the GitHub asset digest, re-hashed before install, backed up, checked after copy with certutil, and rolled back when a copy fails or the new build does not start; the release workflow uploads the sandbox runner and the signature list too; new offline tests (portable plan and script tests, Windows installer-script run, verify-update.py --self-test); test-portable 41/41, test-ui 167/167, test-common 51/51, test-update 3/3, ctest 6/6.
0.101.0 - New look for the whole workspace: shared colors, spacing and rounded corners; a top bar that never overlaps from 390 px to 1920 px; one dialog shell with a title, subtitle, close button and footer hint plus a dim layer behind it; theme cards with live previews and WCAG AA contrast on all 9 themes; script hub cards; redrawn palettes, find bar and go to line; a welcome panel on fresh scratch tabs; Segoe UI Bold and Bahnschrift titles. test-ui 167/167, test-portable 38/38, test-common 51/51; 372 renders at 6 sizes, 0 failures.
0.100.0 - Inject fixes from the Hyperion research: the auto chain skips the doomed CreateRemoteThread(LoadLibraryW) on RobloxPlayerBeta.exe/RobloxPlayer.exe (Hyperion kills it with 0xC000071C STATUS_INVALID_THREAD), the hijack only accepts threads parked in the main executable instead of Hyperion/Byfron or ntdll wait threads, the poll window is 15 s by default (CAESIUM_HIJACK_WAIT_MS 1-60 s) with 10 ms polling for the first 500 ms, and the timeout error names the main executable. New headless test with a target that delays 6 s before bursting in the main image; test-inject 33/33. Research: docs/research/round-0.100.0.md. README and docs/limitations.md state what is tested headless and what is not: no live Roblox client was driven, so real in-game injection is still unproven.

0.99.0 - Sticky block header above the editor's first line for 6+ line blocks (pure common/sticky.hpp); test-portable 33/33, test-ui 161/161, test-common 51/51, test-inject 31/31, test-core-e2e 1/1.

0.98.0 - Tab diff: compare the active tab with the next one (Ctrl+Alt+D, palette entry, tab-diff panel with +/- counts; LCS linediff.hpp).

0.96.0 - Inject hardening on top of 0.95.0: watcher threads stay paused for the whole hijack window (they could re-protect the stub page mid-call, the 'the call never finished' failure); a timed-out hijack reports the stub page's live protection through VirtualQueryEx; test-inject 31/31, test-ui 161/161, test-common 51/51, test-core-e2e 1/1.

0.95.0 - Hyperion thread hijack fixed end to end on top of 0.93.0/0.94.0: the hijack stub wrote its done flag with a RIP-relative displacement that ignored the trailing imm32, so every hijacked call timed out (the 0xC000071C / 'no game thread was parked' path); done now lands in its slot; hijack polls 5 s every 40 ms, accepts main-image and engine/Hyperion threads, protected targets go straight to hijack, mapped images register .pdata with RtlAddFunctionTable (SEH), stub keeps 16-byte stack alignment plus 0x20 shadow space, hijack budget 64 per inject; new hijack-only and SEH tests, test-inject 31/31, ctest 5/5; research sources in docs/research/round-0.95.0.md; no live Roblox client was driven by this build.

0.94.0 - WinHTTP loads at runtime: core.dll no longer statically imports winhttp.dll; all 13 functions resolve at first use in whichever process runs the core, so the injector never resolves or stubs a network import; test-ui 161/161, test-common 51/51, test-inject 27/27.

0.93.0 - Inject fix: the PSAPI module-list merge runs unconditionally and a network-stack module not loaded in the target (winhttp/wininet/firewallapi/webio/urlmon/fwpuclnt/rasapi32/...) is never manual-mapped; its import gets the fail-closed stub so HttpGet fails at runtime while the game lives.


0.87.0 - Rail search feedback: clear button inside the field, Esc clears, Enter opens the first visible script, and no-match names the query (script_first_match / script_filter_empty in ui/script_menu.hpp); test-portable 30/30, test-ui 137/137; 366 renders at 0.87.0.
0.86.0 - Script rail filter ranks like the hub and shows shown/total in the WORKSPACE header (script_filter_match/count/label/empty in ui/script_menu.hpp).
0.85.0 - Script rail copy path: right-click a script and copy its full path to the clipboard (script_copy_path/script_copy_toast in src/ui/script_menu.hpp, test-portable 28/28); version 0.85.0 everywhere.
0.84.0 - Target card copy diag: version, attach preflight, elevation and target counts on the clipboard (diagnostics_text in src/inject/preflight.hpp, App::copy_diagnostics_clipboard, palette entry, test-inject 27/27); version 0.84.0 everywhere.
0.83.0 - Release notes are plain text: notes_plain / notes_headline in common/update_feed drop markdown markers (heading hashes, bold stars, backticks, link targets) so the updates panel body and the update chip tooltip read '0.82.1 - attach preflight' and not '## 0.82.1 - attach preflight'; chip line capped at 96 chars; new portable test 27/27; verified the update chip already hides unless a newer release is known, Range resume with retries and SHA-256 check before install; version 0.83.0 everywhere.

0.82.1 - Preflight fix: attach_stage decides before pick_target so a home-screen copy reads 'preflight · home screen · join a game to attach' and never 'attach ready'; test-inject 26/26 locally (137/137 ui, 50/50 common, 26/26 portable, 1/1 e2e); replaces the asset-less v0.82.0 workflow run; version 0.82.1 everywhere.

0.82.0 - Attach preflight: loader_label / game_signal / preflight_line / game_detected_label in src/inject/preflight.hpp name the loader (roblox, bloxstrap, fishstrap, rbxstrap, voidstrap), the in-game signal (client log, window title, join command line, home screen), the pid and the next step before every attach; access denied names the fix (restart Caesium as administrator / the client is protected); status bar reads disconnected · game detected · <loader> · pid N - press attach; new -preflight render at six sizes; no live Roblox process on the build machine, so no live attach or sUNC run; version 0.82.0 everywhere.

0.81.0 - Updates modal fits narrow windows: fit_modal / modal_button_width / modal_child_height in src/ui/modal_layout.hpp clamp the box to the viewport (no clipped left edge at 390 px), the notes child follows the box height and the footer buttons share the row width; test-ui covers wide, 1440, 390 and tiny windows; renders at six sizes, viewed caesium-390x844-updategate.png; version 0.81.0 everywhere.

0.80.0 - Minimum supported build (0.75.0) and a visible update gate: a build below 0.75.0 is refused at attach and sandbox even offline and with no cached answer (`attach_gate` / `gate_chip_label` in `src/ui/update_gate.hpp`, `is_below_min_supported` in `src/common/version.cpp`), any newer release or pending download keeps the gate closed as before; the top bar shows an amber `update required` chip whose tooltip is the gate reason and the updates panel prints the reason line; 348 renders at six sizes with a new -updategate capture; test-ui 136/136, test-common 50/50, ctest 5/5; version 0.80.0 everywhere.

0.79.0 - Hyperion thread-hijack fallback (inject fix): Roblox builds kill any remote thread that starts in private memory with exit 0xC000071C before it runs a byte, so the mapped core died at DllMain on real game clients. Every remote call (imports, TLS callbacks, DllMain) now retries on a hijacked main-module thread when the guard fires: a stub saves every register, the flags and xmm0-5, calls the target, stores the result and a done flag, restores everything and jumps back to the exact parked RIP. The thread is picked by suspended RIP inside the main module with ntdll waiters skipped; a refused CreateRemoteThread falls into the same road. The stub page is re-armed executable before each call and the stub layout is computed while emitting. Injection tests 25/25, UI suite 134/134.

0.78.0 - Zoom badge (while the Ctrl+= / Ctrl+- font-ladder zoom sits off 100 %, a tiny `125%` chip rides the status bar next to the shortcuts hint that names Ctrl+=, held two seconds after the last zoom change and faded over a 300 ms tail - plain show/hide under reduced motion, compact bar skips it; pure formatter `zoom_percent` / `zoom_percent_label` and flash window `zoom_badge_visible` / `zoom_badge_alpha` in `src/ui/zoom_badge.hpp`) and the unsaved-changes dot (a small accent dot beside a dirty tab's label - a pinned tab keeps its dot, the pin bar living on the left edge; an overflowing label or the inline rename hides it; pure helpers `dots::tab_dot_visible` / `tab_dot_overflows` in `src/ui/tab_dot.hpp`); percentage, flash-window, visibility and overflow tests added (test-ui green), build clean at /W4 /permissive-, ctest green; version bumped to 0.78.0 everywhere; all renders regenerated at six sizes with the new version, new -zoombadge and -tabdot captures showing the chip and the dot.

0.77.0 - Word-count popover (the status bar's word count segment is clickable and opens a small popover above the bar with the full character/line tally of the active buffer: words, characters, characters without spaces, lines and bytes - a trailing newline closes the last line rather than opening an empty one, a click anywhere else closes it, an empty buffer draws no segment and no popover; `wc_line_count` / `wc_chars_no_spaces` / `wc_popover_rows` in `src/ui/wc_popover.hpp`) and a toast dismissal button (a small × in each toast's right padding kills just that toast - the close square wins the click over click-to-copy, order preserved, a stale hit never drops the wrong toast; `toast_close_rect` / `toast_close_hit` / `toast_remove_at` in `src/ui/toast_dismiss.hpp`); line-count, no-space, row, geometry, hit-test and remove-at tests added (test-ui green), build clean at /W4 /permissive-, ctest green; version bumped to 0.77.0 everywhere; all renders regenerated at six sizes with the new version, a new -wcpop capture showing the popover open above the status bar and a new -toastdismiss capture showing the stack with one toast already dismissed.

0.76.0 - Session streak (the title bar and the diagnostics page show a `day 3` style badge: consecutive UTC days with at least one recorded session, read from the activity day set persisted in settings.json as `session_days`; today counts only if present and an unopened-today streak anchors on yesterday instead of breaking early; `epoch_day_from_civil` / `session_days_record` / `session_streak` / `session_streak_label` / `session_days_to_settings` / `session_days_from_settings` in `src/ui/session_streak.hpp`) and a hub game filter (a small dropdown next to the hub filter lists the distinct games across the current listings - picking one narrows the rows to that game, `All` clears; the filter only drops rows from the ranked list, stable order kept, an empty result drawing the muted row; `hub_games` / `hub_game_choices` / `hub_rows_by_game` in `src/ui/hub_game.hpp`); calendar, anchor, gap, junk, round-trip, distinct-order, pass-through, drop and empty tests added (test-ui green), build clean at /W4 /permissive-, ctest green; version bumped to 0.76.0 everywhere; all renders regenerated at six sizes with the new version and a new -gamefilter capture showing the game dropdown with its pick applied.

0.75.0 - Manual-map imports resolve from the modules the target already has loaded (winhttp.dll and every other loaded DLL: export table parsed inside the target, forwarders followed, loaded-module export scan before any mapping); System32 mapping only for genuinely absent modules, fail-closed stub when a map or its DllMain fails instead of aborting the inject; test-inject 25/25, ctest 5/5 and Command palette recents (the last 5 executed commands come back as a muted `recent` section at the top of the Ctrl+K list — newest first, deduped by command id, capped with drop-oldest, persisted in settings.json as `palette_recents`; `palette_recents_push` / `palette_recents_to_settings` / `palette_recents_from_settings` in `src/ui/palette_recents.hpp`) and a click-to-copy toast (clicking a toast copies its text to the clipboard with a hand cursor and a tiny success-tinted `copied` tick for 1.2 s; `toast_rect_contains` / `toast_hit_index` / `toast_copy_tick_visible` in `src/ui/toast_copy.hpp`); push/dedupe/cap, round-trip, junk, hit-test and tick-window tests added, ctest green

0.74.0 - Tab rename in place (a `rename tab...` entry in both tab context menus swaps the label for an inline edit — Enter commits, Esc cancels, click-away commits; a candidate trimmed to empty keeps the old name, trailing spaces trimmed, interior spaces kept; pure helpers `rename_tab::trimmed` / `applied` / `changed` in `src/ui/tab_rename.hpp`) and a hub "clear recents" button next to the hub search (wipes the recently-run history, run counters stay, with a confirmation toast naming the removed count; pure helper `fx::hub_clear_recent` in `src/ui/hub_clear.hpp`); trim, empty-keeps-old, no-op, count-and-wipe and counters-stay tests added, ctest green

0.72.0 - Reopen closed tab (`Ctrl+Shift+T` restores the most recently closed tab — content, name, path, pin and bookmarks — at its old strip position clamped over the live count; pure LIFO stack capped at 10, empty pop is a no-op, `reopen::ClosedTabStack` / `reopen_insert_index` in `src/ui/tab_reopen.hpp`) and a title-bar uptime (a compact " · up 1h 02m" suffix on the window title, refreshed every 30 s, the minor unit zero-padded next to a major one — `fx::format_title_uptime` / `title_uptime_suffix` in `src/ui/title_uptime.hpp`); stack, cap, clamp and formatter tests added, ctest green

0.71.0 - Activity log kind filter (three toggle chips `info` / `warn` / `error` at the top of the viewer; a dim chip hides its rows, the info chip covers info/success/update, an empty result falls back to a muted "nothing matches the filters" row — pure order-keeping pass over the palette-filtered indices, `log_kind_filter` / `log_kind_group` / `LogKindChips` in `src/ui/log_filter.hpp`) and the copy log action (the `copy` button joins one line per visible entry, newest first, `warn: ` / `error: ` severity prefixes — `action_log_copy_text` in `src/ui/log_filter.hpp` — and toasts the copied line count); filter and join tests added, ctest green

0.70.0 - Hub list import/export (`export lists` / `import lists` next to the saved-list exchange carry favorites + recent history + run counters to `workspace/caesium-hub-lists.json`, hub.json schema plus a `schema` mark; import merges counts as max, unions favorites, keeps unknown source keys intact — `hub_lists_export_json` / `hub_lists_import_json` / merge helpers in `src/ui/hub_transfer.hpp`) and a `backup now` status-bar button (the reminder's Ctrl+S save on demand with a path toast, pure 60 s cooldown gate `backup_can_run_again` in `src/ui/backup_now.hpp`); hub-transfer and gate tests added, ctest green

0.69.0 - Session summary export (`summary` in the Activity log footer and a Ctrl+K `copy session summary` command put one compact JSON line on the clipboard: version, uptime, session events/errors/warns/span, toast counts by kind — stable key order, pure builder in `src/ui/session_export.hpp`) and a Script Hub `Sort by runs` toggle (rows reordered by the run counter desc, ties keeping the ranked order, `hub_rows_by_runs` in `src/ui/hub_sort.hpp`); session-export and sort tests added, ctest green

0.68.0 - Toast history (last 50 faded toasts, `recent toasts (N)` section at the bottom of the Activity log viewer with a clear button) and a keyboard-first Script Hub (Up/Down move a wrapped/clamped selection highlight over the ranked rows, Enter runs the highlighted row while a filter is active); toast-history and selection tests added, ctest green

0.66.0 - Script Hub drawn from the frame loop (was defined but never called), favorites + recently-run history in hub.json, Favorites/Recently run filters, export-table resolver helpers with mangled MSVCP140 exact-name tests and live System32 winhttp/bcrypt/MSVCP140 PE evidence; test-common 49/49, test-inject 24/24, ctest 5/5

0.52.0 - manual map resolves every import for real: MSVCP140/VCRUNTIME140/ucrtbase/winhttp/bcrypt mapped from System32, delay imports and loader-only DllMain quirks handled; test-inject 22/22 (bare static-CRT target), ctest 4/4

0.51.0 - sUNC debug.getstack/setstack real (line, args, locals), getscriptfromthread maps coroutine to script; line info on script compile; ctest 4/4, test-inject 20/20
0.50.0 - API-set imports resolve through their host DLL in the target (schema + local-loader fallback), absent DLLs map from System32 or stub, never abort. Mandatory update gate, explorer, Problems tab. 20/20 inject tests.
# CAESIUM 0.48.0

- Manual map maps system DLLs missing from the target (winhttp, advapi32, sechost, rpcrt4, msvcrt, ...) from their System32 PE with real exports by RVA; safe stub only as last resort. `CAESIUM_MAP_TRACE=1` prints the per-import trace.
- Mandatory update: auto-check at open/every 10 min/on focus, auto-download, SHA-256, auto-install and relaunch; inject locked while an update is pending.
- Instance explorer and Problems tab are real panels in the sidebar.
- One-click update install keeps settings.
- Renders regenerated with the 0.48.0 build.

# CAESIUM 0.47.0

- Manual map: a system DLL absent from the target (winhttp, ncrypt, ...) resolves to a safe stub instead of aborting the map; no LoadLibraryW of system DLLs.
- Renders regenerated with the 0.47.0 build.
# CAESIUM 0.46.0

- Manual map resolves `bcrypt.dll` (and other already-loaded modules) from the target module list / PEB loader list; no `LoadLibraryW("bcrypt.dll")` in the target. Safe CNG stubs when `bcrypt.dll` is absent (cleanup no-op, hashing fail closed). Failure trace in the attach status.
- One-click update install retries the copy over the running exe and restarts; settings kept.
- `--render` never attaches to a live game.
- Renders regenerated with the 0.46.0 build.

# CAESIUM 0.45.0

- Editor: `go to matching bracket` jumps between a `()`, `[]` or `{}` pair from the bracket at or before the caret, in both directions. `Ctrl+B`, the editor right-click menu and the command palette all trigger it; F1 lists it. It is Lua-aware: brackets inside single/double-quoted strings (with backslash escapes), long strings (`[[...]]`, `[=[...]=]`), line comments (`--`) and long comments (`--[[...]]`) never count. Unmatched or mismatched pairs report an English toast (`unmatched '('`, `mismatched ')' against '('`) instead of moving.
- New pure helpers in `src/common/brackets.{hpp,cpp}` (`cae::brackets::match`, `bracket_at`) covered by `test-common` (nested both directions, string/comment skipping, unmatched and mismatched diagnostics).

# CAESIUM 0.27.0

- The RGB theme cycles for real: the hue now reaches the whole workspace (header, tabs, buttons, borders, selection, scrollbars, editor identifiers), not only the ImGui style colours. Full circle every 9 seconds.
- Appearance has a `reduce motion` checkbox (saved and exported with the settings); it holds the RGB hue still at the base blue.
- `caesium.exe --render` now also writes `-rgb2`, half a period after `-rgb`, so the hue change is visible in the renders.
- Tests: test-common 35, test-portable 22, test-core-e2e 1 test, test-inject 3 tests, all 0 failed.

# CAESIUM 0.26.0

- Roblox detection is live: the target list refreshes every 2 seconds, so opening Roblox after Caesium no longer leaves the picker stuck on "not running".
- The new Roblox desktop app is recognised: RobloxPlayerBeta.exe started with no arguments is the home screen. Attach then says "Roblox is open at the home screen - join a game to attach" instead of injecting into a process with no game loaded. Store shell names (Windows10Universal.exe, Roblox.exe, WindowsApps) are classified as the home screen too.
- Joining an experience (-j, -t, --play, roblox:// deeplink) marks the player as in a game and Attach works as before.
- Studio, the crash handler and the installers are never listed as the client.
- Tests: test-inject 3 tests / 0 failed; test-common 35, test-portable 22, test-core-e2e 1 test, all 0 failed.
- Player execution is still not implemented; signatures still ship empty. See docs/VERSUS-POTASSIUM.md.

# CAESIUM 0.25.0

- Roblox Player detection: the picker matches RobloxPlayerBeta.exe and RobloxPlayer.exe, lists a player it cannot read as `access denied`, and says `Roblox Player is not running - open RobloxPlayerBeta.exe first` when none is open.
- New Caesium logo and icon: a dark tile with a teal open ring and an amber core, embedded in caesium.exe for the title bar, taskbar and Start Menu shortcut.
- Workspace redesign: ink-dark default theme with a teal accent; header with the logo mark and accent rule.
- Simple / Advanced switch in the header; Simple is the default and the choice is remembered in settings.json.
- Update chip only appears when a newer release exists; the version in the status bar opens the updates panel.
- Render fix: --render saves true colours (no red/blue swap) and captures the Advanced layout.
- Player execution is still not implemented; signatures still ship empty. See docs/VERSUS-POTASSIUM.md for what is done and what is next.
- Tests: test-core-e2e 1 test / 0 checks failed; test-common 35, test-portable 22, test-inject 2.

# CAESIUM 0.24.0

- Decompiler: for-loop headers. Numeric for prints `for i = start, limit[, step] do` (debug local name, step only when it is not 1); generic for lists its variables and unquotes the iterator, so `for k, v in pairs(t) do` comes out instead of `for "pairs", a1, r4 in "pairs" do`.
- sUNC: getgenv() now falls back to the global environment on reads, so getgenv().cloneref, getgenv().writefile, getgenv().getgc and every other helper resolve; writes stay in the shared table across chunks.
- No change to Player execution: PlayerBridge::execute still resolves signatures and reports that calling the Roblox script context is not implemented; signatures ship empty.
- Tests: test-core-e2e 1 test / 0 checks failed; test-common 35, test-portable 22.

# CAESIUM 0.23.0

- Decompiler: if/else blocks and while loops. Every structured block closes with end; a then-body that jumps past its block prints the else branch; a comparison jump with a backward jump in its body decompiles as a while loop.
- sUNC Luau layer: 97 helpers registered in the sandbox; getconnections returns the live listener list of a sandbox signal as connection objects, firesignal calls each handler once.
- Luau decompiler and disassembler: decompile(fn | bytecode) and disassemble(fn | bytecode) for live functions and bytecode strings.
- hookfunction returns a clone of the original; restorefunction puts the original back.
- Tests: test-core-e2e 1 test / 0 checks failed; test-common 35, test-portable 22.

# CAESIUM 0.22.0

- sUNC Luau layer: 97 helpers registered in the sandbox; `getconnections` now returns the live listener list of a sandbox signal as connection objects (Function, Enabled, Disable, Enable, Disconnect) and `firesignal` / `replicatesignal` drive those handlers directly.
- Luau decompiler and disassembler: decompile(fn | bytecode) and disassemble(fn | bytecode) for live functions and bytecode strings.
- hookfunction returns a clone of the original; restorefunction puts the original back.
- ctest -C Release 4/4 pass; 138 render frames at 1920x1080, 1440x900 and 390x844.



- sUNC Luau layer: 97 helpers registered in the sandbox (hookfunction, clonefunction, hookmetamethod, isexecutorclosure, getfunctionhash, debug.*, getgc, filtergc, getreg, getconnections, firesignal, cloneref, Drawing, WebSocket, base64, lz4, request, UNC aliases).
- Luau decompiler and disassembler: decompile(fn | bytecode) and disassemble(fn | bytecode) for live functions and bytecode strings.
- hookfunction returns a clone of the original; restorefunction puts the original back.
- ctest -C Release 4/4 pass; 138 render frames at 1920x1080, 1440x900 and 390x844.


Luau formatter, format preview and format-on-save for the editor. Player-side execution is still not in this build.

## Luau formatter

- Reindents Luau blocks (`function`, `if`, `for`, `while`, `do`, `repeat`, `end`, `until`, `else`, `elseif`, `then`) and multiline brackets, trims trailing spaces and preserves line endings and the final newline.
- Skips strings, comments and long-bracket literals; single-line `if ... else ...` expressions stay intact. A selection formats the complete lines it touches.
- Pure logic in `src/common/luau_format.cpp` with portable tests.

## Format preview and save

- Palette `format preview...`, editor menu `format preview...` or `Shift+Alt+F` opens the modal with `indent 2` / `indent 4`, `format on save`, changed-line rows (`line N / - before / + after`), `apply`, `format all`, `format lines` and `close`.
- Sidebar `fmt on save · on/off` or palette `format on save on/off` formats the active tab before save and idle autosave; settings persist in `settings.json`.
- Applying records one repeatable `format` entry in edit history.

## Render pass

- `caesium.exe --render` writes 138 frames at six sizes, including 1440x900 and 390x844, and adds `-format` captures. The compact 390 layout hides the sidebar and tightens the toolbar, chrome, tab strip and status bar.

# CAESIUM 0.18.0

Replace preview and run queue history for the editor. Player-side execution is still not in this build.

## Replace preview

- The find bar has a `preview` button beside the match count; `replace preview...` in the command palette opens the same modal.
- The modal shows the query (`"find" -> "replace" · case on/off`), `N matches on M lines`, and up to four `line N · "before" -> "after"` rows. No match reads `no matches · nothing would change` and disables `apply all`.
- `apply all` runs the normal replace-all path (history entry included) and closes the modal; `close` or Escape leaves the document untouched.

## Run queue history

- Every finished workspace queue job is saved to `queue_history.json`: name, ok/failed, wall duration (ms or s) and local clock time, newest first, capped at 30. Bad JSON or out-of-range rows read as an empty list.
- The sidebar `runs · N` button, or `run queue history...` in the palette, opens the list. `retry` re-queues that script and starts it when the queue is idle; `clear` empties the history.
- The status bar still shows the live queue progress; nothing changes the run order or the sandbox API.

## Render pass

- New `-replacepreview` and `-qhistory` captures at 1920x1080, 1366x768, 1280x720 and 1024x768 (88 frames).

# CAESIUM 0.17.0

Encoding and BOM tools plus idle autosave for the editor. Player-side execution is still not in this build.

## Encoding & BOM

- `encoding & bom...` in the command palette or the editor right-click menu opens a read-only panel for the active tab: detected encoding (`utf-8`, `utf-8 bom`, `utf-16 le`, `utf-16 be`, `invalid utf-8`), BOM size, UTF-8 validity, NUL bytes, character count, non-ASCII bytes and line-ending style (`lf`, `crlf`, `mixed`, `none`). The status bar shows a badge when the document is not plain UTF-8.
- `strip bom`, `add utf-8 bom` and `decode utf-16` act on the whole active tab. A document that is not eligible (invalid UTF-8, NUL bytes, UTF-16 when adding a BOM, odd byte count or unpaired surrogate when decoding) is left untouched and the panel says why in lowercase.
- Each real change records a repeatable `enc_strip_bom`, `enc_add_bom` or `enc_utf16_utf8` entry in the edit history.

## Autosave

- `autosave on` / `autosave off` in the command palette; the sidebar footer shows the current state.
- A tab that has a file path and unsaved edits is written after 1.5 s without edits. Scratch tabs and clean tabs are never written; a failed write shows a toast and logs the error.

## Render pass

- New `-encoding` captures at 1920x1080, 1366x768, 1280x720 and 1024x768 (80 frames).

# CAESIUM 0.16.0

Case conversion tools and a document statistics panel for the editor. Player-side execution is still not in this build.

## Case conversion

- `uppercase` (`Ctrl+Shift+U`), `lowercase` (`Ctrl+Shift+L`), `title case`, `sentence case` and `invert case` (`Ctrl+Shift+I`) in the editor right-click menu and the command palette.
- They act on the selection, or on the whole document when nothing is selected. Only ASCII letters are rewritten, so UTF-8 bytes and CR/LF line endings keep their exact length and the selection maps back onto the converted range.
- An unchanged block reports `already uppercase` / `already lowercase` and every conversion records an edit-history entry whose `repeat` applies it again.

## Document statistics

- `document statistics...` in the palette or the editor right-click menu opens a read-only panel for the active tab: lines, words, characters, characters without spaces, bytes, blank lines, longest line with its line number, average line length and non-ASCII character count.
- Characters are UTF-8 code points; the CR of a CRLF line does not count as a column and a trailing newline does not open an extra line.

## Updates chip

- The update chip shows the first line of the release notes on hover and the updates modal leads with the same one-line changelog above the full notes.

## Render pass

- New `-case` and `-stats` captures at 1920x1080, 1366x768, 1280x720 and 1024x768 (76 frames).

# CAESIUM 0.15.0

Edit history for the editor: every conversion records size before and after, time and a repeat action. Player-side execution is still not in this build.

## Edit history

- The sidebar `history · N` button or `edit history...` in the palette lists the last 40 conversions: sort lines a-z/z-a/by length, remove duplicate lines, trim trailing whitespace, line endings lf/crlf, ensure/remove final newline, toggle comment and replace all.
- Each row shows bytes before -> after, the delta, duration and local time, plus a `repeat` button that applies the same conversion to the active tab and records a new entry. Replace-all keeps its find, replacement and case flag.
- `clear edit history` empties the list; history persists in `history.json` (40 entries max).

## Render pass

- New `-history` captures at 1920x1080, 1366x768, 1280x720 and 1024x768; the pass exercises `repeat` and fails when no fresh entry is recorded.

# CAESIUM 0.14.0

Line tools for the editor: sort lines by length and remove duplicate lines. Player-side execution is still not in this build.

## Sort lines by length

- `sort lines by length` in the editor right-click menu or the command palette orders the lines touched by the selection (or the whole file) shortest first, stable for equal lengths.
- CRLF lines are measured without the carriage return, the trailing newline is preserved and the selection maps onto the sorted block. An already sorted block reports `already sorted by length`.

## Remove duplicate lines

- `remove duplicate lines` keeps the first occurrence of each line in the selected block (or the whole file) and drops the rest, reporting `removed N duplicate line(s)`.
- A block without duplicates reports `no duplicate lines`; lines outside the block and the trailing newline stay untouched.

## Render pass

- New `-linetools` captures at 1920x1080, 1366x768, 1280x720 and 1024x768.

# CAESIUM 0.13.0

Line bookmarks and a function outline for the editor. Player-side execution is still not in this build.

## Line bookmarks

- `Ctrl+F2`, the editor right-click menu or the palette toggles a bookmark on the cursor line. Bookmarked lines are tinted with the theme accent; the RGB skin cycles the tint with its hue.
- `F2` and `Shift+F2` jump to the next and previous bookmark, wrapping around; `clear bookmarks` removes them. The status bar shows `bm N`.
- Bookmarks persist per tab in `tabs.json` (64 per tab, sorted, deduplicated). Every bookmark of every open tab is listed in the palette as `bm tab:line` with a preview of its line.
- Logic in `src/common/bookmarks.cpp` with portable and Windows tests.

## Function outline

- `Ctrl+Shift+O` opens the command palette on the `fn ` rows, listing every function definition in the active tab: `local function name(`, `function name(`, dotted paths, `obj:method(`, `local f = function(` and `M.f = function(`.
- Enter jumps to the definition; line and long comments are skipped and anonymous functions are ignored.
- Logic in `src/common/outline.cpp` with portable and Windows tests.

## Layout and render pass

- `caesium.exe --render` now covers four sizes (1920x1080, 1366x768, 1280x720, 1024x768) and adds `-bookmarks` and `-outline` captures.
- The chrome row and the status bar shortcut hint scale to the window width, so nothing overlaps at 1024 wide.

# CAESIUM 0.12.0

Workspace presets and a script run queue for the editor. Player-side execution is still not in this build.

## Workspace presets

- The sidebar `presets · N` button and the `workspace presets...` palette row open a dialog that saves the current theme, zoom, console height, autoexec flag and open tab paths under a lowercase name.
- Click a preset to apply it: theme, font size, console height, autoexec and its existing tab paths come back, and the saved active tab is selected.
- Presets persist in `presets.json` (up to 16), appear in the palette as `apply preset: <name>`, and can be exported/imported as `workspace/caesium-presets.json`. Missing tab files are skipped and reported.

## Run queue

- Right click a script in the workspace list and choose `queue for run`, or run `queue workspace scripts` from the palette, to run several scripts one after another in the attached sandbox/core.
- The status bar shows `queue 2/3 · name` while the queue is active; a failed job is recorded and the queue moves on. `clear run queue` drops pending jobs.
- Missing, empty or over-1-MiB files fail their job with a clear console error instead of hanging the queue.

## Render pass

- New `-presets` and `-queue` captures at 1920x1080 and 1366x768.

# CAESIUM 0.11.0

Find in all tabs, a one-command Windows installer, and a deterministic render pass. Player-side execution is still not in this build.

## Find in all tabs

- `Ctrl+Shift+F`, the `find in all tabs` palette row or the search panel scans every open tab for the query.
- Every hit shows `tab:line:column` with a preview of the matching line; Enter or a double click opens the tab and puts the cursor on the match.
- `Aa` toggles case folding, the result stops at 300 matches and the status reads `N matches in M tabs`.
- Logic in `src/common/search.cpp` with tests on Windows and Linux.

## Windows installer

- `scripts/make-installer.ps1` packs `dist/caesium-<version>-setup.exe` with the IExpress tool included in Windows, headless.
- The setup copies the app into `%LOCALAPPDATA%\Caesium`, creates a Start Menu shortcut and a per-user uninstall entry, then opens the app.
- `setup.exe /Q` installs silently; `uninstall.cmd` removes the files, shortcut and registry key.
- `-Verify` runs a silent install and uninstall into a throwaway folder and checks the result; the `ci` and `release` workflows run it.

## Save as

- `save as...` now uses `Ctrl+Alt+S` instead of colliding with `Ctrl+Shift+S` (attach sandbox).

## Render pass

- `caesium.exe --render` clears its temporary data folder before each capture, so leftovers from earlier runs no longer change the first frame.
- New `-search` captures at 1920x1080 and 1366x768.

# CAESIUM 0.10.0

Line-ending tools, a portable core that builds on Linux/macOS, and an update feed shared by the app and its tests. Player-side execution is still not in this build.

## Line-ending tools

- `line endings: lf`, `line endings: crlf`, `ensure final newline` and `remove final newline` sit in the editor right-click menu and the command palette.
- Mixed CR/LF/CRLF documents become uniform, running the same conversion twice changes nothing, and empty documents stay empty.
- The status bar shows `lf` or `crlf` for the active tab; the current-line and selection readouts stay put.

## Portable core outside Windows

- Pure C++ modules (JSON, frames, lint, completion, find/replace, line edits, settings, signatures, version and update-feed parsing) build with CMake on Linux/macOS; the new `portable` CI job builds and runs the tests on Ubuntu.
- The desktop window, Luau core DLL, injector, named-pipe transport and WinHTTP updater stay Windows-only; `docs/BUILD.md` lists both build paths.

## Update check

- The updater now uses `update_feed::parse_release` and `checksum_for` from common, so release JSON, asset URLs and `SHA256SUMS.txt` parsing are covered by tests on Windows and Linux.
- `scripts/verify-update.py` checks the live release feed, downloads `caesium.exe`, verifies its SHA-256 against `SHA256SUMS.txt` and compares the published version with the installed one.

# CAESIUM 0.9.0

Line block tools in the editor and ancestry helpers in the sandbox. Player-side execution is still not in this build.

## Line block tools

- `move lines up` (`Alt+Up`), `move lines down` (`Alt+Down`), `indent lines` (`Ctrl+]`) and `outdent lines` (`Ctrl+[`) sit in the editor right-click menu and the command palette.
- Each one acts on the lines the selection touches, or on the cursor line when nothing is selected.
- A move swaps the block with the neighbouring line and reports `already at the top` / `already at the bottom` instead of doing nothing silently.
- Indent adds one 4-space step to every non-blank line in the block; outdent removes up to 4 leading spaces or one tab. Blank lines stay blank.
- The trailing newline and CRLF line endings are preserved, the selection follows the block and a cursor keeps its column.
- Helpers (`editops::move_lines`, `indent_lines`, `outdent_lines`) in `src/common/editops.cpp` with tests.

## Sandbox ancestry helpers

- `IsAncestorOf(descendant)` is the mirror of `IsDescendantOf`: true when the argument sits anywhere below this instance.
- `FindFirstAncestor(name)`, `FindFirstAncestorOfClass(className)` and `FindFirstAncestorWhichIsA(className)` walk the parent chain and return the nearest match, or `nil`.
- Covered by the core end-to-end test.

# CAESIUM 0.8.0

Line tools in the editor and instance helpers in the sandbox. Player-side execution is still not in this build.

## Line tools

- `sort lines a-z`, `sort lines z-a` and `trim trailing whitespace` sit in the editor right-click menu and the command palette.
- Each one acts on the lines the selection touches, or on the whole file when nothing is selected.
- Text outside the block is untouched, the final newline is preserved and the sort is stable, so equal lines keep their order. The selection follows the edited text.
- Helpers in `src/common/editops.cpp` with tests.

## Sandbox instance helpers

- `FindFirstChildOfClass(className)` and `FindFirstChildWhichIsA(className)` look up a direct child by class or by `IsA`.
- `IsDescendantOf(ancestor)` walks the parent chain.
- `ClearAllChildren()` detaches every direct child.
- `GetAttributes()` returns a copy of the instance's attributes and `GetAttributeChangedSignal(name)` fires whenever `SetAttribute` writes that attribute.
- Covered by the core end-to-end test.

# CAESIUM 0.7.0

Auto-execute folder, editor typing helpers, font zoom, settings export/import and a workspace script list. Player-side execution is still not in this build.

## Auto-execute folder

- `%APPDATA%\Caesium\autoexec` (under the active profile root) runs every `.lua`/`.luau` there, sorted by name, when the sandbox attaches.
- Files over 256 KiB are skipped with a warning and the list is capped at 32, so a stray folder cannot flood a session.
- Each script logs `autoexec · name`; errors name the file. An `autoexec on/off` row sits in the sidebar and in the command palette; the setting is saved in `settings.json`.

## Editor typing helpers

- Enter after a block opener (`then`, `do`, `function(...)`, `else`, `repeat`, `{`, `(`, `[`) adds one 4-space indent after the newline.
- Typing `(`, `[`, `{`, `'` or `"` inserts the closing character and keeps the cursor inside; typing a closer or quote that already sits at the cursor skips over it.
- Backspace on an empty pair removes both characters. Logic lives in `src/common/editops.cpp` with tests.

## Font zoom

- `Ctrl+=` / `Ctrl+-` / `Ctrl+0` (and the keypad variants, or the palette's `zoom in`, `zoom out`, `reset zoom`) change the editor font from 12 to 28 px; the choice persists in `settings.json`.

## Settings export/import

- Palette actions `export settings` and `import settings` write and read `%APPDATA%\Caesium\workspace\caesium-settings.json` (theme, follow-scroll, console height, font size, autoexec).
- Import validates every field, clamps numbers and reports a clear error on a corrupt or out-of-range file without touching the live settings. Logic in `src/common/settings_io.cpp` with tests.

## Workspace list and labels

- The sidebar lists scripts found under `%APPDATA%\Caesium\workspace` with a count; click a row to open it as a tab.
- Context menus, palette rows and buttons now use lowercase labels throughout.

## Renders

- `caesium.exe --render` refreshes the twenty frames at 1920x1080 and 1366x768 with the new sidebar list and lowercase palette.

# CAESIUM 0.6.3

Duplicate line and toggle comment in the editor, plus renders that exercise both. Player-side execution is still not in this build.

## Duplicate line

- `Ctrl+D`, the right-click menu or `Duplicate line` in the palette copies the cursor line right below it.
- The cursor lands at the same column on the copy; the last line without a trailing newline and empty text are handled.
- Helper in `src/common/editops.cpp` with tests.

## Toggle comment

- `Ctrl+/` (or the right-click menu / `Toggle comment` in the palette) comments every line touched by the selection with `-- ` after its indentation, or removes the marker when all non-blank lines already have it.
- Blank lines are skipped and already-commented lines are not doubled; the selection follows the edit.
- Helper in `src/common/editops.cpp` with tests.

## Renders

- `caesium.exe --render` adds `-duplicate` and `-comment` at 1920x1080 and 1366x768.

# CAESIUM 0.6.2

Recent files in the palette, output snapshots, tab cycling and a cleaner palette. Player-side execution is still not in this build.

## Recent files

- Files opened as tabs are remembered (max eight, newest first, deduplicated) in `settings.json`.
- `Ctrl+P` lists them under the search; a row whose file is gone is dropped with an error toast.
- The helper lives in `src/common/recent.cpp` with tests.

## Save console output

- `save` next to `clear` in the output header, or `Save console output` in the palette, writes `workspace/output-YYYYMMDD-HHMMSS.txt` under `%APPDATA%\Caesium`.
- Lines keep the `[level] text` shape of Copy output; an empty console warns and writes nothing.
- Formatting lives in `src/common/outfmt.cpp` with tests.

## Tabs and palette

- `Ctrl+Tab` and `Ctrl+Shift+Tab` cycle tabs with wrap-around; the palette has Next tab / Previous tab.
- The palette selected row uses the accent ink colour, long detail text is cut from the front with `...`, and the window fits every shown row.
- `caesium.exe --render` also writes `-palette` and `-saved` captures at 1920x1080 and 1366x768.

# CAESIUM 0.6.1

Find and replace in the editor, go to line, and a live cursor readout in the status bar. Player-side execution is still not in this build.

## Find and replace

- `Ctrl+F` finds; `Ctrl+H` opens the same bar focused on the replace field. Enter or F3 steps matches, Shift+F3 goes back, `Aa` toggles case.
- The bar shows how many matches the query has as you type.
- `replace` swaps the current match (or the next one) and selects what it wrote; `all` replaces every match and reports the count. Empty queries do nothing and replacement text is never scanned again.
- The engine is in `src/common/replace.cpp` with tests in `tests/test_common.cpp`.

## Go to line

- `Ctrl+G` (or the command palette, or the editor right-click menu) opens a small input.
- Enter a 1-based line such as `12` or `:12`; the cursor moves to the first column. Numbers past the end clamp to the last line; other text shows `enter a line from 1 to N`. Esc closes it.
- The parser is in `src/common/nav.cpp`.

## Status bar

- Shows `ln N, col M` for the active tab and `sel N` when text is selected.
- The hint names `Ctrl+H replace` and `Ctrl+G line`.

# CAESIUM 0.6.0

A completion popup in the editor, an animated rgb accent theme, and a dark carbon default. Player-side execution is still not in this build.

## Completion popup

- `Ctrl+Space` opens a filter box and list at the cursor.
- Snippets (`for loop`, `for pairs`, `if block`, `function`, `task.spawn`, `task.delay`, `pcall`), keywords, globals and executor helpers.
- After `game:`, `task.`, `Instance.`, `string.`, `table.`, `math.` or `os.` the list shows members (for example `game:GetService("Players")`).
- Enter or double click inserts and replaces the typed prefix; Esc closes.

## RGB theme

- The `rgb` theme rotates its accent, buttons, selection and borders through the hue circle in 9 seconds.
- When Windows animations are off the hue stays at 205 degrees.
- The theme choice is saved with the other settings.

## Interface

- Fresh installs start on the dark `carbon` theme; the old violet default is still available as `caesium`.
- Buttons and section labels are lowercase; the status bar lists `Ctrl+Space complete`.
- `caesium.exe --render <folder>` writes six PNGs for docs and checks without opening a window and without touching `%APPDATA%\Caesium`.

# CAESIUM 0.5.0

A lint pass before every run and named profiles for side-by-side windows. Player-side execution is still not in this build.

## Lint before F5

- Bare `wait()`, `spawn()` and `delay()` calls print `lint: line N: wait() is deprecated; use task.wait()` in the console before the script runs. The script still runs.
- Lines longer than 120 characters warn on the same way; comments and strings are not counted.
- `task.wait`, `obj:wait`, `function wait` and identifiers ending in the name are not flagged.

## Profiles

- `caesium.exe --profile <name>` keeps that window's settings and tabs under `%APPDATA%\Caesium\profiles\<name>`.
- The name is lower-cased and limited to 24 characters of letters, digits, `-` and `_`; anything else opens the default folder.

## 0.21.1 highlights

- `hookfunction` survives collections and works across chunks: anchors in the registry, restore to the pristine original, second hooks OK.
- `clonefunction`/`hookfunction` handles own a deep copy of the proto; no double free and no use-after-free after GC (crash fixed).
- New test: hook, GC twice, call from another chunk, restore, GC, hook another function.

## 0.52.2

- Import stubs use two shared fixed slots (no-op and STATUS_UNSUCCESSFUL): the stub pool can never fill, so a large winhttp/bcrypt dependency tree cannot make the map abort.

## 0.52.1

- Stub pool 24,576; loaded dependencies keep their real base.
