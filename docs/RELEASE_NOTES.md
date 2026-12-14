# CAESIUM 0.1.0

First public build of the workspace.

- Dark editor, live console, Run on F5, open and save Luau scripts.
- Real Luau 0.750 sandbox with `print`, `warn`, tasks, `loadstring`, identities, `HttpGet` and a small game/Instance stub.
- Injector that starts the core in a target process and speaks a framed pipe protocol.
- Player diagnostics: pattern scanning and guarded pointer chains from `caesium-signatures.json`.
- Updates window with installed/latest versions, six-hour cache, release notes, verified download and an installer that waits for exit.

Player execution inside Roblox is not implemented in this build; the bridge resolves and reports signatures only. Read `docs/limitations.md`.
