# Round 0.115.0 - More Luau lints: shadowing, duplicates, ranges and comparisons

Date: 2026-12-23. Scope: 0.112.0 to 0.114.0 built the Problems view, live
underlines and symbol navigation, but the linter only knew deprecated calls,
long lines, unused locals, unreachable code and built-in global writes. Luau's
own linter ships a longer list of checks that catch real bugs before a script
runs. This round adds seven of them with exact spans, so the Problems view and
the editor underlines show them like the existing checks.

## Sources checked

1. **Luau lint rules** <https://luau.org/lint/>. The rule list and its short
   descriptions: `LocalShadow` (a local shadows another local in the same
   function or a global used in the script), `DuplicateLocal` (the same name
   twice in one declaration), `DuplicateCondition` (a condition repeated in an
   `if`/`elseif` chain), `MisleadingAndOr` (`and false or` / `and nil or`),
   `ForRange` (a numeric `for` loop that never runs, runs once or has step 0),
   `UnbalancedAssignment` (a different number of names and values, with calls
   and `...` excluded) and `ComparisonPrecedence` (`not x == y` and chained
   comparisons). The messages here are written in simple English and name the
   line or the fix.
2. **Roblox Studio Script Editor**
   <https://create.roblox.com/docs/studio/script-editor>. Studio underlines
   problems in the script editor and lists them in the Script Analysis panel;
   the Problems view and the editor underlines follow the same idea.
3. **Luau LSP** <https://github.com/JohnnyMorganz/luau-lsp/>. Its diagnostics
   come from the Luau analyzer and linter; this round keeps the token-based
   checks that need no type checker so they stay fast and have few false
   positives.
4. **VS Code - Code Navigation** <https://code.visualstudio.com/docs/editing/editingevolved>
   and **Potassium** <https://potassium.pro/>. Their editor lists (problems
   underlined, status bar count, minimap, bracket colours, folding, sticky
   scroll) confirm the editor gaps left after 0.114.0: folding and full sticky
   scroll.

## What changed

- `src/common/lint.hpp`: new `LintKind` values (`LocalShadow`,
  `DuplicateLocal`, `DuplicateCondition`, `MisleadingAndOr`, `ForRange`,
  `Unbalanced`, `ComparisonPrecedence`) and counters on `LintResult`.
- `src/common/lint.cpp`: `mask_source` now takes a marker so `mask_strings`
  leaves one placeholder token per string; the new checks share one
  `symbols::tokenize` pass over the masked code. `analyze_tokens` tracks
  function nesting and if-expression `else` tokens. New checks:
  `add_shadow_and_duplicates`, `add_duplicate_conditions`,
  `add_misleading_and_or`, `add_for_ranges`, `add_unbalanced_assignments`,
  `add_comparison_precedence`.
- `src/ui/app.hpp/.cpp`, `src/ui/main.cpp`: new `preview_lints` and the
  `-lints` capture at six sizes.
- `tests/test_common.cpp`: 6 new lint tests (74 total). `tests/test_ui_fx.cpp`:
  `problems_new_lints_have_no_fix` (174 total).

## What is still open

- Quick fixes for the new checks: `not X == Y` could wrap the comparison in
  parentheses, and a duplicate condition could be removed, but neither is in
  this round; the Problems view shows no `fix` button for them.
- Lints that need a real parse or type information: unknown globals, type
  mismatches, `DuplicateFunction`, `ImportUnused`, `TableOperations`,
  `IntegerParsing` and the rest of the Luau list.
- Local shadowing of a global used in the script is not checked yet; only
  local-to-local shadowing in the same function is.
- Folding and full sticky scroll in the editor (need a custom editor layer).
- Instance explorer property reads and a live-client check of the layout.
- Multi-instance picker and the remaining decompiler gaps.
