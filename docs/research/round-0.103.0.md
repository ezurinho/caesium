# Round 0.103.0 - Sandbox scheduler, Roblox datatypes and API completion

Date: 2026-12-22. Scope: three new features for the offline sandbox and the
editor. No live Roblox client was driven by this machine; everything here runs
in the sandbox and in the test suites.

## Sources checked

1. **Roblox task library** <https://create.roblox.com/docs/reference/engine/libraries/task>
   `task.spawn` runs a function or resumes a thread right away until it yields.
   `task.wait` yields the current thread and resumes it after the given time
   (one frame when no time is passed). `task.defer` runs a callback at the end
   of the current resumption cycle. `task.delay` runs a callback after a real
   delay. `task.cancel` stops a thread that is waiting or suspended.
2. **Roblox API dump** <https://github.com/MaximumADHD/Roblox-Client-Tracker/blob/roblox/API-Dump.json>
   The public `API-Dump.json` lists every class, its superclass, its tags
   (`Service`, `NotCreatable`, `NotBrowsable`, `Deprecated`, `Hidden`), its
   members (functions, properties, events, callbacks) with parameter and return
   types, and every enum with its items. `scripts/gen-api-data.py` keeps the
   public script data and writes `src/common/roblox_api_data.cpp` (978 classes,
   7,335 members, 682 enums, 38 chunks).
3. **Roblox datatypes** <https://create.roblox.com/docs/reference/engine/datatypes>
   Reference for `Vector3`, `Vector2`, `Color3`, `UDim`, `UDim2`, `CFrame`,
   `TweenInfo`, `NumberRange`, `NumberSequence`, `ColorSequence`, `Ray`,
   `Region3`, `Rect`, `Random`, `PhysicalProperties`, `Font`, `Axes`, `Faces`,
   `Vector3int16` and `Vector2int16`: constructors, properties, operators and
   methods.
4. **BrickColor table** <https://github.com/Roblox/creator-docs/blob/main/content/en-us/reference/engine/datatypes/BrickColor.yaml>
   The 208 BrickColor rows (number, name, RGB) come from this official table.
5. **Luau library and source** <https://luau.org/library> and
   <https://github.com/luau-lang/luau>
   Luau coroutines, `lua_resume` / `lua_yield` behaviour, `typeof` and the
   standard libraries the sandbox exposes.

## What changed

- **Scheduler.** `task.wait` yields the script thread with a marker
  lightuserdata and the delay. The engine resumes the thread after the real
  delay and passes the elapsed seconds. `task.spawn` runs right away until the
  first yield, `task.defer` runs at the end of the cycle, `task.delay` waits
  real time and `task.cancel` removes a waiting thread. The engine ticks the
  sandbox while the pipe is idle, so a script that waits at top level returns
  its `Result` with a `pending` count and keeps running. `Drain` (`11`) waits
  for the queue; `caesium-sandbox.exe --wait <seconds>` sends it. Errors in
  spawned threads go to the console. `hookfunction` hooks are keyed by the
  main thread so they survive per-chunk coroutines.
- **Datatypes and instances.** The datatypes are plain Lua tables with
  metatables and real math. `typeof` returns the Roblox type name for them and
  for instances. `Enum` items come from the API dump in dump order; `Value` is
  the 1-based position in that list, not Roblox's real numeric value.
  `Instance.new(className, parent)` takes a parent, `Clone` copies data and
  children, `IsA` knows the common superclasses, and common classes get default
  properties.
- **Completion.** `common/complete` reads the generated API table for services,
  creatable classes, enum names and items, and class members with inheritance.
  `parse_line` handles dotted receivers and quoted call contexts; `type_hints`
  reads local variable types from the open document; `filter_query` keeps the
  curated entries first; `apply` and `close_call_string` write the insert text
  and close `GetService("...")` / `Instance.new("...")` calls. The editor opens
  the list on `.`, `:`, `"` or `'` when there is something to suggest.

## Limits

- The sandbox has no engine behind it: no physics, no replication, no real
  game data. Instances are local tables.
- `Enum` numeric values are synthetic (dump order), not Roblox's real values.
- Timers use the real clock; a long `task.wait` holds the thread for that time.
- Completion data is a snapshot of the API dump at build time. Regenerate it
  with `python scripts/gen-api-data.py API-Dump.json src/common/roblox_api_data.cpp`
  when the Roblox API changes.
