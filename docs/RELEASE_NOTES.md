# CAESIUM 0.3.0

The editor and sandbox gain the executor surface scripts actually call. Player-side execution is still not in this build.

## Workspace

- Command palette on Ctrl+P: actions (run, save, attach, disconnect, find, clear console, copy output, whitespace glyphs), jump to any tab, and every script under `%APPDATA%\Caesium\workspace`; filter by typing, arrows move, Enter activates.
- Find bar on Ctrl+F: Enter/F3 next, Shift+F3 previous, Aa case toggle, Esc closes; reports the line it landed on.
- Right-click menu in the editor: cut, copy, paste, select all, undo, redo, find, run, whitespace glyphs.
- Drop `.lua`/`.luau`/text files on the window to open them as tabs.
- Tab strip and status bar hints updated for the new shortcuts.

## Sandbox API

- File API scoped to `%APPDATA%\Caesium\workspace`: `writefile`, `appendfile`, `readfile`, `isfile`, `isfolder`, `listfiles`, `makefolder`, `delfile`, `delfolder`, `loadfile`, `dofile`. Absolute paths, drive letters, `..` segments and trailing-dot/space tricks are refused; `listfiles(".")` and `listfiles("dir")` return UNC-style prefixed entries; `loadfile` returns `nil, err` on a compile error; `dofile` runs a new chunk and surfaces errors with the file name; 16 MiB per-file cap.
- `request({Url, Method, Headers, Body})` — GET is wired through the existing HTTP client; any other method returns `Success = false, StatusCode = 0` with a message instead of silently downgrading to GET. Requires identity 7 like `HttpGet`.
- `setclipboard` / `toclipboard`, `checkcaller`, `islclosure` / `iscclosure`, `newcclosure`, `tick`.
- `rconsoleprint`, `rconsoleinfo`, `rconsolewarn`, `rconsoleerr`, `rconsoleclear` (aliases `consoleprint`, `consoleclear`) route into the workspace console at their own levels; `rconsoleclear` clears the console.
- `scripts/files.lua` walks the file API, `loadfile`/`dofile`, the console levels and `request`; the core end-to-end test asserts the file API, path-escape guards, `rconsole*`, the `request` gates and the `HttpGet` gate.

## Notes

- `request` does not send custom headers or a body yet, and POST/PUT/PATCH/DELETE are not supported. `HttpGet` remains the only way to fetch with headers.
- `delfolder` is non-recursive by contract.
- Player execution inside Roblox is not implemented; the bridge resolves and reports signatures only. Read `docs/limitations.md`.
