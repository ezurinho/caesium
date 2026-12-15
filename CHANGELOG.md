# Changelog

## 0.4.0 — 2026-12-15

- Add the executor helper pack to the sandbox: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `gethui`, `getcallingscript`, `isreadonly`, `setreadonly`, `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`, `firetouchinterest`.
- Add instance signals: `Changed`, `GetPropertyChangedSignal`, `ChildAdded`, `ChildRemoved`, `AncestryChanged`, `Destroying`, `BindableEvent`, `GetAttribute` / `SetAttribute`.
- Add `docs/BUILD.md` with the full build, test and release steps, and a Quickstart section in the README.
- Core end-to-end test covers every new helper and signal.
