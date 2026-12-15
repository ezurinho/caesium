# CAESIUM 0.4.0

The sandbox API moves closer to what executor scripts call. Player-side execution is still not in this build.

## Sandbox API

- Executor helpers: `cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `gethui`, `getcallingscript`, `isreadonly`, `setreadonly`, `queue_on_teleport`, `getqueuedscripts`, `setfpscap`, `getfpscap`, `firetouchinterest`.
- Instance signals: `Changed`, `GetPropertyChangedSignal`, `ChildAdded`, `ChildRemoved`, `AncestryChanged`, `Destroying`; `Connect`, `Once`, `Disconnect`; `Instance.new("BindableEvent").Event`.
- Attributes: `GetAttribute` / `SetAttribute`.

## Docs

- New `docs/BUILD.md`: requirements, configure and build, tests, runner, release binaries, troubleshooting.
- README quickstart.
