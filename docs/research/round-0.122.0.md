# Round 0.122.0 - Go to type definition, require links and whole word search

Date: 2026-12-23. Scope: 0.121.0 added find in workspace files, bracket
highlight and indent guides. The editor could jump to a declaration and list
references, but it could not show the type of a symbol or open the file behind
a `require("...")` call. The find bar and the Find modal had no whole word
toggle. This round adds those three features and fixes the Ctrl+K command
chain that hit the MSVC block nesting limit.

## Sources checked

1. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. The supported
   feature list marks Go To Type Definition and Document Link as done. Caesium
   now has both: `Alt+F12` jumps to the type alias or opens the class members
   of a Roblox class, and `Ctrl+Click` on a `require("...")` string opens the
   target file. Semantic Tokens and Folding Range stay open.
2. **Luau require-by-string RFC** <https://rfcs.luau.org/new-require-by-string-semantics.html>.
   The RFC defines `./` and `../` relative to the requiring file, `@self/`
   from the file's folder, `@game/` from the root, a leading `/` from the
   root, and bare paths from the file's folder. Resolution tries the exact
   path, then `.luau`, `.lua`, `/init.luau` and `/init.lua`. Caesium's
   `reqlinks::resolve` follows that order, adds a case-insensitive fallback
   for Windows file names, and reports a missing target instead of guessing.
3. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   The Find and Replace widget supports matching case, whole word and regular
   expressions. Caesium's find bar and Find modal now have a `W` whole word
   chip; a match must not touch a letter, digit or underscore on either side.
4. **VS Code docs, Basic editing** <https://code.visualstudio.com/docs/editing/codebasics>.
   Search across files supports whole word matching, and Go to Type Definition
   (`Alt+F12` in some keymaps) opens the type of the symbol under the cursor.
   Caesium uses `Alt+F12` for the same action.
5. **Roblox API dump.** The class members for the type definition modal come
   from the same `roblox_api` table that completion and signature help use
   (978 classes, 7,335 members, 682 enums), so the modal lists real properties,
   functions, events and callbacks with their types.
6. **Potassium** <https://www.potassium.pro/>. Multi-instance picker and
   purchase guard are still open.
7. **Auto-closing brackets.** Already in Caesium since an earlier round
   (`editops::auto_pair`, `pair_backspace`, `auto_indent` in
   `App::apply_typing_helpers`), so it is not a gap.

## What changed

- `src/common/type_defs.hpp/.cpp`: new `typedefs::is_builtin(name)` (the Luau
  builtin type names), `typedefs::aliases(text)` (every `type Name = ...` and
  `export type Name = ...` with line, column and trimmed preview),
  `typedefs::type_at(text, offset)` (explicit annotations on locals,
  parameters and return types, the Roblox class hints from
  `complete::type_hints`, and a simple inference from the right side of `=`
  for strings, numbers, booleans, tables, functions, comparisons, `game`,
  `workspace`, `script` and common calls) and `typedefs::resolve(text, offset)`
  (adds the alias lookup and the builtin flag).
- `src/common/require_links.hpp/.cpp`: new `reqlinks::normalize_path`,
  `reqlinks::resolve(raw, file, files)` and `reqlinks::scan(text, file, files)`.
  The scanner skips comments, long strings and other strings, finds
  `require("...")` and `require "..."`, ignores `obj.require(...)`, and
  returns each link with line, column, byte span, raw text, workspace-relative
  target and whether the target exists.
- `src/common/replace.hpp/.cpp`: `count_matches`, `replace_all`,
  `replace_next` and `preview` take `whole_word` (default false); a match must
  not touch a letter, digit or underscore on either side, and `replace_next`
  skips non-boundary hits and wraps to the first whole word.
- `src/common/search.hpp/.cpp`: `find_all` and `preview_replace` take
  `whole_word`; `src/common/workspace_search.hpp/.cpp`: `replace_all` takes
  `whole_word`.
- `src/ui/app_editor.cpp`: `goto_type_definition` resolves the symbol under
  the cursor; an alias in the active tab or another open tab jumps to the
  alias line, a Roblox class or enum opens the `Type definition` modal with a
  filter box and rows for properties, functions, events and callbacks, a
  builtin or unknown type shows a toast. `open_require_links` and
  `draw_require_links_modal` list every require in the tab with `line:col`,
  the raw string, the resolved target and a found or missing badge; clicking a
  row opens the file or toasts `file not found`. `open_require_at` opens the
  target file on `Ctrl+Click` on a require string. `draw_editor_diags` draws a
  thin underline under every require string (accent when the file exists,
  warning when it is missing). The find bar and the Find modal get a `W` chip
  for whole word, and the replace preview and apply paths pass the flag.
- `src/ui/app.cpp/.hpp`: `Alt+F12` calls `goto_type_definition`, `Ctrl+Click`
  tries `open_require_at` before `goto_declaration_at`, Escape closes the two
  new modals, the modal dim list and draw calls include them, and the new
  `preview_type_defs` and `preview_require_links` captures.
- `src/ui/app_palette.cpp`: palette entries and Ctrl+K commands for `go to
  type definition` and `require links...`; the long `palette_activate` chain
  is split into `palette_activate` and `palette_activate_more` (and a
  duplicated block is removed) so MSVC no longer hits C1061.
- `src/ui/look.cpp`: the shortcuts sheet names `Alt+F12` and the require
  open on `Ctrl+Click`.
- `src/ui/main.cpp`: new `-typedefs` and `-requirelinks` captures at six sizes.
- `tests/test_common.cpp`: `type_defs_resolve_alias_class_and_builtin`,
  `require_links_resolve_and_scan` and `whole_word_search_and_replace`
  (103 total).
- `tests/test_portable.cpp`: `type_defs_and_require_links_portable` (58 total).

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
