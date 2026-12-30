# Round 0.130.0 - Sharper repo agent checks and learning

Date: 2026-12-29. Scope: keep improving the repo agent that shipped in 0.128.0
and learned faster in 0.129.0. This round adds two real checks and two real
actions, sharpens the memory check, makes the learning react to recent
outcomes per context, grows the cooldown for repeated failures, adds a CLI
flag for the cooldown, keeps the cycle count and the last observation in
memory, and reads the git head in the observation. No LLM and no network calls
in a cycle.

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
   from 0.129.0.
3. **Repo files**: `README.md` (docs index, Repo agent section, CLI command
   block), `docs/BUILD.md`, `docs/architecture.md`, `docs/FEATURES.md`,
   `docs/limitations.md`, `CHANGELOG.md`, `docs/RELEASE_NOTES.md`,
   `docs/research/round-*.md`, `src/common/settings_io.*`,
   `src/common/signature.*`, `caesium-signatures.json`, `tests/fixtures/*.json`
   and `.github/workflows/{ci,release}.yml` (the pinned `actions/checkout`
   commit and the `permissions:` blocks).
4. **Earlier round note**: `docs/research/round-0.129.0.md` (what the agent
   did, what was left out and the release pattern).

The shared web search quota for the day was used up before this round, so no
new web pages were fetched; the work uses the repo files and the shared spec.

## What changed

- **New check `readme_flags`** (14 checks total): reads every `--agent-*` flag
  from `src/ui/main.cpp` and requires it in the README command block (lines
  that start with `caesium.exe --agent-`). Prose mentions do not count, so a
  flag that is only described in a paragraph still fails. Detail names the
  missing flags.
- **New check `workflows_pinned`**: every `uses:` line in
  `.github/workflows/*.yml` must pin its action to a 40-hex commit SHA (local
  `./` actions are skipped) and each workflow must have a `permissions:`
  block. Detail lists every unpinned action and every workflow without
  permissions. The real repo has 3 pinned `actions/checkout` lines in 2
  workflows.
- **Sharper `memory` check**: blocked entries must have a kind, a context and
  a valid ISO `retry_after`; context stats must belong to a kind that exists
  in `stats` and never have more tries than their kind; history rows must have
  a timestamp, kind and context. Detail also shows the cycle count.
- **New action `fix_readme_flags`** (base 0.72, context `README CLI`): inserts
  the missing `caesium.exe --agent-<flag>` lines after the last line of the
  README command block, padded to the same 38-column layout with a short
  `rem` note from a small flag table, and falls back to `rem repo agent flag`
  for an unknown flag. Idempotent; dry run computes the same plan.
- **New action `clear_stale_blocks`** (base 0.45, context `blocked`): a blocked
  `(kind, context)` whose mapped check now passes is stale; this action runs
  the checks, drops those entries from `blocked` and keeps the rest. It scores
  above `verify_repo` (0.25) so memory health is fixed before a plain verify.
  Unknown kinds and kinds whose check still fails stay blocked. Dry run
  reports what it would clear.
- **CLI**: `--agent-cooldown <seconds>` sets the base retry cooldown
  (`ActionOptions.cooldown_seconds`); `--agent-status` also prints the learned
  rate per kind and the cycle count with the last observation line.
- **Learning** (`learn`, `agent-memory.json`):
  - New `context_recent_rate(kind, context)` weights the last 12 outcomes of
    that exact pair with a 0.75 decay per step (falls back to `context_rate`).
    `learned_rate = 0.35 * kind_rate + 0.20 * recent_rate + 0.30 *
    context_rate + 0.15 * context_recent_rate`. With no history or context
    data it still equals `kind_rate`, so the shared
    `score = base * (0.25 + 0.75 * rate)` formula holds.
  - `cooldown_for_failures(failures, base)` doubles the cooldown for each
    failure past the second: 6 h, 12 h, 24 h, 48 h cap (`kMaxBackoffSteps =
    3`). `learn` stores the new `retry_after`; `block_retry_epoch` uses the
    same function when an old memory file has no `retry_after`.
  - Memory keeps `cycles` (incremented on every real cycle, including an idle
    one) and `last_observation` (`ts`, `version`, `checks`, `passed`,
    `failed`, `duration_ms`, `top`). Dry runs never write. Old memory files
    without these fields load fine with zero and an empty record.
  - `summarize_memory` and `status` fill `recent` and `learned` per kind;
    `status_json` and `memory_summary_json` add `cycles`, `last_observation`,
    `recent` and `learned`.
