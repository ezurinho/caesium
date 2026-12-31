# CAESIUM

[![Download Caesium 0.132.0](https://img.shields.io/badge/Download-Caesium%200.132.0-3BE8C8?style=for-the-badge&logo=github)](https://github.com/ezurinho/caesium/releases/latest/download/caesium-0.132.0-setup.exe)
[![Latest release](https://img.shields.io/badge/All%20releases-GitHub-0B1118?style=for-the-badge&logo=github)](https://github.com/ezurinho/caesium/releases/latest)
[![License](https://img.shields.io/badge/License-MIT-0B1118?style=for-the-badge)](LICENSE)

Caesium is a Roblox script workspace for Windows: a tabbed Luau editor, a live
console, a real Luau sandbox with an executor-style API, and an injector that
starts its own core inside the target process. Player execution inside Roblox
is not implemented in this build. The sandbox runs Luau offline. The injected
core reads player data and reports diagnostics. See
[docs/limitations.md](docs/limitations.md).

![Caesium workspace](docs/renders/caesium-1920x1080.png)

![Script hub](docs/renders/caesium-1280x720-hub.png)

## Install

Download `caesium-0.132.0-setup.exe` from the [latest release](https://github.com/ezurinho/caesium/releases/latest)
and run it. Caesium lives in `%LOCALAPPDATA%\Caesium`, keeps its settings in
`%APPDATA%\Caesium`, and checks for updates at open and every 10 minutes.
It downloads the new files, checks every SHA-256, backs up the old files,
installs, restarts, and puts the old files back if the copy or the new start
fails.

Prefer the zip? Grab `caesium-0.132.0.zip` and check `SHA256SUMS.txt` from the
same release.

## What it does

- Tabbed Luau editor with syntax highlighting, completion from the Roblox API
  dump with local type hints, find and replace, go to line, bookmarks, outline,
  edit history, presets and crash recovery.
- Editor helpers: a quick fix that rewrites deprecated `wait`/`spawn`/`delay`
  calls to `task.*`, a clickable breadcrumb bar with the block headers above
  the cursor, and Color3 swatches: a `colors in file...` list with hex, line
  and copy, plus a status-bar swatch chip for the cursor line.
- Signature help: while you type arguments inside a call, a small popup under
  the line shows the function name, every parameter with the active one in the
  accent colour and the return type. It reads functions in the file, the
  Roblox API dump through the receiver (`game`, `workspace`, `script`,
  `Instance.new`, `IsA`, local type hints) and the builtins (`task`,
  `string`, `table`, `math`, `os`, `coroutine`, `utf8`, `debug`,
  `buffer`). Toggle it in settings or the palette.
- Inlay hints: after a local declaration with no type, the editor shows the
  inferred type in a faint color (`local Players = game:GetService("Players")`
  shows `: Players`, `Instance.new("Part")` shows `: Part`). Toggle it in
  settings, the palette or the Ctrl+K list.
- Workspace symbols: `Ctrl+Shift+P` opens a search box over every function,
  method, local and for loop name in every open tab; Up/Down and Enter jump
  to the tab, line and column.
- Call hierarchy: `Shift+Alt+H` shows who calls the function under the cursor
  (across open tabs) and what that function calls; click a row to jump.
- Streamer mode: a settings toggle, palette entry and Ctrl+K command hide
  your Windows user name and profile paths (`C:\Users\you\...` becomes
  `~\...`) in the output, toasts, activity log, copied output and recent
  files.
- Find and replace across all open tabs: `Ctrl+Shift+F` lists every match in
  every open tab; the replace row and `Ctrl+Shift+H` preview every change per
  tab before `apply all` rewrites them in one go.
- Hover info and doc comments: hover a local, function, method, parameter or
  for loop variable to see its kind, name, line, declaration preview and the
  doc comment above it (`---` lines or a `--[[ ... ]]` block). Full sticky
  scroll: when a block header scrolls out of view, it stacks in a band above
  the editor (outermost first, up to 3 rows) and a click jumps to its opener
  line.
- Problems view: live lint on every open tab plus the errors and warnings from
  the output, with all / errors / warnings chips, a search field, click a row
  to jump to the right tab and line, one-click fix for deprecated calls,
  unused names, `not X == Y`, chained comparisons, dead `and false or` /
  `and nil or` parts, duplicate `elseif` branches, same-line statements and
  table operations, a `fix all` button that
  applies every safe fix in open tabs, copy and clear. `F8` steps through the
  list (Shift+F8 goes back) and `Ctrl+Shift+M` opens the view. The sidebar
  tile shows the count.
- Editor diagnostics: live lint underlines under the token on the active tab
  (soft wash, zigzag and a gutter bar), a hover tooltip with the message, and
  a problems chip in the status bar (`N errors M warnings`) that opens the
  Problems view. The Problems view also offers a one-click fix for unused
  locals and unused imports (prefix with `_`), and the linter flags writes to
  built-in globals like `math = {}`, local shadowing, duplicate names in one
  declaration, repeated `if`/`elseif` conditions, `and false or` /
  `and nil or`, numeric `for` loops that never run or run once, unbalanced
  assignments, `not X == Y` or chained comparisons, unused imports,
  reading the `_` placeholder, deprecated globals (`wait`, `spawn`, `delay`,
  `ypcall`, `elapsedTime`, `printidentity`, `DebuggerManager`, `stats`,
  `version`, `Game`), a global that is only used in one function, unknown
  types and classes (`type`, `typeof`, `Instance.new`, `IsA`,
  `GetService`), duplicate table fields or keys, locals that are never
  initialized or assigned, unknown globals, same-line and multi-line
  statements, duplicate functions, implicit returns, table operations,
  format strings, comment directives and integer parsing.
- Roblox API lints: the linter checks scripts against the bundled Roblox API
  dump. It flags an unknown member on a known class (`part.Anchord = true`
  shows `unknown member 'Anchord' on Part; did you mean 'Anchored'?`), an
  unknown enum or enum item (`Enum.Material.plstic`), a method called with `.`
  instead of `:` (`part.Destroy()`), an event or property called with `:`
  (`part:Touched()`), a bad property name in
  `GetPropertyChangedSignal("Colr")`, a deprecated member
  (`part:Remove()`, `humanoid:LoadAnimation(...)`), a deprecated enum item
  (`Enum.Technology.Legacy`, `Enum.SortOrder.Custom`,
  `Enum.Technology:FromName("Unified")`), and a write to a read-only property
  (`part.ClassName = "Part"`, `part.Mass = 10`,
  `workspace.Terrain = nil`). Receivers come from
  `game`, `workspace`, `Instance.new("X")`, `game:GetService("X")`, typed
  locals and parameters and property or method return types; reads stay quiet
  unless the name is a near miss, `:` calls and writes are strict. The
  Problems view has a `fix` button for case-only API names and for a dot
  method call, and `fix all` applies both.
- API hover: hover a Roblox API member, enum, enum item or class name
  (`part.Mass`, `Enum.Technology.Legacy`, `Instance.new("Part")`) to see its
  kind, owner, type or signature, and a `read-only` or `deprecated` note
  (`property 'Mass' on Part · float` / `read-only`,
  `enum item 'Legacy' on Enum.Technology` / `deprecated`). It uses the same
  receiver resolution as the API lints and works offline from the API dump.
- Symbol navigation: `F12` or Ctrl+Click jumps to the declaration of a local,
  a function, a method or a parameter; `Shift+F12` lists every use of the
  symbol under the cursor with line, column and a preview; `Ctrl+F12` renames
  the symbol in every place of the tab.
- Find in workspace files: `Ctrl+Shift+F` switches between the open tabs and
  every `.lua` and `.luau` file in the workspace folder on disk, with a
  preview before replace all rewrites the files; the editor highlights the
  bracket pair under the cursor and draws faint indent guides.
- Go to type definition: `Alt+F12` jumps to a `type Name = ...` alias in the
  active tab or another open tab, or opens a `Type definition` modal for a
  Roblox class or enum with a filter box and every property, function, event
  and callback; builtin types show a toast.
- Require links: `Ctrl+Click` on a `require("...")` string opens the target
  file, and `require links...` lists every require in the tab with its line,
  resolved target and a found or missing badge. The editor underlines every
  require string (accent when the file exists, warning when it is missing).
  Paths follow the Luau require-by-string rules: `./`, `../`, `@self/`,
  `@game/`, a leading `/` and bare paths, trying the exact path, `.luau`,
  `.lua`, `/init.luau` and `/init.lua`.
- Whole word search: the find bar and the Find modal have a `W` chip that
  matches only whole words (not touching a letter, digit or underscore), and
  replace, replace all and the previews follow it.
- Regex search and replace: the find bar and the Find modal have a `.*` chip
  for regular expressions (ECMAScript syntax, `$1`..`$9` and `$$` in the
  replacement), next to `Aa` and `W`; a bad pattern shows a short error in
  the status line instead of failing silently.
- Occurrence highlight: every use of the symbol under the cursor gets a soft
  accent wash in the editor, like VS Code. Toggle it in settings, the palette
  or the Ctrl+K list (`occurrence_highlight`, on by default).
- Todos: `todos...` lists every TODO, FIXME, HACK, NOTE, BUG and XXX comment
  in the open tabs or the workspace files, with tag colors, a filter box and
  click or Enter to jump to the line.
- One shared look across the workspace: rounded cards with top highlights,
  a top bar that fits every width with a status dot on the target picker,
  dialogs with a title, subtitle, accent top line and footer hint, a dim
  layer behind open dialogs, tinted warning and error rows in the console,
  accent focus rings on inputs, and a welcome card on a fresh scratch tab.
- Simple and advanced layouts: the top bar has a `simple | advanced` switch,
  Simple mode keeps only the editor, run, console and the basic settings
  (no minimap, no technical status chips, no update chip unless an update
  needs attention, no themes or help buttons), and the settings modal opens
  with a `simple mode · basic options only` banner and an `advanced` button.
  Advanced mode shows every panel, chip and option. 9 dark and light themes
  checked for WCAG AA contrast, an RGB accent option, 120-220 ms motion with
  reduced-motion support, an always-on-top window toggle, and layouts checked
  from 390 px to 1920 px (588 renders).
- Clear inputs and copy: modal text fields sit on a darker well so they read
  as fields even when unfocused, toasts measure their text so the first frame
  never clips, the disconnected status segment is a button that attaches,
  the welcome card lists up to three recent files, replace and format
  previews color `-` lines red and `+` lines green, and every arrow is `→`.
- Live instance explorer: the core walks the game's DataModel tree (services
  and their children up to 3 levels, 400 rows) through the live build offsets
  and the panel lists them with class, name and a Lua path; filter by class,
  name or path, refresh, and insert the path at the cursor. Reads the modern
  instance layout (name container, class descriptor, 16-byte child entries)
  and keeps the old layout for older offset tables.
- VM hooks (first step of the exec path): in Player mode the core scans
  `RobloxPlayerBeta.dll` for `luau_load`, `lua_resume` and `luaD_throw` by
  byte pattern and hash (no hardcoded RVAs), arms an inline hook on each hit
  and logs every `luau_load` chunk name and script size to the core log; the
  hooks disarm when the engine stops. Running a script inside Roblox is not
  wired yet. See [docs/limitations.md](docs/limitations.md).
- Live console, run queue, a headless `caesium-sandbox.exe` runner, and a
  Luau sandbox with a task scheduler (`task.wait`, `spawn`, `defer`, `delay`,
  `cancel`), Roblox datatypes (`Vector3`, `CFrame`, `Color3`, `UDim2`, `Enum`,
  `BrickColor` and more), `Instance` defaults, and file, console and clipboard
  APIs.
- Decompiler for live functions and bytecode strings (`decompile(fn)` and
  `disassemble(fn)`): clean `if`/`while`/`repeat`/`for` blocks, `and`/`or`
  conditions with comparisons, `break`/`continue`, method chains, if-expressions,
  `and`/`or` values, comparison results (`local ok = a > 1 and b < 5`), table
  literals with computed fields, and every function ends with `end` so the
  output compiles with `loadstring`.
- Attach flow with preflight (loader, in-game signal, pid, next step), manual
  map fallback, SEH unwind tables and a thread-hijack path for protected
  clients (0.100.0: main-executable threads only, 15 s polling window,
  remote-thread LoadLibrary skipped on RobloxPlayerBeta.exe)
  targets. A network-stack module that is not already in the target is never
  manual-mapped; WinHTTP resolves at first use. See
  [docs/limitations.md](docs/limitations.md) for what is and is not proven.
- Repo agent: a self-learning repo agent with no LLM (observe, decide, act,
  learn) that runs the repo's light checks (version strings, README truth,
  docs links, doc anchors, doc paths, CLI flags in README, render count, docs
  index, simple English, signatures, fixtures, settings, memory, workflows,
  pinned workflow actions, pinned dependencies, release inputs and named
  renders in BUILD), fixes the safe failures and learns from every outcome in
  `agent-memory.json` with kind, context and time-aware recency rates, a
  failure streak penalty, a growing cooldown, stale block cleanup, a
  close-second explore cycle, cycle history and per-kind confidence. See
  [Repo agent](#repo-agent).
- Updates only appear when a newer release exists, with a short changelog.
  The updater checks `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe`
  and `caesium-signatures.json` against `SHA256SUMS.txt` before install and
  rolls back when the new build does not start.
- The workspace pipe asks for a random session token in the first frame. The
  pipe DACL gives the current user and AppContainer clients only read/write
  data and attribute rights, so no client can create pipe instances. See
  [docs/limitations.md](docs/limitations.md).

## Repo agent

Caesium ships its own self-learning repo agent (no LLM, not a chatbot). It runs
the same loop as the ezur-bot research agent:

- **OBSERVE** - 18 light repo checks through one shared file cache (the
  English scan reuses the files the other checks already read): version
  strings across README, release notes, changelog, limitations and features;
  README links; relative links in README and docs; markdown anchors in README
  and docs (a `#fragment` must match a heading slug in the same file or in the
  linked file, with `-1` suffixes for duplicate headings); repo paths in
  backticks in README and docs (every `src/...`, `docs/...`, `scripts/...`,
  `tests/...`, `.github/...` or `portable/...` path with a known extension
  must exist); every `--agent-*` CLI flag listed in the README; render count;
  docs index (every round note linked, in order, without duplicates and with a
  description); simple English; signatures; fixtures; settings; memory (stats,
  contexts, blocks and history); workflows; pinned workflow actions (every
  `uses:` is a 40-hex commit SHA and each workflow has a `permissions:`
  block); pinned dependencies; release inputs (installer scripts, updater,
  signatures, licence, README, limitations and the example Lua scripts exist
  and are not empty); and render names (every `-name` capture listed in the
  render paragraph of `docs/BUILD.md` has a real PNG in `docs/renders`). The
  observation records `duration_ms`, the git branch and short commit read
  from `.git` without a subprocess, the time of every check in `check_times`,
  and the slowest check with its time in milliseconds (`slowest_check`,
  `slowest_check_ms`). No native build runs inside a cycle.
- **DECIDE** - rules rank safe actions with
  `score = base * (0.25 + 0.75 * learned_rate)`. `learned_rate` blends the
  Laplace kind rate `(wins + 1) / (wins + losses + 2)` (0.35), a
  recency-weighted kind rate over the last 12 outcomes (0.20), the Laplace
  rate for `(kind, context)` (0.30) and a recency-weighted rate for that same
  pair (0.15), then multiplies by a failure-streak factor (1.0 with no
  failures, 0.92 after one, 0.84 after two or more). Both recency-weighted
  rates are time-aware: each history row is multiplied by
  `0.5^(age / 3 days)` (`kRecencyHalfLifeSeconds`), so a fresh outcome
  matters more than an old one and a month-old loss barely counts. A blocked
  action is skipped while its cooldown runs; the cooldown doubles with each
  extra failure (6 h, 12 h, 24 h, 48 h cap) and can be changed with
  `--agent-cooldown`. After the cooldown the action comes back once as an
  explore candidate with a smaller factor: 0.6 at two failures, 0.48 at
  three, 0.384 at four or more. Every fifth cycle (`kExploreEveryCycles = 5`),
  when the top action is proven (confidence >= 0.75) and a second action is
  close (at least 70% of the top score), the agent tries the second one first
  and marks it `explore` so it learns about the close alternative. The
  lower-ranked action wins while the top one is blocked.
- **ACT** - fixes one thing for real: sync version strings, update the render
  count, update the README round docs index (add missing notes, sort, drop
  duplicates, fill empty descriptions), repair broken doc links that have a
  unique basename match or a backslash separator, rewrite a broken doc anchor
  to the exact heading slug when the heading matches ignoring case, repair a
  broken repo path in backticks when its basename matches one file in the
  repo (otherwise it reports `cannot resolve`), add missing `--agent-*` flag
  lines to the README command block, clear blocked actions whose check now
  passes, write fresh memory, or verify the repo checks. Every action is
  idempotent and supports a dry run.
- **LEARN** - every outcome lands in `agent-memory.json` with per-kind stats
  (wins, losses, tries, failure streak, last), per-context stats, blocked
  entries with a retry time, the last 200 history rows, the cycle count and
  the last observation (version, checks passed, duration, chosen action and
  the slowest check with its time).
  Two failures in a row for the same kind and context block the action; a
  success clears the block and resets the streak. Status shows the Laplace
  rate, the learned rate and a confidence `tries / (tries + 2)` per kind,
  plus the cycle count and the last saved observation.

The workspace shows one line in the sidebar and the Settings panel
(`agent: verify repo checks · hit rate 100% (20/20) · 0 blocked`). Click it, or
run `repo agent...` from Ctrl+P / Ctrl+K, to open the panel with the checks,
the learned stats with learned rate, confidence and streak, the context
rates, the blocked retry times, the last outcome, the last observation and
the `run cycle` / `dry run` buttons.

Command line (run from the repo root or a build folder inside it):

```bat
caesium.exe --agent-run              rem observe, decide, act the best action, learn
caesium.exe --agent-run --agent-dry-run
caesium.exe --agent-run --agent-json
caesium.exe --agent-status           rem hit rate, per-kind stats, blocked list, last outcome
caesium.exe --agent-status --agent-json
caesium.exe --agent-reset            rem archive memory and start fresh
caesium.exe --agent-root <dir>       rem point at another checkout
caesium.exe --agent-cooldown <sec>    rem blocked retry cooldown, default 21600
```

Memory lives in `agent-memory.json` at the repo root. One-line report:

```
agent: verify repo checks · hit rate 100% (20/20) · 0 blocked
```

## Build

```powershell
cmake -S . -B build -DCAESIUM_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Outputs land in `build\bin\Release`: `caesium.exe`, `caesium-core.dll`,
`caesium-sandbox.exe` and the test suites.

## Docs

- [Releases](https://github.com/ezurinho/caesium/releases) - installer, zip,
  checksums and short release notes.
- [docs/limitations.md](docs/limitations.md) - honest scope of the injector and
  the sandbox.
- [docs/research/round-0.87.0.md](docs/research/round-0.87.0.md) - research
  note for round 0.87.0.
- [docs/research/round-0.95.0.md](docs/research/round-0.95.0.md) - sources and
  changes for the thread hijack path.
- [docs/research/round-0.100.0.md](docs/research/round-0.100.0.md) - sources
  and changes for the Hyperion thread kill (0xC000071C) and hijack thread
  selection round.
- [docs/research/round-0.103.0.md](docs/research/round-0.103.0.md) - sources and
  changes for the sandbox scheduler, datatypes and API completion.
- [docs/research/round-0.104.0.md](docs/research/round-0.104.0.md) - sources and
  changes for the pipe token, pipe rights and the UI module split.
- [docs/research/round-0.105.0.md](docs/research/round-0.105.0.md) - sources and
  changes for the quick fix, breadcrumbs and color swatches.
- [docs/research/round-0.106.0.md](docs/research/round-0.106.0.md) - sources and
  changes for the UI polish round.
- [docs/research/round-0.107.0.md](docs/research/round-0.107.0.md) - sources and
  changes for the decompiler and sandbox exit fix round.
- [docs/research/round-0.108.0.md](docs/research/round-0.108.0.md) - sources and
  changes for the editor minimap and bracket pair colors round.
- [docs/research/round-0.109.0.md](docs/research/round-0.109.0.md) - sources and
  changes for the inject thread pool callback round.
- [docs/research/round-0.110.0.md](docs/research/round-0.110.0.md) - sources and
  changes for the live instance explorer and modern instance layout round.
- [docs/research/round-0.111.0.md](docs/research/round-0.111.0.md) - sources and
  changes for the decompiler fixes round.
- [docs/research/round-0.112.0.md](docs/research/round-0.112.0.md) - sources and
  changes for the problems view and live lint round.
- [docs/research/round-0.113.0.md](docs/research/round-0.113.0.md) - sources and
  changes for the editor diagnostics round.
- [docs/research/round-0.114.0.md](docs/research/round-0.114.0.md) - sources and
  changes for the symbol navigation round.
- [docs/research/round-0.115.0.md](docs/research/round-0.115.0.md) - sources and
  changes for the more Luau lints round.
- [docs/research/round-0.116.0.md](docs/research/round-0.116.0.md) - sources and
  changes for the hover info, sticky scroll and comparison fix round.
- [docs/research/round-0.117.0.md](docs/research/round-0.117.0.md) - sources and
  changes for the replace in all tabs, fix all and more lints round.
- [docs/research/round-0.118.0.md](docs/research/round-0.118.0.md) - sources and
  changes for the signature help, two more quick fixes and five lints round.
- [docs/research/round-0.119.0.md](docs/research/round-0.119.0.md) - sources and
  changes for the nine more Luau lints, two quick fixes and inlay hints round.
- [docs/research/round-0.120.0.md](docs/research/round-0.120.0.md) - sources and
  changes for the workspace symbols, call hierarchy and streamer mode round.
- [docs/research/round-0.121.0.md](docs/research/round-0.121.0.md) - sources and
  changes for the find in workspace files, bracket highlight and indent guides
  round.
- [docs/research/round-0.122.0.md](docs/research/round-0.122.0.md) - sources and
  changes for the go to type definition, require links and whole word search
  round.
- [docs/research/round-0.123.0.md](docs/research/round-0.123.0.md) - sources and
  changes for the regex search, occurrence highlight and todos round.
- [docs/research/round-0.124.0.md](docs/research/round-0.124.0.md) - sources and
  changes for the big UI/UX pass: simple mode, clear inputs and clean copy.
- [docs/research/round-0.125.0.md](docs/research/round-0.125.0.md) - sources and
  changes for the VM hooks: hash scan, inline detour and the luau_load log.
- [docs/research/round-0.126.0.md](docs/research/round-0.126.0.md) - sources and
  changes for the Roblox API lints round.
- [docs/research/round-0.127.0.md](docs/research/round-0.127.0.md) - sources and
  changes for the API hover, read-only writes and deprecated enum items round.
- [docs/research/round-0.128.0.md](docs/research/round-0.128.0.md) - sources
  and changes for the Repo agent round.
- [docs/research/round-0.129.0.md](docs/research/round-0.129.0.md) - sources and
  changes for the Faster learning repo agent round.
- [docs/research/round-0.130.0.md](docs/research/round-0.130.0.md) - sources and
  changes for the Sharper repo agent checks and learning round.
- [docs/research/round-0.131.0.md](docs/research/round-0.131.0.md) - sources and
  changes for the Sharper and faster repo agent round.
- [docs/research/round-0.132.0.md](docs/research/round-0.132.0.md) - sources and
  changes for the Sharper repo agent checks and time-aware learning round.

## License

MIT. See [LICENSE](LICENSE).
