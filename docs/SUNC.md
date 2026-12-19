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
  `rconsoleinfo`, `rconsolewarn`, `rconsoleerr`, `consoleprint`

## Known gaps (probed as missing)

- `game:HttpPost`, `HttpPost`
- `rconsolecreate`, `rconsoleshow`, `rconsolehide`, `rconsoledestroy`, `rconsolename`,
  `rconsoleinput`
- `require` is the Luau module loader, not an executor hook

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
sUNC test. The official test script must run inside a real Roblox session, so
it was not run on the build machine. Names the probe does not include yet
(`debug.*`, `iscclosure`, `islclosure`, `HttpPost`, the `rconsole*` family)
count as missing until the core implements them.
