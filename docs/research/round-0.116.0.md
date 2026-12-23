# Round 0.116.0 - Hover info, full sticky scroll and comparison fix

Date: 2026-12-23. Scope: 0.113.0 to 0.115.0 built live lint underlines, the
Problems view and symbol navigation, but the editor still had no hover info
and only a single sticky header that could cover code. This round adds hover
info with doc comments, a full sticky scroll band that reserves its own space,
and the first quick fix for the new comparison lint.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   Studio shows on-hover tooltips for a function, variable or declaration, and
   the tooltip text can be customized with block comments placed right before
   the declaration. It also shows script analysis diagnostics on hover and
   function signatures, and finds or replaces text in the open script or in
   all scripts. The hover tooltip here follows the same idea: kind, name,
   line, declaration preview and the doc comment above the symbol.
2. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. Its feature list
   includes Hover, Signature Help, Inlay Hints, Documentation Comments
   (Moonwave `---` lines and `--[=[ ... ]=]` blocks), Code Actions, Workspace
   Symbols, Folding Range and Call Hierarchy. The doc comment parser here
   accepts consecutive `---` lines and `--[[ ... ]]` / `--[=[ ... ]=]` blocks
   that end on the line above the declaration; plain `--` comments stay out.
3. **luau-lsp issue #439** <https://github.com/JohnnyMorganz/luau-lsp/issues/439>.
   Lists the quick fixes the Luau linter could offer: prefix an unused local
   with `_`, delete unreachable code, convert `and false or` to an if
   expression, and wrap a `not X == Y` comparison in parentheses. The first
   two and the comparison wrap are now in the Problems view; the `and false
   or` rewrite is still open because finding safe operand boundaries around a
   preceding `and`/`or` chain needs a real expression parser.
4. **VS Code - Code Navigation** <https://code.visualstudio.com/docs/editing/editingevolved>.
   Hover, sticky scroll and folding are standard editor features. Sticky
   scroll keeps the enclosing scope headers visible at the top of the editor
   while the code scrolls.
5. **Potassium** <https://potassium.pro/>. Its Monaco editor set lists sticky
   scroll, folding, hover, minimap and bracket colours. After 0.116.0 the
   bundled editor has hover, sticky scroll, minimap, bracket colours and lint
   underlines; folding is the main editor gap left.

## What changed

- `src/common/symbols.hpp/.cpp`: new `doc_comment_above(text, line)` (reads
  consecutive `---` lines or a `--[[ ... ]]` / `--[=[ ... ]=]` block ending on
  the line above) and `hover_text(text, offset)` (kind, `'name'`, `· line N`,
  declaration preview and doc comment capped at 400 chars).
- `src/common/sticky.hpp`: new `headers_above(text, cursor_offset)` returns
  the enclosing block chain outermost to innermost using the shared tokenizer
  (function, statement `if`, `for`/`while`, standalone `do`, `repeat`;
  `end`/`until` pop; if-expressions are not pushed). `header_above` now
  returns the innermost header from that chain, so a closed block above the
  cursor no longer shows a header.
- `src/common/lint.hpp/.cpp`: new `fix_comparison_precedence(source, line,
  column)` finds the `not` token, scans to the comparison operator and the end
  of the right operand, and inserts parentheses around the comparison.
- `src/ui/problems_model.hpp`: `ProblemFix::Parens` maps a
  `ComparisonPrecedence` finding whose token is `not` to the new fix.
- `src/ui/app.hpp/.cpp`: `sticky_headers_` and `sticky_rows_for()` read the
  editor child scroll from the previous frame and keep only headers whose
  line is above the first visible line (cap 3 rows: outermost plus the last
  two). The band is reserved above the editor child so no code is covered;
  each row is an `InvisibleButton` with a hover tooltip and a click that jumps
  to the opener line. New `preview_hover` and `preview_sticky`;
  `fix_comparison_tab` applies the parens fix and records it in the edit
  history.
- `src/ui/app_editor.cpp`: `draw_editor_diags` draws the hover tooltip for
  the lint row or the symbol under the mouse (cached by text hash and offset,
  hidden while a modal is open, off in render mode unless a capture forces
  it).
- `src/ui/main.cpp`: new `-hover` and `-sticky` captures at six sizes.
- `tests/test_common.cpp`: `symbols_hover_text_and_doc_comments` and
  `fix_comparison_precedence_wraps_the_comparison` (76 total).
  `tests/test_portable.cpp`: `sticky_headers_chain_and_closed_blocks` (54
  total). `tests/test_ui_fx.cpp`: `problems_comparison_row_gets_parens_fix`
  (175 total).

## What is still open

- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Quick fixes for the other new lints: `and false or` to an if expression,
  duplicate condition removal, and chained comparisons.
- Signature help, inlay hints, call hierarchy and workspace symbols from the
  Luau LSP feature list.
- Find and replace across all open scripts (the search modal lists matches
  but does not rewrite them yet).
- Lints that need a real parse or type information: unknown globals, type
  mismatches, `DuplicateFunction`, `ImportUnused` and the rest of the Luau
  list.
- Instance explorer property reads and a live-client check of the layout.
- Multi-instance picker and the remaining decompiler gaps.
