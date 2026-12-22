# Caesium vs Potassium

Snapshot at Caesium 0.26.0 (checked 2026-12-17). The current feature list
lives in `docs/FEATURES.md` and `CHANGELOG.md`.

A factual comparison of Caesium 0.26.0 with Potassium, the executor most often
named as the reference for "complete sUNC". Figures for Potassium come from
public listings checked on 2026-12-17; they are not measured here. Where a
number is unknown it is written as unknown.

## Side by side

| | Caesium 0.26.0 | Potassium 2.7.x |
|---|---|---|
| Price | free, source on GitHub | $22.99 lifetime |
| Platform | Windows 10/11 x64 | Windows |
| Runs scripts inside Roblox | no: `PlayerBridge::execute` returns "not implemented"; the sandbox is an in-process Luau 0.750 VM | yes, internal executor |
| Injection method | `OpenProcess` + `VirtualAllocEx` + `CreateRemoteThread(LoadLibraryW)` | kernel-level injection (per listing notes) |
| Detection history | not an in-game executor, so nothing to detect in the client; the injector is standard user-mode and visible to Hyperion | listed as detected in past banwaves (last banwave shown as June 1) |
| sUNC | 65 sUNC names are present in the sandbox and a probe reports 0 missing (after 0.24.0); three still return nil: `getnamecallmethod`, `debug.getstack`, `getscriptfromthread` | 100% sUNC (86/86 functions), UNC 99% |
| Function count in environment | subset: Luau standard library, `task.*`, `game`/`workspace`/`Players` stub, `Instance` signals, 97 registered helpers | 241 functions measured by the RoScripts sandbox |
| Decompiler | own Luau bytecode decompiler: `if`/`else`/`end`, `while`, numeric and generic `for` headers; still loses plain assignments inside branches and table constructors | built in; changelog mentions goto lowering and aliases |
| Multi-instance | no | yes |
| Update cadence | GitHub release per change; in-app update panel checks the release feed with a six-hour cache | weekly routine updates; listing shows about 1d 1h typical lag after a Roblox update (30-day uptime shown as ~90%) |
| In-app workspace | editor, console, palette, find in tabs, formatter, lint, presets, run queue, history, encodings, stats, profiles, themes (now Simple/Advanced) | editor with autocomplete, diagnostics, folding, minimap, themes |

## Sources

- Potassium profile, status, price, sUNC, version 2.7.3, last updated 16 Dec 2026: https://roscripts.io/executors/potassium
- Features, kernel-level note, 100% sUNC / 99% UNC, detected history: https://zekehub.com/executors/potassium and https://scriptblox.com/executor/potassium
- Official feature list (weekly updates, multi-instance, decompiler, editor): https://www.potassium.pro/
- sUNC 86/86 function breakdown: https://roblox-executors.com/executors/potassium
- Update lag and uptime: https://robloxexecutors.com/potassium
- sUNC function list: https://docs.sunc.io/

## Gaps, in the order Caesium should attack them

1. **Player execution.** `PlayerBridge::execute` stops at "signatures resolved, calling
   the script context is not implemented" and `caesium-signatures.json` ships with an
   empty `symbols` array. This is the one gap that separates a workspace from an
   executor. Next step: a signature set for the current `RobloxPlayerBeta.dll` and a
   guarded call path, tested against the real module in CI.
2. **Decompiler completeness.** Assignments to locals inside branches print as
   register expressions, and table constructors break into `{}["a"] = 1` plus an empty
   return. Both have known inputs from the Luau bytecode format and can be covered by
   new blocks in `tests/test_core_e2e.cpp`.
3. **sUNC stubs.** `getnamecallmethod`, `debug.getstack` and `getscriptfromthread`
   return nil. `getnamecallmethod` needs the namecall hook path; `debug.getstack`
   needs a stack walk over the sandbox thread. Each is one function with a probe in
   `tests/test_core_e2e.cpp`.
4. **Multi-instance.** Launching a second client and choosing which one a script goes
   to needs a process picker that keeps several handles; the injector already lists
   processes, so this is mostly UI plus per-pid pipe routing.
5. **Update cadence.** Roblox ships a new client about once a week. Caesium updates
   when the repo is pushed; a signature file that is refreshed faster (or a documented
   dump script) would narrow the lag shown for Potassium, which is about one day.
6. **Injection method.** Potassium uses kernel-level injection. Caesium will not add a
   driver; the honest ceiling of the current user-mode loader is that protected
   clients can block or flag it. `docs/limitations.md` keeps that written down.
