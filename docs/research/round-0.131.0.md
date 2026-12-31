# Round 0.131.0 - Sharper and faster repo agent

Date: 2026-12-30. Scope: keep improving the repo agent that shipped in 0.128.0
and learned faster in 0.129.0 and 0.130.0. This round adds three real checks
and one real action, sharpens the learning with a failure-streak penalty, a
smaller explore factor after failed retries and a close-second explore cycle,
and makes observation faster and more useful with a shared file cache for the
English scan and the slowest check in the observation. No LLM and no network
calls in a cycle.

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
   from 0.130.0.
3. **Repo files**: `README.md` (docs index, Repo agent section, CLI command
   block, anchors), `docs/BUILD.md` (the render paragraph), `docs/architecture.md`,
   `docs/FEATURES.md`, `docs/limitations.md`, `CHANGELOG.md`,
   `docs/RELEASE_NOTES.md`, `docs/research/round-*.md`, `scripts/installer/*`,
   `scripts/*.lua`, `scripts/make-installer.ps1`, `scripts/verify-update.py`,
   `.github/workflows/release.yml`, `docs/renders/*.png` and `agent-memory.json`.
4. **Earlier round note**: `docs/research/round-0.130.0.md` (what the agent
   did, what was left out and the release pattern).

No new web pages were fetched for this round; the work uses the repo files and
the shared spec. The repo agent lives in `src/agent.hpp` and `src/agent.cpp`;
the [Repo agent section](../../README.md#repo-agent) in the README lists its
checks and actions.

## What changed

- **New check `docs_anchors`** (17 checks total): every markdown link with a
  `#fragment` in `README.md`, `docs/*.md` and `docs/research/*.md` outside
  fenced code and inline code is checked against the headings of the target
  file (the same file for an anchor-only link; a missing target file is left
  to `docs_links`). Heading slugs follow GitHub: lowercase, spaces to `-`,
  punctuation dropped, bytes >= 0x80 kept, and duplicate headings get `-1`,
  `-2` suffixes. Detail is `N anchors resolve in M docs`, or
  `broken: file -> #anchor` / `file -> target#anchor` joined by `; `.
- **New check `release_inputs`**: the nine files the release workflow needs
  (`scripts/make-installer.ps1`, `scripts/verify-update.py`,
  `scripts/installer/install.cmd`, `run.vbs`, `uninstall.cmd`,
  `caesium-signatures.json`, `LICENSE`, `README.md`, `docs/limitations.md`)
  exist and are not empty, plus at least one non-empty `scripts/*.lua`. Detail
  is `N release inputs present` (15 in this repo) or `missing: ...`.
- **New check `render_refs`**: reads the backticked `-name` tokens in the
  render paragraph of `docs/BUILD.md` (the line with `frames across`) and
  requires a `docs/renders/caesium-*-<name>.png` for each. Detail is
  `8 named renders exist in docs/renders` or `missing from docs/renders: ...`.
- **New action `fix_docs_anchors`** (base 0.76, one candidate per broken
  file): rewrites a broken anchor to the exact heading slug when a heading
  matches ignoring case and is unique; otherwise it reports
  `cannot resolve <file> -> #<anchor>` honestly. Dry run computes the same
  plan without writing; idempotent.
- **Better learning**:
  - `streak_factor(memory, kind, context)` is 1.0 with no failures, 0.92
    after one and 0.84 after two or more (`kStreakPenalty = 0.08`, cap 2); it
    uses the context streak when the `(kind, context)` stat exists, else the
    kind streak. `learned_rate` is the four-rate blend times this factor, so
    a recent failure lowers the score before the block starts.
  - `explore_factor(failures)` shrinks the explore score factor with the
    failure count: 0.6 at two failures, 0.48 at three, 0.384 at four or more
    (two 0.8 steps); `blocked_failures` reads the failures from the blocked
    entry and `decide` uses `explore_factor` for expired blocks.
  - Close-second explore: every fifth cycle (`kExploreEveryCycles = 5`,
    `cycles % 5 == 4`), when the top candidate is proven
    (`stat_confidence >= kExploreConfidence = 0.75`) and the second candidate
    scores at least `kExploreMargin = 0.70` of the top score, the second one
    is marked `explore` with the reason `; exploring a close second action to
    learn` and tried first.
- **Faster, more useful observation**: `check_english` reads through the
  shared `FileCache` instead of opening files again, and `run_checks` times
  every check; the observation and its JSON add `slowest_check` and
  `slowest_check_ms`.
- **Tests**: 3 new cases in `tests/test_portable.cpp`:
  `agent_docs_anchors_check_and_fix`,
  `agent_release_inputs_render_refs_and_slowest_check` and
  `agent_streak_penalty_and_close_second_explore`, plus updated assertions for
  17 checks, the streak penalty, the shrinking explore factor, the slowest
  check fields and the close-second swap. `tests/test_ui_fx.cpp` updates
  `agent_panel_formats_status_rows` for 17 checks and 0.131.0.
- **Docs**: README (`Repo agent` section, version 0.131.0), `docs/BUILD.md`,
  `docs/architecture.md`, `docs/FEATURES.md`, `docs/limitations.md`,
  `docs/RELEASE_NOTES.md`, `CHANGELOG.md`.

## Real run

- `caesium.exe --agent-run --agent-dry-run`: planned to update the README
  round docs index (add 0.131.0), no files written. Line:
  `agent: update the README round docs index · hit rate 100% (12/12) · 0 blocked`.
- `caesium.exe --agent-run`: updated the README docs index for real with
  `fix_docs_index` (`updated the README docs index: added 0.131.0`), hit rate
  100% (13/13).
- `caesium.exe --agent-run`: fixed the new round note's wrong-case anchor
  `#Repo-Agent` with the new `fix_docs_anchors` action
  (`fixed docs/research/round-0.131.0.md -> #repo-agent`), hit rate 100%
  (14/14).
- `caesium.exe --agent-run --agent-json`: ran `verify_repo` (17 checks
  passed, 15/15; observation took 876 ms, slowest check `english` 503 ms;
  `docs_anchors` 2 anchors resolve in 2 docs, `release_inputs` 15 release
  inputs present, `render_refs` 8 named renders exist in docs/renders, memory
  check shows 6 kinds, 4 contexts and 6 cycles). The `git` field read
  `unknown` in this run because the worktree `.git` link was re-registered
  after the device re-prep.
- `caesium.exe --agent-run`: ran `verify_repo` (17 checks passed, 16/16).
- Final line: `agent: verify repo checks · hit rate 100% (16/16) · 0 blocked`.
- `--agent-status`: 6 kinds with rate, learned rate, confidence and streak
  (for example `verify_repo: 9/9 wins, rate 91%, learned 89%, confidence 82%,
  streak 0`), 4 context rows, `cycles 8, last observe 17/17 checks in 986 ms
  on 0.131.0 (2026-12-31T01:03:53Z) via verify_repo:repo`.
- `agent-memory.json` keeps the 0.130.0 history and adds the four real
  outcomes of this round (fix_docs_index, fix_docs_anchors, verify_repo x2),
  `cycles: 8`, `last_observation` and the new
  `fix_docs_anchors / docs/research/round-0.131.0.md` context.

## Tests

- Suites (run one by one because the device dropped during a full `ctest`
  run): `test-common` 112/112, `test-ui` 184/184, `test-portable` 81/81
  (3 new agent tests), `test-core-e2e` 2/2, `test-inject` 35/35,
  `test-update` 3/3, `test-vm-hook` 6/6. All 423 tests pass.
- Hidden renders: 588 PNGs at six sizes, 0 failures, including `-agent` and
  `-agentlight` with the new panel rows (16/16, 8 cycles, 17 checks).

## What is not done yet

- The agent still does not run a build or CTest inside a cycle, and it does
  not call `gh`, so `ci` reports the workflow files only.
- `docs_anchors` matches GitHub-style heading slugs for the common case;
  percent-encoded anchors and reference-style links are not checked.
- `release_inputs` and `render_refs` are check-only: a missing release input
  or a render name with no PNG is reported as an error, not fixed.
- The English check is still a Spanish word and punctuation heuristic, not a
  translator.
- The close-second exploration runs on a fixed five-cycle cadence and only
  swaps the first two ranked actions; it does not search deeper.
