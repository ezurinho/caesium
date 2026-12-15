# Changelog

## Unreleased — 2026-12-15

- Add `caesium.exe --render <folder>`: draws the real workspace into `caesium-1920x1080.png` and `caesium-1366x768.png` with a hidden window (no ShowWindow call, off-screen render target), so docs and CI can check the UI without opening a window. Screenshots saved in `docs/renders/`.

## 0.5.0 — 2026-12-15

- Add a static lint before F5: bare `wait()`, `spawn()` and `delay()` calls warn in the console with the line and the `task.*` replacement, and lines longer than 120 characters warn too. Comments and strings are skipped and the script still runs. `tests/test_common.cpp` covers the scan.
- Add `--profile <name>` for a second window with its own settings and tabs under `%APPDATA%\Caesium\profiles\<name>`. The name is lower-cased, capped at 24 characters of letters, digits, `-` and `_`, and anything else falls back to the default folder.
- README, BUILD.md and release notes cover both.

## 0.4.0 — 2026-12-15

- Add the executor helper pack to the sandbox: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `gethui`, `getcallingscript`, `isreadonly`, `setreadonly`, `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`, `firetouchinterest`.
- Add instance signals: `Changed`, `GetPropertyChangedSignal`, `ChildAdded`, `ChildRemoved`, `AncestryChanged`, `Destroying`, `BindableEvent`, `GetAttribute` / `SetAttribute`.
- Add `docs/BUILD.md` with the full build, test and release steps, and a Quickstart section in the README.
- Core end-to-end test covers every new helper and signal.
