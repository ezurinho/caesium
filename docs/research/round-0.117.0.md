# Round 0.117.0 - Replace in all tabs, fix all and more lints

Date: 2026-12-23. Scope: 0.116.0 added hover info, full sticky scroll and the
first comparison fix. The Find in all tabs modal could list matches in every
open tab but could not replace them, the Problems view fixed one row at a
time, and the linter still missed two checks from the Luau list. This round
closes those gaps.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   The Find/Replace widget finds and replaces code in an open script (match
   case, whole word, regular expressions), and the Find All / Replace All
   window finds and replaces code across multiple scripts (Ctrl+Shift+F).
   The Find in all tabs modal here follows the same idea and now replaces
   across every open tab.
2. **Roblox DevForum - Find/Replace All Refresh**
   <https://devforum.roblox.com/t/full-release-findreplace-all-refresh/3930326>.
   Replace All replaces matches across all files with a confirmation prompt;
   Replace replaces the selected match and moves to the next; Ctrl+Shift+H
   opens the widget with the replace panel visible. The preview modal here is
   the confirmation step, and Ctrl+Shift+H opens the modal with the replace
   field focused.
3. **VS Code - Basic editing** <https://code.visualstudio.com/docs/editing/codebasics>.
   Search across files groups results by file; the replace box shows a diff
   preview of the pending changes and can replace all in one file or all
   files. The preview rows here show `tab:line "before" -> "after"` before
   anything changes.
4. **Luau Lints** <https://luau.org/lint/>. The rule list and its short
   descriptions: `ImportUnused` (9) flags a local initialized with a
   `require` result that is never used, and `PlaceholderRead` (11) flags
   reading `_` because the name is a placeholder to discard values. Both are
   now in the linter. Still open from the list: `UnknownGlobal` (1),
   `DeprecatedGlobal` (2), `GlobalUsedAsLocal` (3), `SameLineStatement` (5),
   `MultiLineStatement` (6), `UnknownType` (13), `ImplicitReturn` (16),
   `FormatString` (18), `TableLiteral` (19) and `UninitializedLocal` (20).
5. **Potassium** <https://potassium.pro/>. Its Smart Editor lists autocomplete,
   problems underlined before you run, status bar counts, bracket colours,
   folding, minimap and sticky scroll; the Quality of Life list adds multi
   instance, auto attach, auto execute, streamer mode, purchase guard and
   always on top. After 0.117.0 the editor has all of the Smart Editor list
   except folding; multi instance, auto attach, auto execute, streamer mode
   and always on top are still open.

## What changed

- `src/common/search.hpp/.cpp`: new `ReplaceRow`, `ReplacePreview` and
  `preview_replace(sources, query, replacement, match_case, max_rows)` that
  sums matches across sources, counts the sources that change and keeps up to
  `max_rows` examples.
- `src/common/lint.hpp/.cpp`: new `LintKind::ImportUnused` and
  `LintKind::PlaceholderRead` with counters `import_unused` and
  `placeholder_read`. `require_initializer` detects a `require(...)`
  initializer for the unused-import message. `underscore_is_write` tells a
  declaration, parameter, for name, assignment target or table key from a
  read, so `add_placeholder_reads` only flags real reads. New
  `fix_chained_comparison(source, line, column)` wraps the left comparison
  in parentheses and leaves an already parenthesized left side alone.
- `src/ui/problems_model.hpp`: `ProblemFix::Chain` for a chained comparison
  row; `ImportUnused` rows get `ProblemFix::Underscore`.
- `src/ui/app.hpp/.cpp`, `src/ui/app_editor.cpp`: the Find in all tabs modal
  gets a replace row, a `replace all` button and Enter to open the preview;
  `open_tab_replace` (Ctrl+Shift+H), `open_tab_replace_preview`,
  `apply_tab_replace` and `draw_tab_replace_preview_modal`. The Problems
  view gets a `fix all` button, the `Chain` fix branch and tooltip, and
  `fix_chained_comparison_tab` / `fix_all_problems` (deprecated calls first,
  then line-based fixes bottom-up).
- `src/ui/app_palette.cpp`, `src/ui/look.cpp`: palette entry
  `replace in all tabs`, Ctrl+K command, shortcuts sheet and settings
  shortcut table entry for Ctrl+Shift+H.
- `src/ui/main.cpp`: new `-replace-tabs`, `-replace-tabs-preview` and
  `-fixall` captures at six sizes.
- `tests/test_common.cpp`: `fix_chained_comparison_wraps_the_left_comparison`,
  `lint_flags_unused_import_and_placeholder_read` and
  `fix_all_sequence_cleans_the_fixable_lints` (79 total).
  `tests/test_portable.cpp`: `search_preview_replace_counts_tabs_and_rows`
  (55 total). `tests/test_ui_fx.cpp`:
  `problems_chained_comparison_row_gets_chain_fix` (176 total).

## What is still open

- Quick fixes for `and false or` (needs safe operand boundaries around a
  preceding `and`/`or` chain) and duplicate condition removal.
- Lints that need a real parse or type information: unknown globals, type
  mismatches, `DuplicateFunction`, `FormatString`, `TableLiteral`,
  `UninitializedLocal` and the rest of the Luau list.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Signature help, inlay hints, call hierarchy and workspace symbols from the
  Luau LSP feature list.
- Multi-instance picker, auto attach, auto execute, streamer mode and always
  on top from the Potassium list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler gaps: mixed `(a and b) or (c and d)` with calls, `goto`, and
  unusual generic-for iterators.
