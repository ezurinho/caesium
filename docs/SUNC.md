# sUNC coverage (honest status)

Reference: <https://docs.sunc.io> (the 81 sUNC functions) and the official sUNC test
script in the sUNC test place, which reports to `r.sunc.io`.

**Not run in-game here.** The official test must run inside a real Roblox session
with the executor attached. That cannot be done headless on the build machine, so
this file lists what the environment actually exposes and the rest is for a real
session. Do not read this page as "sUNC passed".

The Environment panel (sidebar `env`) probes the live global table of the attached
core and shows each name as `ok` or `missing`. The list below is the same probe
set.

## Present (probed in the global table)

- HTTP: `game:HttpGet`, `game:HttpGetAsync`, `game.HttpGet`, `HttpGet`, `request`,
  `http_request`, `http_get`, `syn.request`
- Environment: `getgenv`, `getrenv`, `getgc`, `getreg`, `identifyexecutor`,
  `getidentity`, `setidentity`, `getthreadidentity`, `setthreadidentity`
- Functions: `loadstring`, `hookfunction`, `hookmetamethod`, `restorefunction`,
  `clonefunction`, `checkcaller`, `isexecutorclosure`, `newcclosure`, `getfunctionhash`,
  `isrenderobj`, `isscriptable`, `setscriptable`, `filtergc`
- Tables and instances: `getinstances`, `getnilinstances`, `gethui`, `cloneref`,
  `compareinstances`, `getcallingscript`, `getrawmetatable`, `setrawmetatable`,
  `getnamecallmethod`, `isreadonly`, `setreadonly`
- Scripts and scripts info: `getscripts`, `getloadedmodules`, `getrunningscripts`,
  `getscriptbytecode`, `getscriptclosure`, `getscriptfromthread`, `getscripthash`,
  `decompile`, `getsenv`, `getcallbackvalue`, `setcallback`
- Signals and input: `getconnections`, `firesignal`, `replicatesignal`,
  `firetouchinterest`, `fireclickdetector`, `fireproximityprompt`
- Files and clipboard: `writefile`, `appendfile`, `readfile`, `isfile`, `isfolder`,
  `listfiles`, `makefolder`, `delfile`, `delfolder`, `loadfile`, `dofile`,
  `getcustomasset`, `setclipboard`, `toclipboard`
- Hooks and properties: `sethiddenproperty`, `gethiddenproperty`, `getrenderproperty`,
  `setrenderproperty`, `getmessagehandler`, `setmessagehandler`
- Misc: `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`,
  `Drawing`, `WebSocket`, `base64encode`, `base64decode`, `lz4compress`,
  `lz4decompress`, `compilebytecode`, `loadbytecode`, `sha384`, `gcFunctions`,
  `gcTables`, `cleardrawcache`
- Task and console: `task.wait`, `task.spawn`, `task.defer`, `task.delay`, `wait`,
  `spawn`, `delay`, `print`, `warn`, `tick`, `rconsoleprint`, `rconsoleclear`,
  `rconsoleinfo`, `rconsolewarn`, `rconsoleerr`, `consoleprint`, `rconsolecreate`,
  `rconsoleshow`, `rconsolehide`, `rconsoledestroy`, `rconsolename`, `rconsoleinput`
- POST: `HttpPost`, `HttpPostAsync`, `game:HttpPost`, `game:HttpPostAsync`,
  `request{Method="POST"}` (real WinHTTP POST with `Content-Type`, retries on
  5xx/429/network, same caps as GET)
- Debug table: `debug.getconstant(s)`, `debug.getproto(s)`, `debug.getstack`,
  `debug.getupvalue(s)`, `debug.setconstant`, `debug.setstack`, `debug.setupvalue`
- Closures: `iscclosure`, `islclosure`, `isexecutorclosure`, `getfunctionhash`

## Behaviour notes for the new names

- `rconsolecreate`, `rconsoleshow`, `rconsolehide`, `rconsolename`,
  `rconsoledestroy` only track console state and never open a window: the
  sandbox console shares the workspace output. `rconsoleinput` returns `""`
  because there is no interactive console input in the sandbox; a script that
  waits for typed text must run in the real executor console.
- `HttpPost(url, body, headers)` is real WinHTTP; a table header map becomes
  `Key: Value` lines, and `Content-Type: text/plain; charset=utf-8` is added
  when the caller did not pass one. `game:HttpPost` and `HttpPostAsync` are the
  same function. `HttpPost` honours identity 7 (same rule as `HttpGet`).
