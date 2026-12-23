# Round 0.108.0 - Editor minimap and bracket pair colors

Date: 2026-12-23. Scope: close the two editor gaps that the paid script
workspaces advertise and Caesium did not have yet: a minimap and bracket pair
colorization. Code folding was checked and left for a later round.

## Sources checked

1. **Potassium** <https://www.potassium.pro/> - the feature list names "Bracket
   colours, folding, minimap and sticky scroll" as editor features. Caesium
   already had a sticky header (0.99.0) and bracket matching on Ctrl+B; the
   minimap and the bracket colors were missing.
2. **Real Executor changelog** <https://realexecutor.com/changelog.html> - the
   editor entries mention a minimap on the side, bracket pair colorization and
   match brackets as separate items. This matches the Potassium list: people
   expect both the map and colored pairs from a script editor.
3. **Velocity** <https://velocityexecutor.app/>, **Solara**
   <https://bobuxbot.com/tools/solara/> and **Codex**
   <https://bobuxbot.com/tools/codex/> - the common feature lists cover
   auto-execute, multi-instance, script hub and a fast tabbed editor. Caesium
   already has the script hub, auto-execute, the palette, tabs, bookmarks,
   breadcrumbs and the Luau sandbox, so the editor look was the gap this round
   could close without touching the sandbox.
4. **ImGuiColorTextEdit** (the editor widget in `build/deps`, pinned commit
   ca2f9f14) - `TextEditor::LanguageDefinition` carries an `mTokenize`
   callback `(in_begin, in_end, out_begin, out_end, paletteIndex)`. When it is
   set, `ColorizeRange` asks the callback for every token on a line instead of
   running the regex list, and `ColorizeInternal` still marks single-line and
   multi-line comments so `GetGlyphColor` keeps comment colors on top. That
   made a depth-aware bracket tokenizer possible without patching the
   dependency. The widget itself draws one row per line and has no fold
   hooks, so folding would need a patch of the dependency: left out.
5. **VS Code minimap behavior** (the usual reference for a code minimap) -
   the map is a thin strip on the right with a marker row per line, a box for
   the visible area, and click or drag to scroll. Caesium follows the same
   idea with bars instead of tiny glyphs, which keeps the draw cost to one
   quad per line.

## What changed

### Minimap (`src/common/minimap.hpp/.cpp` + `src/ui/app.cpp`, `src/ui/app_editor.cpp`)

- `minimap::layout(line_count, height, max_row)`: when a line gets at least
  1 px, rows are `min(height / lines, max_row)` tall with step 1 (the UI caps
  rows at 6 px); when the file is too long for 1 px rows, rows drop to 1 px
  and sample lines with `step = ceil(1 / per_line)` so the whole file always
  fits.
- `minimap::line_at(y, layout, line_count)`: maps a click y to a source line,
  clamped to the file. `minimap::viewport(scroll_y, editor_height, line_height,
  line_count)`: the visible line range used for the viewport box.
- `minimap::bar(line, max_width, char_width)`: offset from the indentation
  (capped at 45 % of the width), width from the trimmed length (at least 2 px,
  at most the remaining room). Blank lines draw nothing.
- `minimap::line_class(line)`: 0 plain, 1 comment (`--`), 2 string (a quote on
  the line), 3 keyword (first word is a Lua keyword).
- The editor is rendered with a smaller width when the map is on, then the
  map child is placed with `SameLine`. The viewport box reads the editor
  child window scroll and inner height through `imgui_internal.h`. A click or
  drag on the map sets the cursor to that line and focuses the editor child.
- The map hides when the editor area is under about 460 px wide and on the
  welcome panel. `Ctrl+Alt+M`, the settings row, and the palette commands
  `toggle minimap` / `toggle minimap on|off` flip it; the state is saved in
  `settings.json` as `"minimap"` (default on).

### Bracket pair colors (`src/common/luau_tokens.hpp/.cpp` + `src/ui/theme.cpp`)

- `luau_tokens::next(begin, end, depth)` reads one token from a line: spaces
  (Default), `--` to end of line (Comment), `"..."` and `'...'` with escapes,
  `[[...]]` and `[=[...]=]` long brackets (String), hex / decimal / exponent
  numbers (Number), names (Identifier), brackets and other punctuation.
  Openers take the current depth and raise it; closers lower it first and take
  the new depth, so a pair shares one level. `depth` is reset by the caller at
  each line start.
- `theme.cpp` sets `mTokenize` on a copy of `LanguageDefinition::Lua()`. The
  callback resets the depth when `in_begin` is not the previous token end (a
  new line starts with a fresh buffer), maps the token kind to a palette
  index and maps bracket depth to four colors: Punctuation, Keyword, String,
  Number (depth mod 4).

### Tests and renders

- `test-portable`: new `minimap_layout_fits_short_and_long_files`,
  `minimap_viewport_and_bars`, `luau_tokens_reads_names_strings_numbers_and_brackets`
  (53/53 with the rest).
- New hidden renders: `-minimap` (a 114-line script scrolled to the middle, so
  the viewport box shows) and `-minimap-off` (full width editor).

## Not done this round

- Code folding: needs fold state and hidden-row handling inside the editor
  widget. The widget draws one row per line and has no fold hook, so this
  would mean patching or vendoring the dependency. Left for a later round with
  a proper plan.
- Word wrap: the toggle is still a saved preference only. The same widget
  draws one row per line and has no wrap mode; real wrapping also needs a
  widget patch.
