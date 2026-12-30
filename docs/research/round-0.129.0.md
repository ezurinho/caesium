# Round 0.129.0 - Faster learning repo agent

Date: 2026-12-29. Scope: keep improving the repo agent that shipped in 0.128.0.
This round adds a real new check and action, sharpens the docs index rules,
makes the learning faster and more aware of context, adds a cooldown before a
blocked action is tried again, shows confidence in status, and speeds up
observation. No LLM and no network calls in a cycle.

## Sources checked

1. **Shared repo agent spec** (`agent_spec.md` in the crew work folder): the
   core contract and the "Every round after the first" section. The round
   asks for at least one real new action or check, sharper rules, better
   learning (context-aware rates, a failure streak that resets on success, a
   recency-weighted rate, exploring a lower-ranked action when the top one is
   blocked, a cooldown before retrying a blocked action, per-kind confidence
   in status) and faster or more useful observation.
2. **Caesium's own agent code**: `src/agent.hpp`, `src/agent.cpp`,
   `src/ui/agent_panel.hpp`, `src/ui/app_agent.cpp`, `src/ui/main.cpp`,
   `tests/test_portable.cpp`, `tests/test_ui_fx.cpp` and `agent-memory.json`
   from 0.128.0.
3. **Repo files**: `README.md` (docs index, Repo agent section),
   `docs/BUILD.md`, `docs/architecture.md`, `docs/FEATURES.md`,
   `docs/limitations.md`, `CHANGELOG.md`, `docs/RELEASE_NOTES.md`,
   `docs/research/round-*.md`, `src/common/settings_io.*`,
   `src/common/signature.*`, `caesium-signatures.json`, `tests/fixtures/*.json`
   and `.github/workflows/{ci,release}.yml`.
4. **Earlier round note**: `docs/research/round-0.128.0.md` (what the agent
   did, what was left out and the release pattern).

The shared web search quota for the day was used up before this round, so no
new web pages were fetched; the work uses the repo files and the shared spec.

## What changed

- **New check `docs_links`** (12 checks total): scans relative markdown links
  in `README.md`, `docs/*.md` and `docs/research/*.md` (skipping fenced code
  blocks and inline code), ignores `http`, `https`, `mailto`, `data` and
  anchor-only links, and fails when a target does not exist or contains a
  backslash separator. Detail lists every broken `file -> target` pair. The
  real repo has 39 relative links in 42 docs and all resolve.
