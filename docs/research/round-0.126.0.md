# Round 0.126.0 - Roblox API lints: unknown members, enum items, dot calls and deprecated members

Date: 2026-12-29. Scope: the linter already checks Luau rules and a few
Roblox names (`UnknownType`). This round checks scripts against the bundled
Roblox API dump: a member that does not exist on a known class, an unknown
enum or enum item, a method called with `.` instead of `:`, and a deprecated
member. It adds a did-you-mean hint, a quick fix for case-only names and for
the dot call, and keeps reads conservative so child lookups stay quiet.

## Sources checked

1. **Roblox/roblox-api-lints** <https://github.com/Roblox/roblox-api-lints>
   (official Roblox org, MIT). The rules `unknown_member`, `unknown_enum`,
   `invalid_class_name`, `dot_method_call` and `deprecated_api` are the model
   for this round. Its README and rule pages say:
   - Receivers are resolved from syntax only: `game`, `workspace`, `script`,
     `game:GetService("X")`, `Instance.new("X")`, `FindFirstChildOfClass("X")`,
     type annotations, never-reassigned locals and property or method return
     types. Unresolved expressions are never flagged.
   - Each result is exact or a lower bound; on a lower bound a member is
     accepted if any subclass declares it.
   - `inst.Foo` reads cannot be strict because `Foo` may be a child
     (`workspace.Baseplate`), so a read is only reported when the name is a
     near miss for a real member. `:` calls and property writes are strict:
     children are not callable and Instances reject writes to unknown keys.
   - The engine accepts a lowercase first letter when a member is read, called
     or connected (`part.anchored`, `RunService.renderStepped`), but not on
     assignments, enum names or enum items, class names or service names.
   - A close name is a hint in the message ("Did you mean"), not a fix; the
     fix is only for a difference in case (`part` -> `Part`,
     `Enum.Material.plastic` -> `Plastic`).
   - `dot_method_call` changes `.` to `:`; a call that passes the receiver as
     `self` (`part.FindFirstChild(part, "x")`) is not reported.
   - `unknown_member` also reports an event called as a method
     (`inst:Touched()`) and a bad property name in
     `GetPropertyChangedSignal("Colr")`.
