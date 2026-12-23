# Round 0.110.0 - Live instance explorer and modern instance layout

Date: 2026-12-23. Scope: the instance explorer modal existed as a preview with
12 demo rows and no data source, and the player memory reader used the old
instance layout (inline name buffer, 8-byte child pointers). This round wires
the explorer to the core and teaches the reader the modern layout.

## Sources checked

1. **Alsobe/roblox-external - `memory.cpp`**
   <https://github.com/Alsobe/roblox-external/blob/main/roblox%20external/memory.cpp>.
   `get_name()` reads `Instance + Name` as a pointer to the name container and
   reads the string there; `get_class_name()` reads
   `Instance + ClassDescriptor` -> `+ ClassName` -> string; `get_children()`
   reads `Instance + ChildrenStart` as a pointer to a container, then start at
   `container + 0` and end at `container + ChildrenEnd`, stepping 16 bytes per
   entry (shared_ptr: raw pointer first). The string helper reads the length
   at `+0x18` (capacity) to pick inline vs heap.
2. **BornPaster/roblox-external - `ext.py`**
   <https://github.com/BornPaster/roblox-external/blob/main/ext.py>.
   `read_string` reads the length at `+0x10` (MSVC `std::string::_Mysize`),
   uses the pointer at `+0` when the length is 16 or more and the inline bytes
   at `+0` otherwise. `get_instance_name` reads
   `Instance + NameContainer` then the string at `container + Name`.
   `get_children` reads `ChildrenStart` -> container, `container + ChildrenEnd`
   -> end, `container + 0` -> start, 16-byte steps.
3. **rbxoffsets live table for version-c1f9d027352b4852 (0.751.0.7511602)**
   <https://rbxoffsets.com/api/v1/windows/offsets/version-c1f9d027352b4852/json>.
   Instance fields: `Name` 0, `ClassName` 8, `ClassDescriptor` 24, `Parent` 96,
   `NameContainer` 104, `ChildrenStart` 112, `ChildrenEnd` 8, `Capabilities`
   120. DataModel `PlaceId` 424, `GameId` 416. Player `LocalPlayer` 280.
   Workspace `CurrentCamera` 1232. FakeDataModel `Pointer` 155243344,
   `RealDataModel` 504.
4. **Executor feature lists** (Ionize <https://ionize.cc/features>,
   LinusWare <https://linusware.org/features>, Wave
   <https://fpsware.com/products/wave-executor>) list a live instance explorer
   / game explorer as a standard feature, which is why it was the next gap.
5. **Thorioum - Hyperion memory whitelist**
   <https://www.thorioum.net/blog/robloxhyp1>. The guard hooks
   `NtAllocateVirtualMemory` / `ZwProtectVirtualMemory` and whitelists pages
   whose protection changes from inside the process; external
   `VirtualProtectEx` changes are not whitelisted. This is why the explorer
   reads memory with `ReadProcessMemory` only and never changes protection.

## What was wrong

- The explorer modal (`draw_explorer_modal`) showed 12 hard-coded demo rows.
  The refresh button only rewrote the status text and nothing asked the core
  for data. There was no palette entry or command to open it.
- `playermem::resolve` read instance names as a 64-byte inline buffer at
  `Instance + Name` and children as 8-byte pointers at `Instance +
  ChildrenStart` with the end at `Instance + ChildrenStart + ChildrenEnd`.
  The live build uses a name container pointer, a class descriptor and a
  children container with 16-byte shared_ptr entries, so the Players lookup
  and the local player name would fail on a live client.
- `select_player_fields` did not pick `Instance.NameContainer`,
  `Instance.ClassDescriptor` or `Instance.ClassName`.

## What changed

### Modern instance layout (`src/common/player_memory.hpp`)

- `BridgeOffsets` gains `name_container`, `class_descriptor`, `class_name`.
- `detail::read_string`: MSVC `std::string` (length at `+0x10`, pointer at
  `+0` when 16 or more chars, inline bytes otherwise), printable ASCII only,
  capped at 128 chars.
- `detail::read_instance_name`: modern layout reads
  `Instance + NameContainer` -> string at `container + Name`; old layout
  keeps the inline buffer at `Instance + Name`.
- `detail::read_class_name`: `Instance + ClassDescriptor` -> `+ ClassName` ->
  string.
- `detail::read_children`: modern layout reads `Instance + ChildrenStart` ->
  container, start at `+0`, end at `+ChildrenEnd`, 16-byte stride; old layout
  keeps the 8-byte array. The layout is picked from the offsets table
  (modern when all three new fields are present), so old tables keep working.
- `resolve` uses the new readers for the Players child and the local player
  name.
- `walk_tree(data_model, offsets, read, max_depth, max_nodes)`: collects the
  tree breadth-first (64 children per node, 400 rows, depth 3) so every
  service shows up even when the cap hits inside Workspace, then emits the
  rows depth-first so each node is followed by its children. `child_path`
  builds `game:GetService("Name")` for services, `parent.Name` for plain
  identifiers and `parent["Name"]` with quotes escaped for anything else.
- `select_player_fields` picks the three new fields when the table has them
  and skips them when it does not.

### Core and UI

- New `Explorer = 13` message type (name `explorer`), accepted by the frame
  reader.
- `PlayerBridge::explorer_json` walks the tree and returns
  `{"ok":true,"place_id":...,"game_id":...,"services":N,"scanned":N,"nodes":[{depth,class,name,path,service}]}`
  or `{"ok":false,"error":"..."}`.
- `Engine::handle_explorer`: in the sandbox it answers
  `{"ok":false,"error":"the explorer needs a live Roblox session"}`; in player
  mode it ensures the bridge, refreshes the player data and sends the tree.
- UI: `open_explorer()` opens the modal, clears the filter and asks the core;
  `request_explorer()` sends the frame; the reply fills the rows and the
  status line (`live · N instances · M services`). The refresh button asks
  again. The modal subtitle adds the match count while a filter is typed and
  the list shows a "no matches" empty state. The explorer is in the palette
  (`instance explorer...`), the Ctrl+K command list and the sidebar tool tile
  (which now calls `open_explorer()`). If the modal is open before the attach
  finishes, the tree is requested as soon as the core connects.

### Tests

- `test-common`: new `player_memory_reads_the_modern_instance_layout_and_walks_the_tree`
  builds a fake modern image (name containers, class descriptors, children
  containers with 16-byte entries, a heap string name with spaces and a heap
  class name), checks `resolve`, the DFS row order, paths, the depth cap, the
  node cap and `child_path` quoting. The old-layout test still passes. The
  offsets test now expects 12 picked fields and checks the three new ones,
  plus a table without them still picks 9. The frame test round-trips the
  explorer frame and checks its name.
- `test-core-e2e`: the sandbox protocol test sends `Explorer` and checks the
  reply is an `Explorer` frame with `ok:false` and the live-session error.
- `test-inject` 35/35, `test-common` 56/56, `test-portable` 53/53,
  `test-ui` 167/167, `test-core-e2e` 2/2, `test-update` 3/3, ctest 6/6;
  408 hidden renders at six sizes (new `-explorer-filter`), 0 failures.

## What is still unproven

- No live Roblox client was read by this machine. The modern layout comes
  from public external-explorer sources and is tested against a fake memory
  image; the offsets table is the live one (version-c1f9d027352b4852).
- The explorer reads names and classes only. Properties, values and
  attributes are not read yet.
- The tree is capped at 3 levels and 400 rows, 64 children per node.