- **New action `fix_docs_links`** (base 0.78, one candidate per broken file):
  repairs a broken link when its basename matches one file in the repo
  (relative path computed from the linking file) and turns `\` into `/` when
  the normalized path exists. Links with no unique match return `ok = false`
  with `cannot resolve <file> -> <target>`; nothing is guessed. Dry run
  computes the same plan without writing. Because the context is the linking
  file, a file that fails twice is blocked on its own while other files still
  run.
- **Sharper `docs_index` and `fix_docs_index`**: the check now also fails when
  round entries are out of version order, duplicated, or have no description.
  The action inserts missing round notes, sorts the list by version, keeps the
  first copy of a duplicate and fills empty descriptions from the round doc
  heading, wrapping entries at 80 columns. Existing hand-written descriptions
  stay as they are.
- **Learning** (`learn`, `agent-memory.json`):
  - `stats` and `contexts` (kind -> context) keep wins, losses, tries, a
    `streak` and `last`. A failure raises the streak; a success resets it to
    zero. Old memory files without `contexts` rebuild the context stats from
    history on the next outcome, so the 0.128.0 wins carry over.
  - `kind_rate` stays the contract Laplace rate
    `(wins + 1) / (wins + losses + 2)`. New `context_rate` is the Laplace rate
    for `(kind, context)` (falls back to `kind_rate`), `recent_rate` weights
    the last 12 outcomes with a 0.75 decay per step (falls back to
    `kind_rate`), and `learned_rate = 0.40 * kind + 0.25 * recent + 0.35 * context`.
    With no history or context data `learned_rate == kind_rate`, so the shared
    `score = base * (0.25 + 0.75 * rate)` formula still holds.
  - Blocked entries carry `retry_after` (six-hour default cooldown,
    `kDefaultCooldownSeconds`). `block_active` and `block_expired` read it.
    While the cooldown runs the candidate is skipped and the next ranked
    action is chosen. After the cooldown the candidate comes back once with
    `explore = true` and score times 0.6; a success clears the block and
    resets the streak, a failure raises `failures`, refreshes `since` and
    sets a new `retry_after`.
  - When every candidate is blocked the cycle reports `nothing to do`
    honestly and keeps the observation.
- **Confidence in status**: `stat_confidence(stat) = tries / (tries + 2)`.
  `status_json` and `memory_summary_json` include `rate`, `confidence`,
  `streak` and `last` per kind plus the `contexts` map and blocked
  `retry_after`. `--agent-status` prints `wins/tries wins, rate, confidence,
  streak`, context rows and the blocked retry time. The Repo agent panel
  shows confidence and streak on each kind row, the context rows and the
  blocked retry time; the sidebar tooltip now uses a real middle dot.
- **Faster observation**: a `FileCache` is shared across checks in
  `observe` and `verify_repo`, so README, CMakeLists, BUILD and the docs are
  read once instead of several times. `observe` reads memory once and reuses
  it for the memory check and the error list; `run_cycle` loads memory once
  and passes it to `decide_with_memory`. `Observation.duration_ms` and
  `duration_ms` in the JSON record how long observation took. The English
  scan skips `agent-memory.archive-*.json`.
- **Tests**: 4 new cases in `tests/test_portable.cpp`:
  `agent_docs_links_check_and_fix`, `agent_docs_index_order_duplicates_and_descriptions`,
  `agent_context_recency_and_confidence` and
  `agent_cooldown_explore_and_blocked_fallback`, plus updated assertions for
  12 checks, streak reset, retry time, confidence, contexts and duration in
  the existing agent tests. `tests/test_ui_fx.cpp` updates
  `agent_panel_formats_status_rows` for confidence, streak, context rows and
  the blocked retry time.
- **Memory**: the real `agent-memory.json` keeps the 0.128.0 history and adds
  the new real cycles from this round (docs index, render count and verify
  repo), now with context stats, streaks and retry fields.
- **Docs**: README (`Repo agent` section, version 0.129.0), `docs/BUILD.md`,
  `docs/architecture.md`, `docs/FEATURES.md`, `docs/limitations.md`,
  `docs/RELEASE_NOTES.md`, `CHANGELOG.md`.

## Real run

- `caesium.exe --agent-run --agent-dry-run`: planned to add 0.129.0 to the
  README docs index, no files written.
- `caesium.exe --agent-run`: fixed the README docs index for real
  (`updated the README docs index: added 0.129.0`, hit rate 100% (6/6)).
- `caesium.exe --agent-run`: ran `verify_repo` (12 checks passed, 7/7) and
  again with `--agent-json` (12 checks passed, 8/8; observation took 529 ms).
- Final line: `agent: verify repo checks · hit rate 100% (8/8) · 0 blocked`.
- `agent-memory.json` keeps the five 0.128.0 outcomes and adds the three new
  real outcomes, with per-context stats for `fix_docs_index / README docs` and
  `verify_repo / repo`.

## Tests

- `test-common` 112/112, `test-ui` 184/184, `test-portable` 74/74,
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6, ctest 7/7.
- 588 hidden renders at six sizes, 0 failures, including `-agent` and
  `-agentlight`.

## What is not done yet

- The agent still does not run a build or CTest inside a cycle, and it does
  not call `gh`, so `ci` reports the workflow files only.
- The docs link fix repairs links only when the basename matches one file in
  the repo; a link to a deleted file with no replacement fails honestly and
  blocks that file after two failures.
- The cooldown is a code constant; there is no CLI flag to change it yet.
- The English check is still a Spanish word and punctuation heuristic, not a
  translator.
