# Limitations

Caesium 0.132.0 is a foundation. The limits below are deliberate and visible in the code; none of them is hidden behind a fake success.

## Workspace pipe

The core listens on `\\.\pipe\caesium-workspace-<pid>`. The DACL gives the current user and ALL APPLICATION PACKAGES only the rights to read and write data, read and write attributes and synchronize; no client gets `FILE_CREATE_PIPE_INSTANCE`, so a client cannot create another pipe instance with the same name. The host writes a random 32-byte token to `%APPDATA%\Caesium\session-<pid>.token` before it loads or injects the core. The core reads the token at start and requires it in the first frame (`Auth`, message type 12); a client with the wrong token or no token gets an error and is disconnected, and the core keeps accepting new clients. The token file stays while the core runs (so the workspace can reconnect) and is removed on shutdown; stale files for dead processes are removed on start.

The token file lives in the user's profile folder, so AppContainer clients can open the pipe but cannot read the token. A full-trust process running as the same user can still read the token file and connect; the token does not stop a process that already has the user's rights.

## Player execution is not implemented

`PlayerBridge::execute` resolves every signature in `caesium-signatures.json`, checks the required ones and returns a clear error instead of running anything. Calling Roblox's script context requires a signature set for the current client build and a call into its VM; that work is not in this version. The workspace still injects, connects and reports diagnostics, so the transport and the UI are ready for that step.

0.125.0 adds the first step of the exec path (`src/core/vm_hook.{hpp,cpp}`): in Player mode the core scans `RobloxPlayerBeta.dll` for `luau_load`, `lua_resume` and `luaD_throw` by byte pattern and hash (no hardcoded RVA), checks the hash at the hit, installs an inline detour with a trampoline and logs every `luau_load` chunk name and script size to the core log. The hooks disarm when the engine stops. The fingerprints come from public executor sources and the Luau 0.750 source build; when the live client differs the scanner reports the target as `pattern not found` instead of guessing, and the diagnostics JSON carries `vm_hooks` with each target and the call counts. Nothing runs inside Roblox yet: the sandboxed `lua_State`, the `caesium_exec` export and the `Exec` message are the next step, and they still need a live client to verify.

## Roblox API lints

The linter checks scripts against the bundled Roblox API dump snapshot (978
classes, 7,335 public members, 682 enums, 576 deprecated members, 443 hidden
non-deprecated members, 543 read-only members and 171 deprecated enum items;
73 members that are both hidden and deprecated sit in the deprecated section).
It flags an unknown member on a known class, an unknown enum or enum item, a
method called with `.` instead of `:`, an event or property called with `:`, a
bad property name in `GetPropertyChangedSignal`, a deprecated member, a
deprecated enum item (`Enum.Technology.Legacy`,
`Enum.Technology:FromName("Unified")`), and a write to a read-only property
(`part.ClassName = "Part"`, `part.Mass = 10`, `workspace.Terrain = nil`).
Receivers are resolved from syntax only: `game`, `workspace`,
`Instance.new("X")`, `game:GetService("X")`, `FindFirstChildOfClass("X")`,
typed locals and parameters, `:Clone()` and property or method return types.
An untyped parameter or a table field is never flagged, and there is no type
checker. Reads are only flagged when the name is a near miss for a real
member, because `inst.Foo` may be a child; `:` calls and property writes are
strict. A lower-bound class (a type annotation or a `FindFirstChild` result)
accepts a member declared by any subclass. Hidden members such as
`BasePart.Position` and `TextLabel.Font` are kept valid, and `NotScriptable`
members are dropped. A read-only write and a deprecated enum item have no
quick fix, because the dump gives no replacement. The snapshot is fixed at
build time; a newer Roblox release needs a regenerated
`src/common/roblox_api_data.cpp` (see `docs/BUILD.md`).

API hover (`api_hover_text` in `src/common/lint.cpp`) shows a tooltip for a
Roblox API member, enum, enum item or class name in the editor. It uses the
same syntax-only receiver resolution as the lints, so a receiver the linter
cannot resolve shows no tooltip. Member names must match exactly: a lowercase
read like `part.anchored` shows nothing, although the linter accepts it. The
dump has no descriptions, so the tooltip shows the kind, owner, type or
signature and the read-only and deprecated notes only.

## Instance explorer