- `game.PlaceId`, `game.GameId` and `Players.LocalPlayer` are seeded from the
  live player when the engine calls `apply_player_context()` with values read
  through the live offsets (`src/common/player_memory.hpp`). In the plain sandbox
  they keep the offline defaults (`PlaceId 0`, `JobId "caesium-sandbox"`).
- **0.51.0:** `debug.getstack(level, index)` and `debug.setstack(level, index, value)` are real (line at index 0, then arguments, locals and temporaries read from the Luau call frame); `getscriptfromthread(thread)` maps a coroutine back to the script whose closure it runs. `getnamecallmethod()` still returns nil because the sandbox has no userdata `__namecall` path.
- **Player mode has no script context in this build.** The core reads the
  DataModel (PlaceId, GameId, LocalPlayer) with the live offsets, but it does
  not call Roblox's Lua VM, so scripts still run in the sandbox only and the
  diagnostics say `sUNC: player mode has no script context in this build`.
  That is the gap between this map and a real sUNC result. Since 0.125.0 the
  core also arms hash hooks on `luau_load`, `lua_resume` and `luaD_throw` and
  logs every `luau_load` chunk name and size; the captured state is not used
  to run scripts yet.

## sUNC report entry (0.42.0)

From the workspace console (or any script):

    local report, summary = __caesium_sunc_report()
    print(summary)

- Writes the per-name report to `%APPDATA%\Caesium\sunc_report.txt`.
- `report` lists `[pass] name` or `[missing] name` for all 81 documented names;
  `summary` is `sUNC: N of 81 documented names callable in the sandbox; official
  test must run in Roblox (r.sunc.io)`.
- The diagnostics JSON (`Diagnose` message) carries the same result as
  `runtime.sunc = { pass, total, missing, line }`, so the UI can show it without
  running a script.
- **What `pass` means:** the documented name exists in the live global table and
  is callable (function or table) in the sandbox. It is a presence/callability
  probe, not a pass of the official test. Several instance/signal helpers
  (`firetouchinterest`, `fireclickdetector`, `fireproximityprompt`,
  `getcallingscript`, `getscriptbytecode`, `getscriptclosure`,
  `getscriptfromthread`, `getrunningscripts`, `getscripts`, `getloadedmodules`,
  `getcallbackvalue`, `setcallback`, `replicatesignal`, `firesignal`,
  `getconnections`, `sethiddenproperty`, `gethiddenproperty`, `setfpscap`,
  `getfpscap`, `queue_on_teleport`, `getqueuedscripts` and the
  `Drawing`/`WebSocket` stubs) work on sandbox objects and return empty
  or stub values, because the sandbox has no Roblox DataModel behind them.
- Official test: run `loadstring(game:HttpGet("https://script.sunc.io/"))()` in
  the sUNC test place with the executor attached; it reports to `r.sunc.io`.
  That run is the only thing that counts as "sUNC passed" and it has not been
  done on this machine.

## Known gaps (probed as missing)

- `require` is the Luau module loader, not an executor hook
- Real Roblox script context in Player mode (see above): no Lua VM inside the
  game process yet

## Behaviour notes

- Scripts run at identity 7 (executor level) so `HttpGet` and `request` work without
  calling `setidentity(7)`.
- HTTP is real WinHTTP; the workspace file API resolves every path under
  `%APPDATA%\Caesium\workspace` and rejects absolute paths, drive letters and `..`.
- The core runs the Luau layer in-process when attached to the workspace sandbox; it
  is not a kernel-level or Hypervisor-level bypass and no claim is made that the
  client cannot see loaded modules.

## Reference list and the panel line (0.33.0)

`src/common/sunc.cpp` holds the 81 names published on docs.sunc.io (Closures,
Debug, Drawing, Encoding, Environment, Filtergc, Filesystem, Http, Instances,
Metatable, Miscellaneous, Reflection, Scripts, Signals, WebSocket; the Http
entry is `game:HttpGet`). The Environment panel counts how many of those names
are in the probed `api` list from the live global table and shows:

    sUNC: N of 81 documented names present · official test must run in Roblox (r.sunc.io); not run here

That number is a name check on the attached core, not a pass of the official
sUNC test. Since 0.42.0 the probe includes `debug.*`, `iscclosure`, `islclosure`,
`HttpPost` and the `rconsole*` family, so the sandbox count is 81 of 81 names
callable (see `runtime.sunc` in diagnostics and `__caesium_sunc_report()`).
The official test script must still run inside a real Roblox session with the
script context wired, which is not implemented in this build.
