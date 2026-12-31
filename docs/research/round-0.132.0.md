# Round 0.132.0 - Sharper repo agent checks and time-aware learning

Date: 2026-12-31. Scope: keep improving the repo agent that shipped in 0.128.0
and got sharper and faster in 0.131.0. This round adds one real check and one
real action, makes the recency part of the learned rate time-aware, and makes
observation more useful with the time of every check and the slowest check
saved in memory, status and the panel. No LLM and no network calls in a cycle.

## Sources checked

1. **Shared repo agent spec** (`agent_spec.md` in the crew work folder): the
   core contract and the "Every round after the first" section. The round
   asks for at least one real new action or check, sharper rules, better
   learning (context-aware rates, a failure streak that resets on success, a
   recency-weighted rate, exploring a lower-ranked action when the top one is
   blocked, a cooldown before retrying a blocked action, per-kind confidence
   in status) and faster or more useful observation, and says the agent must
   never sit idle.
2. **Caesium's own agent code**: `src/agent.hpp`, `src/agent.cpp`,
   `src/ui/agent_panel.hpp`, `src/ui/app_agent.cpp`, `src/ui/main.cpp`,
   `tests/test_portable.cpp`, `tests/test_ui_fx.cpp` and `agent-memory.json`
   from 0.131.0.
3. **Repo docs and scripts**: `README.md` (docs index, Repo agent section, CLI
   command block, anchors), `docs/*.md` (every backticked repo path),
   `docs/BUILD.md`, `docs/SUNC.md`, `docs/architecture.md`, `docs/FEATURES.md`,
   `docs/limitations.md`, `CHANGELOG.md`, `docs/RELEASE_NOTES.md`,
   `docs/research/round-*.md`, `scripts/*`, `.github/workflows/*.yml` and
   `docs/renders/*.png`.
4. **Earlier round note**: `docs/research/round-0.131.0.md` (what the agent
   did, what was left out and the release pattern).

No new web pages were fetched for this round; the work uses the repo files and
the shared spec. The repo agent lives in `src/agent.hpp` and `src/agent.cpp`;
the [Repo agent section](../../README.md) in the README lists its checks and
actions.

## What changed

