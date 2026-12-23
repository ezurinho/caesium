# Round 0.114.0 - Symbol navigation: go to declaration, find references and rename

Date: 2026-12-23. Scope: the editor could find text, jump to a line and list
functions, but it could not answer "where is this local declared?", "where is
this function used?" or "rename this variable". This round adds go to
declaration, find references and rename symbol for the active tab.

## Sources checked

1. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   Studio's code navigation lets you jump to the declaration of a function or
   variable by holding Ctrl and clicking the call (or right-click, Go to
   Declaration), and its scripting QoL notes list Rename Document Symbols and
   Go To Declaration for built-ins. The Ctrl+Click path and the rename box
   follow those ideas.
2. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp/>. Its supported
   feature list includes Go To Definition, Find References and Rename next to
   diagnostics, completion and hover; this round covers the three navigation
   features that fit the bundled editor without a full type checker.
3. **VS Code - Code Navigation** <https://code.visualstudio.com/docs/editing/editingevolved>.
   VS Code binds Go to Definition to `F12`, Find All References to `Shift+F12`
   and Rename Symbol to `F2`. `F2` is the next-bookmark key in Caesium, so
   rename uses `Ctrl+F12` and the shortcuts sheet says so.
4. **Potassium** <https://potassium.pro/>. Its Smart Editor list (autocomplete,
   problems underlined, status bar count, bracket colours, folding, minimap,
   sticky scroll) has no symbol navigation; the editor gaps left there are
   folding and full sticky scroll.

## What changed

- `src/common/symbols.hpp/.cpp`: tokenizer that skips comments and strings and
  tracks block depth, declaration scan (locals, local functions, functions,
  methods, parameters, for loop variables), `declaration_at`,
  `references_of`, `rename_symbol` and `valid_identifier`.
- `src/ui/problems_model.hpp`: `problem_byte_at_column`, the inverse of
  `problem_visual_column`, used to turn a Ctrl+Click into a byte offset.
- `src/ui/app.hpp/.cpp`, `app_editor.cpp`, `app_palette.cpp`, `look.cpp`,
  `main.cpp`: `goto_declaration`, `goto_declaration_at`,
  `editor_offset_at_mouse`, `find_references`, `open_symbol_rename`,
  `draw_references_modal`, `draw_symbol_rename_modal`, the `F12` /
  `Shift+F12` / `Ctrl+F12` keys, palette and Ctrl+K entries, shortcut rows,
  the new `-references` and `-rename-symbol` captures.
- `tests/test_common.cpp`, `tests/test_ui_fx.cpp`: 4 new symbol tests and the
  `problem_byte_at_column` checks.

## What is still open

- Folding and full sticky scroll in the editor (need a custom editor layer).
- Cross-file navigation: references and rename work inside the active tab
  only, since tabs are separate files without a project index.
- Rename of a member function renames every `.name` / `:name` in the tab, not
  only the calls on the same table.
- Lints that need a real parse or type information: unknown globals, local
  shadowing, type mismatches, duplicate conditions, unbalanced assignments.
