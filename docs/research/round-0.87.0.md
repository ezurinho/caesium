# Research note - round 0.87.0 (2026-12-21)

Scope: what the paid and free Roblox executor workspaces ship today, and what
Caesium should close next. Sources were read on 2026-12-21.

## Sources

- Wave (paid, from $4.99/week): <https://getwave.gg/> and the library entry
  <https://executor-library.com/executors> - "full Luau environment", Wave AI
  inside the editor (write, explain, fix, rework the active tab), decompiler,
  Drawing overlays, multi-client attach.
- Potassium (paid, $22.99 lifetime): <https://www.potassium.pro/> - "Smart
  Editor" (autocomplete, underlined problems, status-bar counts, bracket
  colours, folding, minimap, VS Code base), faithful decompiler, auto attach,
  multi-instance, auto-execute folder, streamer mode.
- Xeno (free, keyless): <https://www.xeno.now/> and <https://www.xeno.services/>
  - script tabs, Execute/Clear/Kill/Save/Open/Attach above the editor, script
  hub with community scripts, multi-instance, custom themes, saved scripts.
- ExecutorLib directory (updated 2026-12-18):
  <https://executor-library.com/executors> - compact dark UIs, tabs and saved
  scripts are now the baseline for every working Windows executor.

## Comparison with Caesium

| Feature | Wave | Potassium | Xeno | Caesium 0.87.0 |
|---|---|---|---|---|
| Price / key | paid weekly | paid lifetime | free, keyless | free, no key |
| Tabs + workspace rail | yes | yes | yes | yes |
| Autocomplete + lint | editor side | yes | yes | yes (members, snippets, problems) |
| Script hub | - | - | yes | yes (RoScripts + ScriptBlox) |
| Multi-instance | yes | yes | yes | single target (listed in limitations) |
| AI helper | yes | - | - | no (not planned) |
| Decompiler | yes | yes | - | no (executor foundation, not a dumper) |
| Rail search ergonomics | basic filter | basic filter | basic filter | ranked filter, shown/total, clear button, Esc, Enter opens top match |

## Gap chosen for this round

Every compared tool hides its editor behind a full workspace, so the script
list must stay usable with one hand. Caesium 0.86.0 added the ranked filter and
the `shown/total` header, but a typed filter still had no visible way out (no
clear control, Esc did nothing) and Enter did nothing. This round wires the
empty state to name the query (`no scripts match · zzz`, via
`script_filter_empty`), adds an `x` clear button inside the field, Esc clears
while the field is focused, and Enter opens the first visible script
(`script_first_match`).

Not taken this round: AI helper and decompiler (out of the honest executor
foundation scope), multi-instance attach (needs a second game session, cannot
be verified here).
