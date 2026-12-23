# Round 0.113.0 - Editor diagnostics: underlines, status bar chip, unused-name fix and built-in write lint

Date: 2026-12-23. Scope: 0.112.0 rebuilt the Problems view, but the editor
itself stayed quiet: a lint warning only showed up after opening the modal,
the status bar had no problem count, the `fix` button only handled deprecated
calls, and writes to built-in globals like `math = {}` went unnoticed. This
round puts the diagnostics on the code, adds the status bar count, adds the
unused-name quick fix and the built-in write lint.

## Sources checked

1. **Potassium** <https://potassium.pro/>. Its feature list promises a "Smart
   Editor" with "Autocomplete as you type, problems underlined before you
   run; Errors and warnings counted in the status bar; Bracket colours,
   folding, minimap and sticky scroll". This round covers the two missing
   pieces that fit the bundled editor: problems underlined before a run and
   the errors/warnings count in the status bar. Folding and full sticky
   scroll still need a custom editor layer; the minimap and bracket colours
   shipped in 0.108.0.
2. **Luau lints** <https://luau.org/lint/>. The `BuiltinGlobalWrite` lint (10)
   warns when a script overwrites a built-in global such as `math` or
   `string`; the new check follows that rule with a simple token walk and the
   same `_` prefix convention for unused names (`LocalUnused` 7,
   `FunctionUnused` 8).
3. **VS Code - Code Navigation** <https://code.visualstudio.com/docs/editing/editingevolved>.
   VS Code shows the error and warning count in the status bar, opens the
   Problems panel with `Ctrl+Shift+M`, steps through diagnostics with `F8` /
   `Shift+F8`, and offers Code Actions ("Quick Fixes") on the diagnostics.
   The status bar chip and the unused-name fix follow those ideas.
4. **Roblox Studio Script Editor**
   <https://create.roblox.com/docs/studio/script-editor>. Roblox's editor
   gives real-time Script Analysis feedback in the script itself; the live
   underlines follow the same idea.
5. **Rive Debug Panel** <https://rive.app/docs/scripting/debugging/debug-panel>.
   Rive pairs a Console tab with a Problems tab; Caesium keeps one Problems
   view and now also mirrors its count in the status bar and its marks on the
   code.

## What changed

- `src/common/lint.hpp/.cpp`: `LintKind::BuiltinWrite`, `LintFinding::column`
  / `length` / `token`, `LintResult::builtin_write`, the `column_of` helper,
  spans for deprecated, unused, unreachable and long-line findings, the
  `add_builtin_writes` walk, and `fix_unused_name` (inserts `_` before the
  declared name in a variable or local function line).
- `src/ui/problems_model.hpp`: `ProblemFix` (`None`, `Deprecated`,
  `Underscore`), `ProblemRow::column` / `length` / `token`, `problem_matches`
  on the token, `problem_line_span` and `problem_visual_column` (tabs and
  UTF-8).
- `src/ui/app.hpp/.cpp`, `app_editor.cpp`, `look.cpp`, `main.cpp`: the live
  lint refresh in `draw_editor`, `draw_editor_diags` (gutter bar, wash,
  zigzag, hover tooltip), `fix_unused_name_tab`, the status bar problems chip,
  the Problems view fix button for both fix kinds, the new `-underlines`
  capture, and the preview script and selection cleanup.
- `tests/test_common.cpp`, `tests/test_ui_fx.cpp`: 4 new lint/fix tests and
  2 new problems model tests.

## What is still open

- Folding and full sticky scroll in the editor (need a custom editor layer).
- Quick fixes for long lines, unreachable code and built-in writes.
- Lints that need a real parse or type information: unknown globals, local
  shadowing, type mismatches, duplicate conditions, unbalanced assignments.
- Multi-instance picker and the live-client checks listed in
  `docs/FEATURES.md`.
