# Round 0.128.0 - Repo agent

Date: 2026-12-29. Scope: every ezurinho repo gets one autonomous agent with
the same pattern as the ezur-bot research agent: OBSERVE, DECIDE with rules,
ACT, LEARN from memory. No LLM, not a chatbot. Caesium gets it in C++ with the
same contract names (`observe`, `decide`, `act`, `learn`, `run_cycle`,
`status`), the shared memory schema and the one-line report.

## Sources checked

1. **Shared repo agent spec** (`agent_spec.md` in the crew work folder): the
   exact contract (five entry points, observation fields, candidate fields,
   `score = base * (0.25 + 0.75 * rate(kind))`, memory schema, block after two
   failures, report line, CLI flags, learning tests).
2. **Caesium's own repo files**: `CMakeLists.txt` (project version and pinned
   Luau 0.750, ImGui v1.93.1, editor rev), `README.md` (badge, install lines,
   96 render suffixes at six sizes = 576 PNGs, docs index), `CHANGELOG.md`,
   `docs/RELEASE_NOTES.md`, `docs/FEATURES.md`, `docs/limitations.md`,
   `docs/BUILD.md`, `docs/renders/`, `docs/research/round-*.md`,
   `caesium-signatures.json`, `tests/fixtures/*.json`,
   `src/common/settings_io.{hpp,cpp}`, `src/common/signature.{hpp,cpp}`,
   `src/common/version.{hpp,cpp}` and `.github/workflows/{ci,release}.yml`.
3. **Earlier rounds in this repo**: `docs/research/round-0.127.0.md` (render
   capture pattern, test counts and release steps), `round-0.124.0.md` (theme
   tokens and light mode) and the palette and modal helpers in `src/ui/`.

The shared web search quota for the day was used up before this round, so no
new web pages were fetched; the work uses the repo files and the shared spec.

## What changed

- **Agent core** (`src/agent.hpp`, `src/agent.cpp`, compiled into
  `caesium-common` and the portable core):
  - `observe(options)` resolves the checkout (explicit `repo_root`, then
    `CAESIUM_REPO_ROOT`, then the start folder and the executable folder up
    to 12 levels) and runs 11 light checks: `version_consistency`,
    `readme_truth`, `render_count`, `docs_index`, `english`, `signatures`,
    `fixtures`, `settings`, `memory`, `ci_workflows` and `deps_pinned`.
    `tests` carries the check counts and `command = "repo checks"`; `errors`
    lists up to 10 failing checks plus failed history details; `deps` counts
    missing, outdated (0, no network) and pinned (3); `timestamp` is ISO 8601
    UTC.
  - `decide(observation, options)` loads `agent-memory.json` and emits
    candidates with `base`, `score = base * (0.25 + 0.75 * rate(kind))` and
    `rate(kind) = (wins + 1) / (wins + losses + 2)` (starts at 0.5). Rules:
    `bump_version_consistency` 0.95, `init_memory` 0.92,
    `fix_readme_render_count` 0.85, `fix_docs_index` 0.80 and `verify_repo`
    0.25 when every check passes. Blocked `(kind, context)` pairs are
    skipped; candidates sort by score, then base, then kind, then context.
  - `act(candidate, options)` applies safe, idempotent actions:
    - `bump_version_consistency`: rewrites the README badge and
      `caesium-<version>-setup.exe` / `.zip` names, the first line of
      `docs/RELEASE_NOTES.md`, the top `## <version> - ` headings of
      `CHANGELOG.md` and `docs/FEATURES.md`, and the
      `Caesium <version> is a foundation` line of `docs/limitations.md` to
      the CMakeLists version. Historical mentions such as `0.100.0` in
      README prose are left alone. If the build version differs from
      CMakeLists it says so and returns `ok = false` after syncing.
    - `fix_readme_render_count`: counts `.png` files in `docs/renders` and
      updates `(N renders)` in README plus `: N frames across` and
      `draws N real workspace frames` in `docs/BUILD.md`.
    - `fix_docs_index`: inserts missing `docs/research/round-*.md` links into
      the README docs list in version order, with the description taken from
      the doc heading (or `sources and changes for round X`).
    - `init_memory`: writes a fresh `agent-memory.json`; if the old file is
      corrupt it archives it to `agent-memory.archive-<ts>.json` first.
    - `verify_repo`: re-runs the checks and returns `ok` when all pass.
    - `dry_run` computes every change and returns `ok = true, changed = true`
      with a `dry run:` detail without writing files or memory.
  - `learn(candidate, result, options)` appends a history row (newest 200),
    updates `stats[kind]` (wins, losses, tries, last), computes the trailing
    failure streak for `(kind, context)` from history, adds or updates a
    `blocked` entry at 2 failures and removes it on a success. Saves are
    atomic (`.tmp` then rename); a corrupt memory file is archived before
    being replaced.
  - `run_cycle(options)` returns `{observation, candidates, chosen, result,
    memory, report_line, dry_run}`; `report_line` is
    `agent: <chosen title or "nothing to do"> · hit rate NN% (wins/tries) · N blocked`.
    `status(options)` returns hit rate, wins, tries, per-kind stats, blocked
    list, last history entry and the same report line.
  - JSON helpers (`observation_json`, `cycle_json`, `status_json`) and
    `reset_memory` (archive to `agent-memory.archive-<ts>.json`, write fresh).
