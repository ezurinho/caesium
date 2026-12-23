# Round 0.118.0 - Signature help, two more quick fixes and five lints

Date: 2026-12-23. Scope: 0.117.0 added replace in all tabs, fix all and two
lints. The editor still had no signature help while typing arguments, the
Problems view still had no fix for `and false or` or a duplicate `elseif`
branch, and the linter still missed five checks from the Luau list. This round
closes those gaps and adds an always-on-top toggle.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   The autocomplete list includes "Function signatures when you type an
   argument, providing you a reference for its parameters and return values."
   Signature help here shows the callee, every parameter and the return type
   in a small popup under the call line, with the active parameter in the
   accent colour. The page also lists on-hover diagnostics (0.113.0/0.116.0)
   and the Script Function Filter (the outline, 0.105.0).
2. **Luau Lints** <https://luau.org/lint/>. The rule list and its short
   descriptions: `DeprecatedGlobal` (2), `GlobalUsedAsLocal` (3),
   `UnknownType` (13), `TableLiteral` (19) and `UninitializedLocal` (20) are
   now in the linter. Still open from the list: `UnknownGlobal` (1),
   `SameLineStatement` (5), `MultiLineStatement` (6), `ImplicitReturn` (16)
   and `FormatString` (18).
3. **Luau linter source** <https://github.com/luau-lang/luau/blob/master/Analysis/src/Linter.cpp>.
   The exact messages and rules: `Global '%s' is deprecated, use '%s'
   instead`, `Global '%s' is only used in the enclosing function '%s';
   consider changing it to local`, `Unknown type '%s'`, `Table field '%s' is
   a duplicate; previously defined at line %d`, `Table index %d is a
   duplicate; previously defined as a list entry` and `Variable '%s' defined
   at line %d is never initialized or assigned; initialize with 'nil' to
   silence`. The type check accepts the primitive names for `type()` and
   primitive or userdata names for `typeof()`.
4. **Roblox globals** <https://create.roblox.com/docs/reference/engine/globals/RobloxGlobals>.
   The deprecated globals: `delay`, `DebuggerManager`, `elapsedTime`,
   `printidentity`, `spawn`, `stats`, `version`, `wait` and `ypcall`. `tick`
   is not officially deprecated but the page recommends `os.time`,
   `os.clock` or `time` instead.
5. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. Signature help
   is on the language server feature list; inlay hints, call hierarchy and
   workspace symbols are still open.
6. **Potassium** <https://www.potassium.pro/>. Its Quality of Life list adds
   auto execute, always on top, streamer mode and multi instance. Always on
   top is now a settings toggle and a palette command; multi instance, streamer
   mode and auto execute are still open.

## What changed

- `src/common/sighelp.hpp/.cpp`: new `sighelp::signature_at(text, cursor)`
  finds the innermost unclosed `(` before the cursor, counts the commas at
  depth 0 for the active parameter and looks the callee up in three places:
  a function declared in the document (`local function f`, `function f`,
  `function M.f`, `function M:f`, with parameter text and `: return` type),
  the Roblox API dump through the receiver (`game` is `DataModel`, `workspace`
  is `Workspace`, `script` is `Instance`, `Instance.new`, `IsA`, and
  `complete::type_hints` for locals like `local Players = game:GetService(...)`
  or `Instance.new("Part")`), and a builtin table (globals, constructors,
  `task`, `string`, `table`, `math`, `os`, `coroutine`, `utf8`, `debug`,
  `buffer`). `Result::label()` prints `name(p1, p2): returns`.
- `src/ui/app_editor.cpp`: `draw_signature_help` draws the popup under the
  call line (above it when there is no room), clamped to the editor width,
  with the active parameter in the accent colour and the return type muted.
  It hides while a modal or the completion popup is open, follows the cursor
  only while the editor has focus, and caches the lookup by text hash and
  offset. `toggle_signature_help` flips the `signature_help` setting (on by
  default), with a settings row and palette/Ctrl+K entries.
- `src/common/lint.cpp`: new `LintKind::DeprecatedGlobal`, `GlobalUsedAsLocal`,
  `UnknownType`, `TableLiteral` and `UninitializedLocal` with counters
  `deprecated_global`, `global_local`, `unknown_type`, `table_literal` and
  `uninitialized`. `analyze_tokens` now records which function owns each
  token and each function's name and line, so `GlobalUsedAsLocal` can name
  the enclosing function. `DeprecatedGlobal` covers `ypcall`, `elapsedTime`,
  `printidentity`, `DebuggerManager`, `stats`, `version`, `Game` and
  `wait`/`spawn`/`delay` used as values (calls stay on the `Deprecated`
  check); names declared as locals stay quiet. `UnknownType` checks
  `type(x) == "..."`, `typeof(x) == "..."`, `Instance.new("...")`,
  `obj:IsA("...")` and `game:GetService("...")` against the primitive names,
  the Roblox datatype names and the API dump classes, services and enums.
  `TableLiteral` flags duplicate fields (including `["a"]` vs `a`), duplicate
  numeric keys and numeric keys that a list entry already fills.
  `UninitializedLocal` flags a local declared without a value that is read
  without ever being assigned; calls, `...`, tables and string calls on the
  right initialize every name.
- `src/common/lint.cpp`: new `fix_misleading_and_or(source, line, column)`
  removes the dead `X and false or` / `X and nil or` prefix when the left
  side has no call, plus `misleading_and_or_fixable` so the Problems view
  only shows the button when the fix is safe. New
  `fix_duplicate_condition(source, line, column)` removes the whole duplicate
  `elseif` branch (whole lines when the branch sits on its own lines, just
  the branch when the chain is on one line).
- `src/ui/problems_model.hpp`: `ProblemFix::DeadAndOr` and
  `ProblemFix::DropBranch`; `editor_problems` maps the two rows.
- `src/ui/app_editor.cpp`, `src/ui/app.cpp`: `fix_misleading_and_or_tab`,
  `fix_duplicate_condition_tab`, the Problems view fix buttons and tooltips,
  `fix_all_problems` runs both fixes bottom-up, and the footer hint names the
  dead branches. `always_on_top` setting with `apply_always_on_top`
  (`SetWindowPos` `HWND_TOPMOST`/`HWND_NOTOPMOST`), a settings row, a palette
  entry and a Ctrl+K command.
- `src/ui/main.cpp`: new `-sighelp`, `-sighelp-api` and `-lints2` captures at
  six sizes.
- `tests/test_common.cpp`: `lint_flags_deprecated_globals_and_unknown_types`,
  `lint_flags_table_literals_and_uninitialized_locals`,
  `lint_flags_global_used_as_local`,
  `fix_misleading_and_or_removes_the_dead_part`,
  `fix_duplicate_condition_removes_the_branch`,
  `fix_all_sequence_cleans_and_or_and_duplicate_branch`,
  `sighelp_finds_local_function_and_active_param` and
  `sighelp_reads_roblox_api_and_builtins` (87 total).
  `tests/test_ui_fx.cpp`: `problems_new_lints_and_fixes` (177 total).

## What is still open

- Lints that need a real parse or type information: `UnknownGlobal`,
  `SameLineStatement`, `MultiLineStatement`, `ImplicitReturn` and
  `FormatString` from the Luau list.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Inlay hints, call hierarchy and workspace symbols from the Luau LSP list.
- Multi-instance picker, streamer mode and auto execute from the Potassium
  list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler gaps: mixed `(a and b) or (c and d)` with calls, `goto`, and
  unusual generic-for iterators.