- **Observation**: `observe` reads the git branch and short commit from
  `.git` (a `.git` directory, a `gitdir:` file for worktrees, `commondir` and
  `packed-refs` included) without running a subprocess and stores it as `git`
  (`main @ 447e7fb1`, `detached @ <8 hex>` or `unknown`) in the observation
  and its JSON.
- **Panel and status text**: each kind row shows the learned rate, the panel
  header shows the cycle count, and the panel adds a "last observation" line
  (`last cycle · 14/14 checks in 320 ms · verify_repo:repo`).
- **Tests**: 4 new cases in `tests/test_portable.cpp`:
  `agent_readme_flags_check_and_fix`,
  `agent_workflows_pinned_and_sharper_memory_check`,
  `agent_stale_blocks_and_idle_cycle` and
  `agent_backoff_context_recency_and_git_head`, plus updated assertions for
  14 checks, the four-rate blend, the 12 h retry after a failed explore,
  cycles and last observation in the JSON and status, and the git head.
  `tests/test_ui_fx.cpp` updates `agent_panel_formats_status_rows` for the
  learned rate and the observation line.
- **Docs**: README (`Repo agent` section, version 0.130.0), `docs/BUILD.md`,
  `docs/architecture.md`, `docs/FEATURES.md`, `docs/limitations.md`,
  `docs/RELEASE_NOTES.md`, `CHANGELOG.md`.

## Real run

- `caesium.exe --agent-run --agent-dry-run`: planned to add `--agent-cooldown`
  to the README command block, no files written. Line:
  `agent: document missing agent CLI flags in README · hit rate 100% (8/8) · 0 blocked`.
- `caesium.exe --agent-run`: fixed the README command block for real with the
  new action (`added --agent-cooldown to the README command list`), hit rate
  100% (9/9).
- `caesium.exe --agent-run`: ran `verify_repo` (14 checks passed, 10/10).
- `caesium.exe --agent-run --agent-json`: ran `verify_repo` (11/11; observation
  took 404 ms, git `detached @ 447e7fb1`, memory check shows 5 kinds and 3
  contexts).
- `caesium.exe --agent-run`: ran `verify_repo` (12/12).
- Final line: `agent: verify repo checks · hit rate 100% (12/12) · 0 blocked`.
- `--agent-status`: 5 kinds with rate, learned rate, confidence and streak
  (for example `verify_repo: 7/7 wins, rate 89%, learned 87%, confidence 78%,
  streak 0`), 3 context rows, `cycles 4, last observe 14/14 checks in 424 ms
  on 0.130.0`.
- `agent-memory.json` keeps the 0.129.0 history and adds the four real
  outcomes of this round (fix_readme_flags, verify_repo x3), plus `cycles: 4`,
  `last_observation` and the new `fix_readme_flags / README CLI` context.

## Tests

- `ctest --test-dir build -C Release --output-on-failure`: 7/7 passed
  (common 2.86 s, vm-hook 0.01 s, core-e2e 1.83 s, inject 13.12 s, portable
  44.73 s, ui-fx 0.02 s, update-apply 8.91 s; total 71.53 s).
- Suites: `test-common` 112/112, `test-ui` 184/184, `test-portable` 78/78
  (4 new agent tests), `test-core-e2e` 2/2, `test-inject` 35/35,
  `test-update` 3/3, `test-vm-hook` 6/6.
- Hidden renders: 588 PNGs at six sizes, 0 failures, including `-agent` and
  `-agentlight` with the new panel rows (12/12, 4 cycles, 14 checks).

## What is not done yet

- The agent still does not run a build or CTest inside a cycle, and it does
  not call `gh`, so `ci` reports the workflow files only.
- `workflows_pinned` and `readme_flags` are check-only for `workflows_pinned`:
  an unpinned action is reported as an error, not rewritten, because the real
  commit SHA cannot be resolved without the network.
- The English check is still a Spanish word and punctuation heuristic, not a
  translator.
- `clear_stale_blocks` runs the checks again inside `act` (about half a
  second) instead of reusing the observation; it only runs when a stale block
  exists.