- **New check `doc_paths`** (18 checks total): every backticked repo path in
  `README.md` and `docs/*.md` outside fenced code blocks is checked. A token
  counts when it has no spaces, starts with `src/`, `docs/`, `scripts/`,
  `tests/`, `.github/` or `portable/`, ends with a known extension (`.cpp`,
  `.hpp`, `.h`, `.md`, `.lua`, `.py`, `.ps1`, `.cmd`, `.vbs`, `.yml`, `.yaml`,
  `.json`, `.txt`, `.bat`, `.ico`, `.rc`, `.manifest`), and has none of `*`,
  `\`, `:`, `(`, `)` or `/.` (so shorthand like `minimap.hpp/.cpp` and
  globs are skipped). The path must exist; a directory such as `docs/renders`
  counts. The historical `docs/research/*.md` notes are not scanned. Detail is
  `N doc paths exist` (215 in this repo) or `broken: file -> path` joined by
  `; `. The new check found one real stale path in `docs/SUNC.md`:
  `src/core/player_memory.hpp` is really `src/common/player_memory.hpp`.
- **New action `fix_docs_paths`** (base 0.74, one candidate per broken file):
  for each broken path it takes the basename, looks for the one file in the
  repo with that name and rewrites the path to that file's repo-relative path;
  when no unique file exists it reports `cannot resolve <file> -> <path>`
  honestly. Dry run computes the same plan without writing, a clean file
  answers `paths in <file> already exist`, and a success is idempotent.
- **Time-aware recency in learning**: the recent kind rate and the recent
  context rate now multiply every history row by
  `0.5^(age / kRecencyHalfLifeSeconds)` with a three-day half-life
  (`kRecencyHalfLifeSeconds = 3 * 24 * 3600`), on top of the existing 0.75
  position decay over the last 12 rows. A loss today counts full, a loss
  three days old counts half and a loss thirty days old counts about 0.1%.
  Missing or future timestamps keep the full weight. `recent_rate`,
  `context_recent_rate` and `learned_rate` take an optional `now_epoch`
  (default 0 means now) so tests are deterministic, and `decide` passes the
  cycle time to `learned_rate`.
- **Faster, more useful observation**: `run_checks` records the time of every
  check; the observation and its JSON add `check_times` (name to ms) next to
  `slowest_check` and `slowest_check_ms`. The slowest check and its time are
  saved in `agent-memory.json` as part of `last_observation` (old memory files
  without them load with empty and 0), printed by `--agent-status` as
  `(slowest <name> <ms> ms)` and shown in the panel observation line as
  `slowest <name> <ms> ms`.
- **Tests**: 3 new cases in `tests/test_portable.cpp`:
  `agent_doc_paths_check_and_fix`, `agent_time_aware_recency` and
  `agent_check_times_and_slowest_in_memory`, plus updated assertions for 18
  checks, the next round name (`round-0.133.0.md`) in the fake-round tests,
  the check times and the time-aware score tolerance.
  `tests/test_ui_fx.cpp` updates `agent_panel_formats_status_rows` for 18
  checks, 0.132.0 and the slowest check variant.
- **Docs**: README (`Repo agent` section, version 0.132.0), `docs/BUILD.md`,
  `docs/architecture.md`, `docs/FEATURES.md`, `docs/limitations.md`,
  `docs/RELEASE_NOTES.md`, `CHANGELOG.md`.

## Real run

- `caesium.exe --agent-run --agent-dry-run`: planned to update the README
  round docs index (add 0.132.0), no files written. Line:
  `agent: update the README round docs index · hit rate 100% (16/16) · 0 blocked`.
- `caesium.exe --agent-run`: updated the README docs index for real with
  `fix_docs_index` (`updated the README docs index: added 0.132.0`), hit rate
  100% (17/17).
- `caesium.exe --agent-run`: fixed the real stale path in `docs/SUNC.md` with
  the new `fix_docs_paths` action
  (`fixed docs/SUNC.md -> src/common/player_memory.hpp`), hit rate 100%
  (18/18). `doc_paths` found one broken path out of 215 on the first run.
- `caesium.exe --agent-run --agent-json`: ran `verify_repo` (18 checks
  passed, 19/19; observation took 846 ms, slowest check `english` 408 ms;
  `check_times` had 18 entries with `docs_anchors` 169 ms, `docs_links`
  164 ms and `doc_paths` 72 ms; `doc_paths` reported `215 doc paths exist`,
  `docs_anchors` 2 anchors resolve in 2 docs, `release_inputs` 15 release
  inputs present, `render_refs` 8 named renders exist in docs/renders, memory
  check shows 7 kinds, 5 contexts and 10 cycles). The `git` field read
  `detached @ 60b823cc`.
- `caesium.exe --agent-run`: ran `verify_repo` (18 checks passed, 20/20).
- Final line: `agent: verify repo checks · hit rate 100% (20/20) · 0 blocked`.
- `--agent-status`: 7 kinds with rate, learned rate, confidence and streak
  (for example `verify_repo: 11/11 wins, rate 92%, learned 90%, confidence 85%,
  streak 0` and `fix_docs_paths: 1/1 wins, rate 67%, learned 67%, confidence
  33%, streak 0`), 5 context rows including
  `fix_docs_paths / docs/SUNC.md`, and
  `cycles 12, last observe 18/18 checks in 817 ms (slowest english 459 ms) on
  0.132.0 (2026-12-31T03:27:46Z) via verify_repo:repo`.
- `agent-memory.json` keeps the 0.131.0 history and adds the four real
  outcomes of this round (fix_docs_index, fix_docs_paths, verify_repo x2),
  `cycles: 12`, `last_observation` with `slowest_check: english` and
  `slowest_check_ms: 459`, and the new `fix_docs_paths / docs/SUNC.md`
  context.

## Tests

- Local suites on Windows (run one at a time): `test-common` 112/112,
  `test-ui` 184/184, `test-portable` 84/84 (3 new agent tests),
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6. All 426 tests pass.
- The first CI run on this round failed in `test-portable` because the temp
  repo used by the agent tests copied `tests/fixtures` but not the test
  source files that the docs mention in backticks (`tests/test_common.cpp`,
  `tests/test_hyperion_guard.cpp`, `tests/test_vm_hook.cpp`,
  `tests/test_core_e2e.cpp`), so the new `doc_paths` check failed inside the
  temp repo. The follow-up commit copies the flat `tests/*.cpp` files into
  the temp repo; with that fix `test-portable` passes 84/84 and the CI run
  is green.
- Hidden renders: skipped this round because a game was running on the PC
  during the release window; the 588 renders from 0.131.0 stay in place.

## What is not done yet

- The agent still does not run a build or CTest inside a cycle, and it does
  not call `gh`, so `ci` reports the workflow files only.
- `doc_paths` is a targeted check: it skips `docs/research/*.md`, code blocks
  and shorthand tokens, and it only checks that the path exists (a file or a
  directory), not that the target is the right kind of file.
- `fix_docs_paths` repairs a broken path only when its basename matches one
  file in the repo; a renamed file with a different name stays reported as
  `cannot resolve`.
- The time-aware recency uses a fixed three-day half-life; it does not adapt
  the half-life to how often the agent runs.
- `check_times` is kept in the observation and its JSON but not in memory, so
  the saved last observation only keeps the slowest check.
- The English check is still a Spanish word and punctuation heuristic, not a
  translator.
- The 588 hidden renders were not refreshed this round because a game was
  running on the PC during the release window; the `-agent` and `-agentlight`
  captures still show the 0.131.0 panel (17 checks, 8 cycles) until the next
  render pass.