The explorer reads the live DataModel tree through the same offsets table and
memory reader as the player data: services and their children up to 3 levels
and 400 rows, with class, name and a Lua path. It reads the modern instance
layout (name container, class descriptor, 16-byte child entries) and keeps the
old layout for offset tables without those fields. The layout comes from
public external-explorer sources and is tested against a fake memory image,
not against a live Roblox client on this machine. In the sandbox the explorer
answers "the explorer needs a live Roblox session". It reads names and classes
only: properties are not read yet.

## Signatures ship empty

The release includes `caesium-signatures.json` with an empty `symbols` array. Add entries in this shape:

```json
{
  "schema": 1,
  "module": "RobloxPlayerBeta.dll",
  "symbols": [
    {
      "name": "script_context",
      "pattern": "48 8B ?? ?? ?? ?? ?? 48 85 C0",
      "deref": [3, 0],
      "required": true
    }
  ]
}
```

`pattern` uses IDA syntax with `?` / `??` wildcards. `deref` is a list of byte offsets applied in order; each read is a guarded `ReadProcessMemory`, so a wrong chain reports an error instead of crashing. Keep the file next to `caesium-core.dll`.

The same file can override the VM hook fingerprints with a `vm_hooks` array: `{"vm_hooks": [{"name": "luau_load", "pattern": "48 89 5C 24 ? ..."}]}`. Names are `luau_load`, `lua_resume` and `luaD_throw`; when the array is missing or empty the built-in fingerprints are used.

## Sandbox, not Roblox

The sandbox has its own `game`, `workspace`, `Players`, `Instance` and camera stub. `Instance.new` takes an optional parent, tracks `Parent`, children, `GetFullName` and `IsA`, copies data and children in `Clone`, and fills common defaults (`Part.Size`, `Humanoid.Health`, `Camera.FieldOfView`, GUI fields). It is local data with no engine behind it: no physics, no replication, no real properties. Scripts that need real game data will see the stub and should be treated as unsupported there. The sandbox is for editing, syntax checks, `print`/`warn`, task scheduling, `loadstring`, the workspace file API and HTTP with identity 7+.

`task.wait` yields the script thread and the engine wakes it after the real delay. `task.spawn` runs right away until its first yield, `task.defer` runs at the end of the cycle, `task.delay` waits real time and `task.cancel` stops a waiting thread. A script that waits at top level returns its `Result` with a `pending` count and keeps running while the pipe is idle; `Drain` waits for the queue (the CLI `--wait` flag). Timers use the real clock, so a long `task.wait` holds the thread for that time.

The datatypes (`Vector3`, `Vector2`, `Color3`, `UDim`, `UDim2`, `Enum`, `BrickColor`, `CFrame`, `TweenInfo`, `NumberRange`, `NumberSequence`, `ColorSequence`, `Ray`, `Region3`, `Rect`, `Random`, `PhysicalProperties`, `Font`, `Axes`, `Faces`, `Vector3int16`, `Vector2int16`) are plain Lua tables with metatables and real math. `Enum` item names come from the API dump in dump order; `Value` is the 1-based position in that list, not Roblox's real numeric value. `BrickColor` rows come from the Roblox creator docs table.

The file API resolves every path under `%APPDATA%\Caesium\workspace` and refuses absolute paths, drive letters and `..` segments. Each read or write is capped at 16 MiB. `request` sends GET only; other methods return `Success = false` instead of being downgraded, and custom headers are not forwarded. `loadfile` compiles a workspace file into a chunk, `dofile` compiles and runs it; neither can reach files outside the workspace folder.

`caesium-sandbox.exe` runs the same core without the UI, which makes it the honest way to check a script from a terminal or CI.

## Anti-cheat

Caesium tries `LoadLibraryW` on normal targets and skips that remote thread on `RobloxPlayerBeta.exe` / `RobloxPlayer.exe`: Hyperion hooks `NtCreateThread`/`NtCreateThreadEx` and kills the thread with `0xC000071C` (`STATUS_INVALID_THREAD`) before any code runs. On a protected client it goes straight to manual mapping plus a hijacked game thread: the mapped core, its CRT dependencies and its DllMain run on a thread whose suspended RIP is inside the main executable only (not ntdll, kernel32 or the Hyperion/Byfron modules), with the image's `.pdata` registered for SEH. The hijack polls every 10 ms for the first 500 ms and every 40 ms after that, for 15 s by default (`CAESIUM_HIJACK_WAIT_MS`, clamped to 1-60 s); most client threads sit in ntdll waits, so a timeout during a long loading screen is still possible. It still does not strip handles, load a driver, hide modules, defeat memory scans or evade integrity checks. This path is verified against simulated targets only (a worker that delays 6 s before bursting in the main image, and one that alternates bursts and sleeps); no live Roblox client was driven by the test machine, and TaskScheduler/Luau execution inside a live client is unproven. A network-stack module that is not already loaded in the target is never manual-mapped: its import gets a fail-closed stub, so an HTTP call fails at runtime while the target stays alive, and WinHTTP functions are resolved at first use (0.94.0) rather than statically imported.