2. **Luau lints** <https://luau.org/lint/>. Message style and the `--!nolint`
   rule names come from here; `DeprecatedApi` is already in the official list
   (the repo's `CommentDirective` check already knew that name). The new
   names `UnknownMember`, `UnknownEnum` and `DotMethodCall` join the list so
   `--!nolint UnknownMember` is accepted.
3. **Roblox API dump** (MaximumADHD/Roblox-Client-Tracker `API-Dump.json`,
   the same snapshot the repo already ships: 978 classes, 7,335 public
   members, 682 enums). The dump also has 576 deprecated scriptable members
   and 516 hidden scriptable members (73 are both, so 443 go in `#hidden` and
   576 in `#deprecated`). Hidden members are real scriptable properties such
   as `BasePart.Position`, `TextLabel.Font`, `Motor6D.Transform` and
   `Attachment.WorldPosition`; dropping them would make the new lint flag
   common correct code, so they are kept in their own `#hidden` section.
   `NotScriptable` members stay out.
4. **Roblox Creator docs** <https://create.roblox.com/docs/reference/engine/classes/BasePart>
   and <https://create.roblox.com/docs/reference/engine/classes/Instance>:
   `Position` is a scriptable alias of `CFrame.Position` and `Remove` is the
   deprecated form of `Destroy`, which matches the dump tags.
5. **Luau syntax** <https://luau.org/syntax#methods>: a method call with `:`
   passes the receiver as `self`; a call with `.` does not, so
   `part.Destroy()` throws `Expected ':' not '.' calling member function Destroy`.
6. **Earlier rounds in this repo**: `docs/research/round-0.119.0.md` (the
   nine Luau lints and the Problems view fix pattern) and
   `docs/research/round-0.125.0.md` (the VM hook round before this one).

## What changed

- `scripts/gen-api-data.py` and `src/common/roblox_api_data.cpp`: the
  generator now writes `#deprecated` (576 members) and `#hidden` (443
  members) after `#enums`, so the existing class, member and enum chunks stay
  byte-identical. The header comment names the new counts.
- `src/common/roblox_api.{hpp,cpp}`: `Member` gains `deprecated`; new
  `classes()`, `is_a()`, `all_members_of()` and
  `all_members_with_subclasses()`. `members_of()` keeps returning only the
  public current API, so completion and signature help do not change.
- `src/common/lint.{hpp,cpp}`:
  - New kinds `UnknownMember`, `UnknownEnum`, `DotMethodCall` and
    `DeprecatedApi`, with counters `unknown_member`, `unknown_enum`,
    `dot_method_call` and `deprecated_api`. `LintFinding` gains
    `suggestion`.
  - `ApiScan` walks the token stream once: tracks locals (`local x = ...`,
    `local x: Type`, typed function parameters, `for` names), clears a type
    on reassignment, pops bindings when a block closes, and resolves chains
    such as `game:GetService("Players").LocalPlayer.Character`,
    `Instance.new("Part")`, `workspace.CurrentCamera`, `:Clone()`,
    `FindFirstChildOfClass("X")` and property or method return types from the
    dump. Exact classes are checked against the class and its superclasses;
    lower bounds (type annotations, `FindFirstChild`, property values) also
    accept subclass members.
  - `UnknownMember`: strict on `:` calls and property writes; reads only when
    the name is a near miss. A lowercase first letter is accepted for reads
    and `:` calls. Also flags an event or property called with `:`
    (`'Touched' on Part is an event, not a method`) and a bad property name
    in `GetPropertyChangedSignal("Colr")`.
  - `UnknownEnum`: `Enum.Foo`, `Enum.Foo.Bar` and `Enum.Foo:FromName("Bar")`,
    skipping `GetEnumItems`, `FromName` and `FromValue` as items.
  - `DotMethodCall`: a function member called with `.`; a call that passes
    the receiver as the first argument stays quiet.
  - `DeprecatedApi`: a member that exists in the dump with the `Deprecated`
    tag (`part:Remove()`, `humanoid:LoadAnimation(...)`,
    `model:SetPrimaryPartCFrame(...)`, `part.destroy()`).
  - `UnknownType` messages now add `; did you mean 'X'?` when a close class,
    service, type or enum name exists.
  - `typo_distance` (edit distance with adjacent swaps) and `suggest_from` /
    `suggest_member` pick the closest name; a case-insensitive exact match
    comes first.
  - `fix_replace_span(source, line, column, length, replacement)` replaces a
    byte span on one line; it is the quick fix for case-only API names and
    for `.` -> `:`. `api_fix_text` wraps the suggestion in the same quote
    when the span is a string literal (`Instance.new("part")`,
    `Enum.Material:FromName("plstic")`,
    `GetPropertyChangedSignal("anchored")`).
- `src/ui/problems_model.hpp`: `ProblemFix::ApiName` and
  `ProblemFix::DotMethod`, `ProblemRow::suggestion`; `editor_problems` maps
  the new findings to the fix buttons.
- `src/ui/app.{hpp,cpp}` and `src/ui/app_editor.cpp`:
  `fix_api_name_tab`, `fix_dot_method_tab`, the Problems view fix button and
  tooltips, and `fix_all_problems` now applies both fixes bottom-up.
- Tests: new `lint_flags_unknown_members_and_dot_method_calls`,
  `lint_flags_unknown_enums_and_deprecated_api`,
  `lint_flags_not_method_and_bad_property_signal` and
  `fix_replace_span_and_api_suggestions` in `tests/test_common.cpp`;
  `problems_api_rows_get_name_and_dot_fixes` in `tests/test_ui_fx.cpp`;
  `api_lints_check_members_enums_and_deprecated` in `tests/test_portable.cpp`.
- Docs: README, `docs/limitations.md`, `docs/architecture.md`,
  `docs/FEATURES.md`, `docs/RELEASE_NOTES.md`, `CHANGELOG.md`, version
  0.126.0.

## Tests

- `test-common` 110/110, `test-ui` 182/182, `test-portable` 60/60,
  `test-core-e2e` 2/2, `test-inject` 35/35, `test-update` 3/3,
  `test-vm-hook` 6/6, ctest 7/7.

## What is not done yet

- No type checker: only simple local, parameter and chain inference is
  resolved; an untyped parameter or a table field is never flagged.
- No argument type checks, read-only property writes, `NotScriptable` checks
  or deprecated enum item warnings.
- The API snapshot is the bundled dump; a newer Roblox release needs a
  regenerated `roblox_api_data.cpp` (the generator command is in
  `docs/BUILD.md`).
- No live Roblox session is needed: the lints run offline on the dump.