- **CLI** (`src/ui/main.cpp`): `--agent-run`, `--agent-status`, `--agent-json`,
  `--agent-dry-run`, `--agent-reset` and `--agent-root <dir>`. A GUI build has
  no console of its own, so `ensure_console_output` borrows the parent
  console when stdout is not redirected; redirected output works as usual.
- **UI**: `src/ui/app_agent.cpp` (panel, `run_agent_cycle`, `preview_agent`),
  `src/ui/agent_panel.hpp` (pure row text helpers), the sidebar one-line row
  in `src/ui/look.cpp` (orbit mark, status dot, clipped report line, click
  opens the panel), the Settings `Repo agent` row in `src/ui/app.cpp`, and
  Ctrl+P / Ctrl+K entries in `src/ui/app_palette.cpp`. The panel shows the
  report strip, `run cycle` / `dry run` / `refresh`, all checks with green or
  red dots, per-kind learned stats, blocked rows and the last outcome. Colours
  come from the active theme, so the daylight theme works too.
- **Renders** (`src/ui/main.cpp`): new `-agent` (carbon) and `-agentlight`
  (daylight) captures at the end of the render sequence; the six sizes give
  12 new PNGs (588 total).
- **Tests**: 9 new cases in `tests/test_portable.cpp` (checks, ranking and
  Laplace rate, block after two failures and clear on success, history cap
  and persistence, dry run writes nothing, version/render/docs/memory
  actions, real repo cycle on a copy of the checkout, JSON and reset, English
  / signatures / fixtures failures) and 1 new case in `tests/test_ui_fx.cpp`
  (panel row formatting). `tests.bat` runs configure, build and ctest from the
  repo root.
- **Memory**: `agent-memory.json` is committed at the repo root with the real
  outcomes from this round's cycles (memory init, render count, docs index,
  verify repo).
- **Docs**: README (`Repo agent` section, version 0.128.0, render count),
  `docs/BUILD.md`, `docs/architecture.md`, `docs/FEATURES.md`,
  `docs/limitations.md`, `docs/RELEASE_NOTES.md`, `CHANGELOG.md`.

## Tests

- `test-common` 112/112, `test-ui` 184/184, `test-portable` 70/70,
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6, ctest 7/7.
- 588 hidden renders at six sizes, 0 failures, including `-agent` and
  `-agentlight`.

## What is not done yet

- The agent does not run a build or CTest inside a cycle, and it does not call
  `gh`, so `ci` reports the workflow files only and `last run unknown`.
- The English check is a Spanish word and punctuation heuristic, not a
  translator.
- Broken README links, bad signatures and bad fixtures are reported as errors
  but have no auto-fix, because rewriting or deleting them without a human
  could hide real problems.
- The panel runs a cycle on the UI thread; it is light (static checks and
  small file edits) but a slower checkout would want a worker thread.