0.26.0 adds the new desktop app: the target list refreshes every 2 s, `roblox_kind` classifies the player, the Store shell and non-client names, and the player command line tells the home screen (no arguments) from a joined experience (`-j`, `-t`, `--play`, `roblox://`). Attach refuses the home screen with a clear message instead of injecting into a process with no game loaded. The injection path has since added the manual-map and thread-hijack fallback described under Anti-cheat above.

0.25.0 makes the detection path honest rather than quiet: the process finder matches `RobloxPlayerBeta.exe` and `RobloxPlayer.exe`, keeps a player it cannot read in the list as `access denied` (with the `OpenProcess` reason, usually a client running elevated or protected), and asks for an administrator run instead of showing an empty picker. `docs/VERSUS-POTASSIUM.md` lists the remaining gaps against a kernel-level executor.

## Updates

The updater trusts GitHub over TLS and the published `SHA256SUMS.txt`. It downloads `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe` and `caesium-signatures.json` when the release lists them, checks every SHA-256 (and the GitHub asset digest when the API sends one) before staging, and re-hashes every staged file before install. The installer waits for the app to exit, backs up the old files, copies the new ones, checks every installed file with `certutil`, and starts the new build. If a copy or check fails, or the new build does not write its start marker within 20 seconds, the old files come back and the old build starts. The exe and DLL are unsigned, so SmartScreen may warn on first run. The installer script is written to the temp folder with the app pid in its name; a local user with write access to that folder could still race it.

## Platforms

Windows 10/11 x64 only. No Linux, no macOS, no ARM build.

## Repo agent

The repo agent (`src/agent.hpp`, `src/agent.cpp`) has no LLM and no network
calls. Its observation is the light static checks listed in the README; it does
not build the project or run the CTest suites inside a cycle, and the CI line
only says that the workflow files exist (the last run is `unknown` because the
agent does not call `gh`). The English check is a short Spanish word and
punctuation heuristic, not a translator: it catches common leftovers and can
miss unusual text. The agent fixes only safe, idempotent things (version
strings, render count, round docs index, broken doc links that have a unique
basename match, broken doc anchors whose heading matches ignoring case, broken
repo paths in backticks whose basename matches one file in the repo, missing
CLI flag lines in the README, stale blocks, fresh memory) and reports every
other failing check as an error without guessing. Anchors are matched against
GitHub-style heading slugs (lowercase, spaces to `-`, punctuation dropped,
`-1` suffixes for repeated headings); an anchor with no matching heading stays
broken and is reported as `cannot resolve`. `doc_paths` only scans `README.md`
and `docs/*.md`, skips the historical `docs/research/*.md` notes and skips
shorthand tokens with `/.`, wildcards, backslashes, colons or parentheses, so
it is a targeted check, not a general link checker. A `(kind, context)` pair
that fails twice is blocked; the cooldown starts at six hours
(`kDefaultCooldownSeconds`, change it with `--agent-cooldown`) and doubles for
each extra failure up to 48 hours. After the cooldown the action comes back
once as an explore candidate with a smaller factor (0.6, 0.48, 0.384) and a
second failure blocks it again. A success clears the block and resets the
failure streak; the learned rate also drops with a failure streak (0.92 after
one failure, 0.84 after two or more), and every fifth cycle the agent tries a
close second action when the top one is proven, to learn about it. The recent
kind rate and the recent context rate weigh each history row by
`0.5^(age / 3 days)`, so an old outcome fades instead of counting forever. A
blocked action whose check passes is cleared by `clear_stale_blocks`. History
keeps the newest 200 rows, and memory keeps the cycle count and the last
observation with its slowest check. The sidebar row and panel need a repo
checkout near the
executable (for example `build\bin\Release` inside the repo); the installed app
without a checkout shows `agent: no repo checkout`.
