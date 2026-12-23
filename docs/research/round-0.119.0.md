# Round 0.119.0 - Nine more Luau lints, two quick fixes and inlay hints

Date: 2026-12-23. Scope: 0.118.0 added signature help, two quick fixes and five
lints. The linter still missed nine checks from the Luau list, the Problems
view had no fix for same-line statements or table operations, and the editor
had no inlay hints. This round closes those gaps.

## Sources checked

1. **Luau Lints** <https://luau.org/lint/>. The full list of 28 rules. Before
   this round Caesium had 19; this round adds 9: `UnknownGlobal` (1),
   `SameLineStatement` (5), `MultiLineStatement` (6), `ImplicitReturn` (16),
   `FormatString` (18), `DuplicateFunction` (21), `TableOperations` (23),
   `CommentDirective` (26) and `IntegerParsing` (27). `DeprecatedApi` (22) is
   left open because the API dump has no deprecated flags yet.
2. **Luau linter source** <https://github.com/luau-lang/luau/blob/master/Analysis/src/Linter.cpp>.
   The exact messages and rules for the nine checks, including the
   `did you mean` suggestion for unknown comment directives and lint names.
3. **Luau linter tests** <https://github.com/luau-lang/luau/blob/master/tests/LinterTest.cpp>.
   Fixtures for comment directives, integer parsing, table operations, format
   strings and implicit returns.
4. **LinterConfig.h** <https://github.com/luau-lang/luau/blob/master/Analysis/include/Luau/LinterConfig.h>.
   The `kWarningNames` list and `RedundantNativeAttribute`.
5. **TypeInfer.cpp** <https://github.com/luau-lang/luau/blob/master/Analysis/src/TypeInfer.cpp>.
   `doesCallError`: `error(...)` and `assert()` / `assert(false)` count as
   never returning, so a function that ends with them does not fall through.
6. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. Inlay hints are
   on the feature list; call hierarchy, workspace symbols, folding range,
   semantic tokens and document link are still open.
7. **Potassium** <https://www.potassium.pro/>. Quality of Life list: auto
   attach (done), always on top (done in 0.118.0), auto execute (exists),
   multi instance, streamer mode and purchase guard still open.
8. **Roblox globals** <https://create.roblox.com/docs/reference/engine/globals/RobloxGlobals>.
   The global names the `UnknownGlobal` check knows (`game`, `workspace`,
   `script`, `task`, `Enum`, `Instance`, `PluginManager`, `UserSettings`,
   `gcinfo`, `self` and the rest).

## What changed

- `src/common/lint.hpp/.cpp`: nine new `LintKind` values and counters
  `unknown_global`, `same_line_statement`, `multiline_statement`,
  `duplicate_function`, `comment_directive`, `integer_parsing`,
  `implicit_return`, `table_operations` and `format_string`.
  - `UnknownGlobal`: an identifier that is read but never declared as a local,
    parameter, for name, function name, global assignment or builtin. Message:
    `unknown global 'x'; consider assigning to it first`. `setfenv` scripts
    stay quiet; table keys, member names, type names and labels are skipped.
  - `SameLineStatement`: a second statement on the same line without a
    semi-colon. Message: `a new statement is on the same line; add a semi-colon
    on the previous statement to silence`. One finding per line; function
    headers, `then`/`do`/`else`, table fields and type aliases stay quiet.
  - `MultiLineStatement`: a statement that continues on a later line at or
    left of the column where the statement started. Message: `statement spans
    multiple lines; use indentation to silence`. Table literals stay quiet.
  - `DuplicateFunction`: two functions with the same name in the same block.
    Message: `duplicate function definition: 'f' also defined on line N`.
  - `CommentDirective`: unknown directive, repeated type mode, unknown nolint
    rule (with a did-you-mean suggestion), bad optimize level, extra native
    symbols and directives after the first code token. Messages match the
    Luau linter.
  - `IntegerParsing`: binary and hex literals that overflow 64 bits and
    decimal literals that cannot be stored exactly in a double. Messages match
    the Luau linter.
  - `ImplicitReturn`: a function that can fall off the end without returning a
    value while another path returns a value. Message: `function 'f' can
    implicitly return no values even though there's an explicit return at line
    N; add explicit return to silence`. `error(...)`, `assert(false)`,
    `while true` without break and if/else where both sides return stay quiet.
  - `TableOperations`: `table.insert`/`remove`/`move` index 0,
    `table.insert(t, #t, v)` before the last element, `table.insert(t, #t + 1,
    v)` append, `table.move` zero destination and `table.create(n, {})` with a
    table literal. Messages match the Luau linter.
  - `FormatString`: `string.format` and `("%d"):format` specifiers,
    `string.pack` format sizes, `string.match`/`gmatch`/`find`/`gsub`
    patterns and captures, `gsub` replacement capture indexes and `os.date`
    specifiers. Messages match the Luau linter.
- `src/common/lint.cpp`: new `fix_same_line_statement(source, line, column)`
  moves the second statement to its own line with the indentation of the block
  it sits in, and `fix_table_operation(source, line, column, token)` rewrites
  `table.insert(t, #t + 1, v)` to `table.insert(t, v)` and changes an index 0
  argument to 1 for insert, remove and move.
- `src/common/inlay.hpp/.cpp`: new `inlay::hints_for(source)` returns `: Type`
  hints for local declarations without a type annotation, using
  `complete::type_hints` (`Instance.new`, `game:GetService`,
  `Players.LocalPlayer`, `workspace`, `workspace.CurrentCamera`). The hint
  sits at the end of the code before a trailing comment.
- `src/ui/app_editor.cpp`: `draw_editor_diags` draws the hints in the faint
  text color after the code, cached by text hash; `fix_same_line_tab` and
  `fix_table_operation_tab`; `fix_all_problems` runs both new fixes;
  `preview_inlay` and `preview_lints3`.
- `src/ui/problems_model.hpp`: `ProblemFix::SameLine` and
  `ProblemFix::TableOp`; `editor_problems` maps the new rows.
- `src/ui/app.cpp`, `src/ui/app_palette.cpp`, `src/ui/app.hpp`:
  `inlay_hints` setting (on by default), a settings row, a palette entry, a
  Ctrl+K command and `toggle_inlay_hints`; fix buttons and tooltips for the
  two new fixes.
- `src/ui/main.cpp`: new `-inlay` and `-lints3` captures at six sizes.
- `tests/test_common.cpp`: `lint_flags_unknown_globals`,
  `lint_flags_same_line_and_multiline_statements`,
  `lint_flags_duplicate_functions_and_implicit_returns`,
  `lint_flags_comment_directives_and_integer_parsing`,
  `lint_flags_table_operations_and_format_strings`,
  `fix_same_line_statement_and_table_operations` and
  `inlay_hints_show_inferred_types` (94 total).
  `tests/test_ui_fx.cpp`: `problems_same_line_and_table_operation_fixes`
  (178 total).

## What is still open

- `DeprecatedApi` (22) from the Luau list: the API dump has no deprecated
  flags yet.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Call hierarchy, workspace symbols, semantic tokens and document link from
  the Luau LSP list.
- Multi-instance picker, streamer mode and purchase guard from the Potassium
  list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler gaps: mixed `(a and b) or (c and d)` with calls, `goto`, and
  unusual generic-for iterators.
