# Round 0.123.0 - Regex search, occurrence highlight and todos

Date: 2026-12-23. Scope: 0.122.0 added go to type definition, require links
and whole word search. The find bar and the Find modal had match case and
whole word chips but no regular expression mode, the editor did not highlight
the other uses of the symbol under the cursor, and TODO-style comments were
only visible by reading every script. This round adds those three features.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>
   (read through the Obscura headless browser and the page markdown). The
   Find/Replace widget supports matching case, matching the whole word and
   searching by regular expressions; the Find All / Replace All window does
   the same across scripts. Caesium's find bar and Find modal now have a `.*`
   chip for regular expressions, next to `Aa` and `W`.
2. **VS Code docs, Basic editing** <https://code.visualstudio.com/docs/editing/codebasics>.
   The Find control has Match Case, Match Whole Word and Regular Expression
   options, and Search across files supports regular expression searching.
   VS Code also highlights the other occurrences of the symbol under the
   cursor (`editor.occurrencesHighlight`). Caesium now draws a soft accent
   wash on every occurrence of the symbol under the cursor, with an
   `occurrence_highlight` setting.
3. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. The supported
   feature list marks Document Highlight and Selection Range as "not
   necessary - editor highlighting is sufficient", which is the editor's own
   job. Caesium's occurrence highlight covers that. Semantic Tokens and
   Folding Range stay open.
4. **VS Code snippets** <https://code.visualstudio.com/docs/editing/userdefinedsnippets>.
   Snippets are templates inserted from the command palette or IntelliSense.
   Caesium's completion already offers Luau snippets (`for loop`, `if block`,
   `function`, `task.spawn`, `pcall` and more), so no separate picker was
   added.
5. **Potassium** <https://www.potassium.pro/>. Multi-instance picker and
   purchase guard are still open.
6. **Regex engine.** `std::regex` with ECMAScript syntax (the C++ standard
   library, no new dependency). Replacement text supports `$1`..`$9`, `$&`
   and `$$`. A bad pattern compiles to a short error message shown in the
   find status line instead of crashing or silently matching nothing.

## What changed

- `src/common/regex.hpp/.cpp`: new `rx::valid(pattern, error)` and
  `rx::find(text, pattern, replacement, match_case)` returning every
  non-empty match with byte offset, length and the expanded replacement;
  bad patterns come back with `ok=false` and a short message.
- `src/common/replace.hpp/.cpp`: `count_matches`, `replace_all`,
  `replace_next` and `preview` take `regex` (default false); new
  `replace::find_next(text, cursor, needle, match_case, whole_word, regex,
  backwards)` returns the next or previous match with wrap-around, so the
  find bar and the tests share one search path.
- `src/common/search.hpp/.cpp`: `find_all` and `preview_replace` take
  `regex`; the regex path scans each source once and reports line, column and
  length per match.
- `src/common/workspace_search.hpp/.cpp`: `replace_all` takes `regex`.
- `src/common/occurrences.hpp/.cpp`: new `occurrences::at(text, offset)`
  returns the declaration and every use of the symbol under the cursor as
  line, column and length spans (capped at 200).
- `src/common/todos.hpp/.cpp`: new `todos::scan(text, file)` finds TODO,
  FIXME, HACK, NOTE, BUG and XXX tags inside comments (strings and long
  strings skipped, one item per comment with the first tag), plus
  `todos::filter(items, query)` and `todos::summarize(items, files)`.
- `src/ui/app_editor.cpp`: `.*` chip in the find bar and the Find modal,
  bad pattern status, regex passed to every search, replace and preview
  path; `find_next` now calls `replace::find_next`; occurrence wash drawn in
  `draw_editor_diags` with a cache keyed by text hash and cursor; new
  `open_todos`, `refresh_todos`, `draw_todos_modal`, `jump_to_todo` and
  `todo_sources` with `open tabs` / `workspace files` chips, filter, tag
  colors and click or Enter to jump; new `preview_regex`,
  `preview_occurrences` and `preview_todos` captures.
- `src/ui/app.cpp/.hpp`: `occurrence_highlight_` setting (saved as
  `occurrence_highlight`, on by default), settings row,
  `toggle_occurrence_highlight`, todos modal in the dim list, draw calls and
  Escape handling, replace preview passes the regex flag and names it.
- `src/ui/app_palette.cpp`: palette entries and Ctrl+K commands for
  `toggle occurrence highlight` and `todos...`.
- `src/ui/main.cpp`: new `-regex`, `-occurrences` and `-todos` captures at
  six sizes.
- `tests/test_common.cpp`: `regex_search_and_replace`,
  `occurrence_spans_for_symbol` and `todos_scan_filter_and_summarize`
  (106 total).
- `tests/test_portable.cpp`: `regex_occurrences_and_todos_portable`
  (59 total).

## What is still open

- `DeprecatedApi` (22) from the Luau list: the public API dump has no
  deprecated flags.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Semantic Tokens from the Luau LSP list.
- Multi-instance picker and purchase guard from the Potassium list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler cosmetics: `local ok = (a and b) or (c and d)` prints with double
  parentheses; the result is already valid Luau.
