# Limitations

Caesium 0.9.0 is a foundation. The limits below are deliberate and visible in the code; none of them is hidden behind a fake success.

## Player execution is not implemented

`PlayerBridge::execute` resolves every signature in `caesium-signatures.json`, checks the required ones and returns a clear error instead of running anything. Calling Roblox's script context requires a signature set for the current client build and a call into its VM; that work is not in this version. The workspace still injects, connects and reports diagnostics, so the transport and the UI are ready for that step.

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

## Sandbox, not Roblox

The sandbox has its own `game`, `workspace`, `Players`, `Instance` and camera stub. `Instance.new` tracks `Parent`, children, `GetFullName` and `IsA`, but it is local data with no engine behind it: no physics, no replication, no real properties. Scripts that need real game data will see the stub and should be treated as unsupported there. The sandbox is for editing, syntax checks, `print`/`warn`, task scheduling, `loadstring`, the workspace file API and HTTP with identity 7+.

The file API resolves every path under `%APPDATA%\Caesium\workspace` and refuses absolute paths, drive letters and `..` segments. Each read or write is capped at 16 MiB. `request` sends GET only; other methods return `Success = false` instead of being downgraded, and custom headers are not forwarded. `loadfile` compiles a workspace file into a chunk, `dofile` compiles and runs it; neither can reach files outside the workspace folder.

`caesium-sandbox.exe` runs the same core without the UI, which makes it the honest way to check a script from a terminal or CI.

## Anti-cheat

Caesium uses the standard `LoadLibraryW` injection (`OpenProcess`, `VirtualAllocEx`, `CreateRemoteThread`) and a named pipe for its protocol. It does not strip handles, load a driver, hide modules or evade detection. On a protected client (Roblox Hyperion walks the loaded module list, checks thread start addresses and watches process handles) the injection can be blocked or the process can be terminated. There is no bypass in this build.

0.26.0 adds the new desktop app: the target list refreshes every 2 s, `roblox_kind` classifies the player, the Store shell and non-client names, and the player command line tells the home screen (no arguments) from a joined experience (`-j`, `-t`, `--play`, `roblox://`). Attach refuses the home screen with a clear message instead of injecting into a process with no game loaded. The injection itself is still the standard LoadLibraryW call.

0.25.0 makes the detection path honest rather than quiet: the process finder matches `RobloxPlayerBeta.exe` and `RobloxPlayer.exe`, keeps a player it cannot read in the list as `access denied` (with the `OpenProcess` reason, usually a client running elevated or protected), and asks for an administrator run instead of showing an empty picker. `docs/VERSUS-POTASSIUM.md` lists the remaining gaps against a kernel-level executor.

## Updates

The updater trusts GitHub over TLS and the published `SHA256SUMS.txt`. The exe is unsigned, so SmartScreen may warn on first run. The installer waits two seconds and then polls the current PID; if the app is killed by something else in that window, the copy still runs and the relaunch still happens.

## Platforms

Windows 10/11 x64 only. No Linux, no macOS, no ARM build.
