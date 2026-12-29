# Round 0.127.0 - API hover, read-only writes and deprecated enum items

Date: 2026-12-29. Scope: 0.126.0 added the first Roblox API lints. This round
makes the API data visible while editing (hover tooltips for members, enums,
enum items and class names) and adds two more checks from the same dump:
writes to read-only properties and deprecated enum items.

## Sources checked

1. **Bundled Roblox API dump** (MaximumADHD/Roblox-Client-Tracker
   `API-Dump.json`, the same snapshot as 0.126.0: 978 classes, 7,335 public
   members, 682 enums, 576 deprecated members, 443 hidden members). The dump
   also has member and enum item tags this round uses:
   - `ReadOnly` on 556 raw members; 543 of them are scriptable members that
     the generator keeps (13 are `NotScriptable` and dropped). Examples:
     `Object.ClassName`, `BasePart.Mass`, `Workspace.Terrain`,
     `Player.AccountAge`, `Camera.ViewportSize`. A scan of the dump found no
     case where a base class declares a property read-only and a subclass
     makes it writable, so a write to a resolved read-only member is safe to
     flag for both exact and lower-bound receivers.
   - `Deprecated` on 171 enum items across 25 enums: `Enum.Technology.Legacy`
     and `Enum.Technology.Unified`, `Enum.SortOrder.Custom`,
     `Enum.Status.Poison` and `Enum.Status.Confusion`, `Enum.UITheme.Light`
     and `Dark`, and 100 `Enum.KeyCode` items (`World0`..`World95`, `Mouse*`).
2. **Roblox Creator docs** for class members referenced in
   `docs/research/round-0.126.0.md`
   (<https://create.roblox.com/docs/reference/engine/classes/BasePart>,
   <https://create.roblox.com/docs/reference/engine/classes/Instance>):
   `Mass` is a read-only computed property and `ClassName` is the read-only
   class name; `Anchored`, `Size`, `Parent` and `Gravity` are writable.
3. **Earlier rounds in this repo**: `docs/research/round-0.126.0.md` (the
   `ApiScan` receiver resolution and API lint layout),
   `docs/research/round-0.116.0.md` (the editor hover tooltip and its cache)
   and `docs/research/round-0.123.0.md` (the render capture pattern).

The shared web search quota for the day was used up before this round, so no
new web pages were fetched; the facts above come from the local API dump and
the sources already recorded in earlier rounds.

## What changed

- `scripts/gen-api-data.py` and `src/common/roblox_api_data.cpp`: the
  generator writes two more sections after `#hidden`: `#readonly`
  (`Class|Member`, 543 lines) and `#deprecated_enums` (`Enum|Item1,Item2`,
  171 items across 25 enums). The earlier sections stay byte-identical; the
  header comment and stdout now name both counts. The output grows from 41 to
  43 chunks.
- `src/common/roblox_api.{hpp,cpp}`: `Member` gains `read_only`;
  `Database` stores the read-only keys and deprecated enum item sets; new
  `superclass_of()` and `is_deprecated_enum_item()`; the dump's `<<<ROOT>>>`
  superclass is stored as empty so root classes report no parent.
- `src/common/lint.{hpp,cpp}`:
  - New `LintKind::ReadOnlyWrite` and `LintResult::read_only_write`. In
    `ApiScan::check_member`, an exact member that is a property with
    `read_only` and is the target of `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `^=`,
    `..=` or `//=` reports `property '<name>' on <Class> is read-only` on the
    name token.
  - `ApiScan::check_enum` flags a deprecated item in `Enum.X.Item` and in
    `Enum.X:FromName("Item")` as `LintKind::DeprecatedApi` with the message
    `item '<item>' on Enum.X is deprecated`; unknown items keep the existing
    `UnknownEnum` message and hint.
  - `ReadOnlyWrite` joins the `--!nolint` rule name list.
  - `ApiScan` gains `advance(stop)` and a `quiet` flag so the same receiver
    resolution can stop at a token without producing findings.
  - New `api_hover_text(source, offset)` (`src/common/api_hover.hpp`):
    resolves the token under the cursor with `ApiScan` in quiet mode and
    formats the tooltip:
    - member: `<kind> '<name>' on <Class> · <detail>` plus a note line with
      `read-only`, `deprecated` and `call with ':'` (the last when a function
      member is accessed with `.`);
    - enum: `enum '<Name>' · <N> items`;
    - enum item (identifier or `FromName` string): `enum item '<item>' on
      Enum.<Name>` plus `deprecated`;
    - class name in `Instance.new("X")` or `game:GetService("X")`:
      `class '<Name>' · inherits <Superclass>` plus `creatable with
      Instance.new` / `not creatable with Instance.new`, or
      `service '<Name>' · inherits <Superclass>` plus `not a service` when
      the class is not tagged Service.
    String literals are found by their full literal span, so hovering any
    character inside `"Part"` works.
- `src/ui/app_editor.cpp`: the hover cache calls `symbols::hover_text` first
  and falls back to `api_hover_text` when there is no local declaration.
- `src/ui/app.{hpp,cpp}` and `src/ui/main.cpp`: new `preview_api_hover()`
  and `-apihover` render capture: a script with `part.Mass = 10`,
  `local mass = part.Mass` and `local style = Enum.Technology.Legacy`, with
  the tooltip forced onto `Mass` and the new lint underlines behind it.
- Tests: new `lint_flags_read_only_writes_and_deprecated_enum_items` and
  `api_hover_shows_members_enums_and_classes` in `tests/test_common.cpp`;
  `problems_readonly_and_deprecated_enum_rows` in `tests/test_ui_fx.cpp`;
  `api_hover_readonly_and_deprecated_enum_items` in `tests/test_portable.cpp`.
- Docs: README, `docs/limitations.md`, `docs/architecture.md`,
  `docs/FEATURES.md`, `docs/RELEASE_NOTES.md`, `docs/BUILD.md`,
  `CHANGELOG.md`, version 0.127.0.

## Tests

- `test-common` 112/112, `test-ui` 183/183, `test-portable` 61/61,
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6, ctest 7/7.
- 576 hidden renders at six sizes, 0 failures, including the new `-apihover`
  capture.

## What is not done yet

- No quick fix for a read-only write or a deprecated enum item: the dump
  gives no replacement name, and removing the assignment would change what
  the script does.
- Hover matches member names exactly: a lowercase read like `part.anchored`
  shows no API tooltip, although the linter accepts it.
- Hover shows no descriptions or code samples because the dump has none.
- Still no argument type checks or full type checker.
- The API snapshot is fixed at build time; a newer Roblox release needs a
  regenerated `src/common/roblox_api_data.cpp` (the command is in
  `docs/BUILD.md`).
