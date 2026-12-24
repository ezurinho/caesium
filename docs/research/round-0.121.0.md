# Round 0.121.0 - Find in workspace files, bracket highlight and indent guides

Date: 2026-12-23. Scope: 0.120.0 added workspace symbols, call hierarchy and
streamer mode. The Find modal still only searched the open tabs, so a
workspace with many scripts on disk could not be searched or replaced without
opening every file. The editor had bracket pair colors and a jump to the
matching bracket, but no highlight on the pair under the cursor and no indent
guides. This round adds those three features and fixes the Ctrl+K commands
that did nothing.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   The Find and Replace widget supports matching case, whole word and regular
   expressions, and the Find All / Replace All window finds and replaces code
   across multiple scripts in the game. Caesium's Find in all tabs now has a
   `workspace files` scope that searches every `.lua` and `.luau` file in the
   workspace folder on disk and replaces across them with a preview.
2. **VS Code docs, Basic editing** <https://code.visualstudio.com/docs/editing/codebasics>.
   Search across files (`Ctrl+Shift+F`) groups hits per file with a preview of
   each line and supports replace across files with a diff preview. The editor
   highlights the active bracket pair (`editor.guides.highlightActiveBracketPair`)
   and draws indent guides (`editor.guides.indentation`). Caesium now has a
   matching bracket highlight and indent guides, both drawn over the editor
   without touching the bundled TextEditor widget.
3. **VS Code docs, auto-closing brackets** (same page). Auto-closing brackets
   and quotes would need a change inside the fetched TextEditor widget, so it
   stays open.
4. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. The supported
   feature list still marks Folding Range, Go To Type Definition, Document
   Link and Semantic Tokens as done; those stay open in Caesium.
5. **Potassium** <https://www.potassium.pro/>. Multi-instance picker and
   purchase guard are still open.
6. **Decompiler gaps.** A sandbox run of the gap cases showed the decompiler
   already produces valid Luau for `(a and b) or (c and d)` (as nested `if`s
   or De Morgan form), calls in conditions, `next, t` and `t` generic-for
   iterators. Luau has no `goto` statement, so that gap note was wrong. The
   remaining difference is cosmetic (double parentheses in `local ok = (a and
   b or ((c and d)))`), not a wrong result.

## What changed

- `src/common/workspace_search.hpp/.cpp`: new `wsearch::summarize(result)`
  prints `3 matches in 2 files` / `1 match in 1 file` / `no matches` (with
  `(first N shown)` when the scan was cut) and `wsearch::replace_all(files,
  query, replacement, match_case)` returns the new text and count for every
  file that changed plus the total. It reuses `replace::replace_all`.
- `src/common/brackets.hpp/.cpp`: new `brackets::highlight(text, cursor)`
  returns the bracket at or before the cursor and its partner (`found`,
  `matched`, `from`, `to`, `forward`); a bracket inside a string or comment is
  not highlighted and a lone bracket comes back with `matched = false`.
- `src/common/indent_guides.hpp/.cpp`: new `guides::for_text(text, tab_size,
  indent_width, max_levels)` lists every non-blank indented line with the
  number of guide columns it draws (tabs advance to the next tab stop, levels
  capped).
- `src/ui/search_scope.hpp`: one table of every label the find and replace
  modals show for the open-tabs scope and the workspace-files scope.
- `src/ui/app_editor.cpp`: `tab_search_sources` and `load_workspace_search_files`
  read the workspace scripts once per open; `open_workspace_search` and
  `open_workspace_replace` open the modal on the workspace scope; the modal
  gains `open tabs` / `workspace files` chips, a scope-aware title, hints,
  empty state and footer; `jump_to_tab_match` opens the file in a tab and
  jumps to the line and column; `apply_tab_replace` writes the changed files
  with `paths::write_text`, keeps open tabs in sync (unsaved edits get the
  same replacement and stay dirty), rebuilds the Problems view, toasts
  `replaced N matches in M files` and records the change in the edit history.
  `draw_editor_diags` draws the indent guides and the bracket highlight box
  (accent for a matched pair, warning for a lone bracket).
- `src/ui/app.cpp/.hpp`: `indent_guides_` setting (saved as `indent_guides`,
  on by default), `toggle_indent_guides`, a settings row, the replace preview
  modal uses the scope labels, and the new `preview_workspace_search`,
  `preview_workspace_replace_preview`, `preview_brackets` and
  `preview_indent_guides` captures.
- `src/ui/app_palette.cpp`: palette entries and Ctrl+K commands for `find in
  workspace files`, `replace in workspace files` and `toggle indent guides`;
  the Ctrl+K list now also has `find in all tabs` and `replace in all tabs`,
  and the commands that had no handler in `command_activate` (`goto
  declaration`, `find references`, `workspace symbols`, `call hierarchy`,
  `rename symbol`) now run.
- `src/ui/look.cpp`: the shortcuts sheet names the workspace files scope.
- `src/ui/main.cpp`: new `-wsearch`, `-wreplace`, `-brackets` and `-guides`
  captures at six sizes.
- `tests/test_common.cpp`: `brackets_highlight_marks_pair_and_lone_bracket`,
  `workspace_search_summarize_and_replace` and `indent_guides_count_levels`
  (100 total).
- `tests/test_portable.cpp`: `workspace_search_replaces_across_files` and
  `indent_guides_skip_blank_and_flat_lines` (57 total).
- `tests/test_ui_fx.cpp`: `search_scope_labels_cover_both_scopes` (179 total).

## What is still open

- `DeprecatedApi` (22) from the Luau list: the public API dump has no
  deprecated flags.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Auto-closing brackets and quotes (needs a change inside the fetched
  TextEditor widget).
- Go To Type Definition, Document Link and Semantic Tokens from the Luau LSP
  list.
- Multi-instance picker and purchase guard from the Potassium list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler cosmetics: `local ok = (a and b) or (c and d)` prints with double
  parentheses; the result is already valid Luau.
