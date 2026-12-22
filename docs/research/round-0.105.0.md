# Round 0.105.0 - Editor helpers: quick fix, breadcrumbs, color swatches

Date: 2026-12-22. Scope: round 2 improvements for the workspace editor. No live
Roblox client was driven by this machine; everything here is checked by the
test suites, the local build and the hidden `--render` captures.

## Sources checked

1. **Script Editor | Roblox Creator Hub** <https://create.roblox.com/docs/studio/script-editor>
   The Studio editor lists find and replace with match case, whole word and
   regular expressions, multi-cursor editing, go to declaration, a function
   filter, script analysis diagnostics and autocomplete. It is the reference
   for what Roblox scripters already expect from an editor.
2. **Code: a Luau editor for Studio and your game** (DevForum, 2026-11-30)
   <https://devforum.roblox.com/t/code-a-luau-editor-for-studio-and-your-game-with-live-type-checking-and-stylua/5010603>
   Lists the editor features people ask for: sticky scroll, breadcrumbs above
   the code showing the function the caret is in, a minimap, indent guides,
   bracket pair colors, color swatches on every `Color3` call with a picker,
   multiple cursors, show whitespace, column ruler and close brackets/quotes.
3. **Color3 | Roblox Creator Hub** <https://create.roblox.com/docs/reference/engine/datatypes/Color3>
   `Color3.new(red, green, blue)` takes components in 0..1.
   `Color3.fromRGB(red, green, blue)` takes 0..255 bytes.
   `Color3.fromHSV(hue, saturation, value)` takes all three in 0..1; hue wraps
   around (0 and 1 are both red, 1/3 is green, 2/3 is blue).
   `Color3.fromHex(hex)` takes a three- or six-character hex string with an
   optional `#`, case insensitive (`#FA0` equals `#FFAA00`).
4. **Strings | Roblox Creator Hub** <https://create.roblox.com/docs/luau/strings>
   and **Luau syntax** <https://luau.org/syntax/>
   Luau string interpolation uses backtick strings: `` `Hello {world}!` ``.
   Backtick strings can span lines and use `\` escapes, so the linter must
   skip them like any other string literal.
5. **Wave** <https://getwave.gg/>, **Potassium** <https://www.potassium.pro/>,
   **Xeno** <https://www.xeno.now/> and the ExecutorLib directory
   <https://executor-library.com/executors> (re-checked 2026-12-22)
   The paid workspaces sell a full editor (autocomplete, problems, bracket
   colors, folding, minimap) next to the executor. Caesium already has
   completion, lint, formatter, outline, sticky scroll and tab diff; the gaps
   this round closes are quick fixes for lint findings, block breadcrumbs and
   color swatches.

## What changed

- **Quick fix for deprecated calls.** `lint::fix_deprecated` rewrites every
  bare `wait(`, `spawn(` and `delay(` call the linter reports to `task.wait(`,
  `task.spawn(` and `task.delay(`. The linter and the fix share one finder
  (`find_deprecated` in `src/common/lint.cpp`), so the count always matches
  the findings. The old statement-start check was dropped: `return wait(1)`,
  `print(wait(1))` and `if wait(1) then` are real calls and are now flagged
  and fixed. Definitions (`function wait(`), members (`task.wait(`, `obj:wait(`)
  and longer identifiers (`my_wait(`) stay untouched. The linter now also
  skips backtick interpolated strings, including multi-line ones. The palette
  (Ctrl+P and Ctrl+K) and the editor context menu gain `fix deprecated calls`;
  the result lands in the edit history so `repeat` runs it again.
- **Breadcrumbs above the editor.** `common/breadcrumb.hpp` walks the script
  with a small block scanner (function, if, for, while, do, repeat; `end` and
  `until` close; `else`/`elseif` keep the same block; strings, comments, long
  brackets and one-line `if ... then ... else ...` expressions are skipped)
  and returns the chain of headers that hold the cursor. The editor draws the
  chain as a slim clickable bar above the first line; clicking a crumb jumps
  to its opener line. The sticky header shifts down by the bar height so the
  two never overlap. The sticky header itself now also recognizes `repeat`
  and standalone `do` openers, as its comment already promised.
- **Color3 swatches.** `common/colors.cpp` scans a script for
  `Color3.fromRGB`, `Color3.new`, `Color3.fromHSV` and `Color3.fromHex`
  literals outside comments and strings, with literal arguments only. The
  palette gains `colors in file...`: a modal lists each color with a swatch,
  its `#RRGGBB` hex, the line and column, and the literal text; a row click
  jumps to the line and the `copy` button puts the hex on the clipboard. The
  status bar shows a small swatch chip with the hex while the cursor line
  holds a color; clicking the chip copies the hex.
- **Replace preview is linear.** `replace::preview` rescanned the text from
  byte 0 for every match to find its line number, which is O(n*m) on a big
  file with many matches. The line counter now walks forward with the matches,
  so the preview stays linear; a 20,000-line test covers the line numbers.

## Tests

- `test-common` 55/55: new `lint_flags_deprecated_calls_inside_expressions`,
  `lint_skips_backtick_strings`, `fix_deprecated_rewrites_only_real_calls`.
- `test-portable` 50/50: new `breadcrumb_path_follows_nested_blocks`,
  `breadcrumb_skips_strings_comments_and_expressions`,
  `breadcrumb_join_caps_long_chains`, `colors_scan_finds_color3_literals`,
  `colors_scan_skips_comments_strings_and_code_args`,
  `replace_preview_stays_linear_on_big_files`,
  `sticky_header_detects_repeat_and_do`.
- `test-ui` 167/167, `test-core-e2e` 1/1, `test-inject` 34/34,
  `test-update` 3/3, ctest 6/6.
- `caesium.exe --render` (hidden window): 384 captures at six sizes, 0
  failures, including the new `-colors` and `-crumbs` shots.

## Limits

- Color swatches cover `Color3` literals with plain number or hex arguments.
  `BrickColor.new("Name")`, variables and arithmetic (`Color3.fromRGB(255/2, 0, 0)`)
  are not shown.
- Breadcrumbs use a line scanner, not a full Luau parser: a block opened and
  closed inside one line is handled, but a `function` keyword split across
  lines or a multi-line `if` expression is not.
- The quick fix only rewrites the three deprecated globals the linter knows
  (`wait`, `spawn`, `delay`). `wait (1)` with a space before the paren is not
  matched, same as the linter.
