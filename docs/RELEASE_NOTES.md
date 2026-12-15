# CAESIUM 0.2.0

The interface pass. Same sandbox, injector and updater underneath.

- Tabbed editor with per-tab undo, Luau syntax colours and error markers on the reported line.
- Four themes (Caesium, Carbon, Midnight, Daylight) that recolor the workspace and the editor.
- Filterable console with timestamps, warn/error counts and follow-scroll.
- Top bar rebuilt around a process picker, Attach/Sandbox, a session pill that detaches on click, the update chip and the theme picker.
- Draggable console splitter, sidebar session card, copy output.
- Tabs, active tab, theme, console height and follow setting persist in `%APPDATA%\Caesium`.
- Pipe reads are peek-then-read under a shared handle lock, so Run no longer stalls the workspace behind a pending read.
- `caesium-sandbox.exe` still runs the same core from a terminal, with `--diagnose`.

Player execution inside Roblox is not implemented in this build; the bridge resolves and reports signatures only. Read `docs/limitations.md`.
