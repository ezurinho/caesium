# Round 0.120.0 - Workspace symbols, call hierarchy and streamer mode

Date: 2026-12-23. Scope: 0.119.0 finished the Luau lint list except
`DeprecatedApi` and added inlay hints. The editor still had no way to search
symbols across tabs, no call hierarchy, and no streamer mode for hiding the
user name and file paths. This round adds those three features.

## Sources checked

1. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp>. The supported
   feature list now marks Workspace Symbols, Call Hierarchy, Folding Range,
   Go To Type Definition, Document Link, Color Provider, Semantic Tokens,
   Code Actions and Inlay Hints as done. Workspace symbols and call hierarchy
   are now in Caesium; folding, go to type definition, document link and
   semantic tokens are still open.
2. **VS Code docs** <https://code.visualstudio.com/docs/editor/editingevolving>.
   The UX model: workspace symbols search every symbol in the open workspace
   from one box (`Ctrl+T`), and call hierarchy (`Shift+Alt+H`) shows incoming
   callers and outgoing calls as clickable rows.
3. **Potassium** <https://www.potassium.pro/>. Quality of Life list: streamer
   mode blurs the user name and file paths, multi instance and purchase guard
   are still open. Streamer mode is now a setting, a palette entry and a
   Ctrl+K command.
4. **Roblox Studio Script Editor** <https://create.roblox.com/docs/studio/script-editor>.
   Script Analysis, Find All / Replace All, Go to definition, Rename and the
   autocomplete list are covered; code folding is still open.
5. **Luau Lints** <https://luau.org/lint/>. All 28 rules except
   `DeprecatedApi` (22) are in the linter. The public API dumps
   (MaximumADHD/Roblox-Client-Tracker and the official
   `setup.rbxcdn.com/<version>-API-Dump.json`) have no `Deprecated` fields on
   classes or members (0 found), so `DeprecatedApi` stays open until a
   deprecation source is bundled.

## What changed

- `src/common/workspace_symbols.hpp/.cpp`: new `wsym::collect(tabs)` scans
  every tab with `symbols::tokenize` for functions (`function f`,
  `function M.f`, `function obj:method`), local functions, locals (including
  `local a, b`, `<const>` and `: Type` annotations) and `for` loop names, with
  line, column, kind and a line preview. `wsym::filter(all, query)` ranks
  case-insensitive matches: prefix first, then word start, then substring.
  `wsym::status_line(shown, total, tabs)` prints `N of M symbols in K tabs`.
- `src/common/call_hierarchy.hpp/.cpp`: new
  `callhier::for_symbol(tabs, active_tab, offset)` finds the symbol under the
  cursor (`symbols::declaration_at`, falling back to the token at the offset),
  walks every tab with a block stack to list the callers of the name (with the
  enclosing function name and `top level` for module code) and scans the
  function body in the active tab for the calls it makes. Declarations are
  not counted as calls, and duplicate rows are dropped.
- `src/common/streamer.hpp/.cpp`: new `streamer::mask_text(text, user)` and
  `streamer::mask_path(path, user)` replace `<drive>:\Users\<name>` with `~`
  and any remaining user name (case-insensitive) with `user`.
- `src/ui/app_editor.cpp`: `open_workspace_symbols` and
  `draw_workspace_symbols_modal` (search box, Up/Down, Enter, click to jump to
  the tab, line and column), `open_call_hierarchy` and
  `draw_call_hierarchy_modal` (callers and calls sections, click to jump),
  and the `preview_workspace_symbols`, `preview_call_hierarchy` and
  `preview_streamer` captures.
- `src/ui/app.cpp/.hpp`: `streamer_mode_` setting (saved as `streamer_mode`),
  `user_name_` read from `USERNAME` at start, `toggle_streamer_mode`,
  `shown_text` / `shown_path`, a settings row, the modal dim list, Escape
  handling for the two new modals, `Ctrl+Shift+P` for workspace symbols and
  `Shift+Alt+H` for call hierarchy, and masked activity log rows and copy.
- `src/ui/app_palette.cpp`: palette entries and Ctrl+K commands for
  `workspace symbols...`, `call hierarchy` and `toggle streamer mode`; recent
  file paths and copied output are masked when streamer mode is on.
- `src/ui/look.cpp`: console lines, toasts and copied output are masked when
  streamer mode is on; the shortcuts sheet lists `Ctrl+Shift+P` and
  `Shift+Alt+H`.
- `src/ui/main.cpp`: new `-wsym`, `-callhier` and `-streamer` captures at six
  sizes.
- `tests/test_common.cpp`: `workspace_symbols_collect_and_filter`,
  `call_hierarchy_finds_callers_and_callees` and
  `streamer_masks_user_and_profile_paths` (97 total).

## What is still open

- `DeprecatedApi` (22) from the Luau list: the public API dump has no
  deprecated flags.
- Folding in the editor (needs a custom editor layer; the bundled TextEditor
  is fetched at build time).
- Go To Type Definition, Document Link and Semantic Tokens from the Luau LSP
  list.
- Multi-instance picker and purchase guard from the Potassium list.
- Instance explorer property reads and a live-client check of the layout.
- Decompiler gaps: mixed `(a and b) or (c and d)` with calls, `goto`, and
  unusual generic-for iterators.
