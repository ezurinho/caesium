# Round 0.112.0 - Problems view: live lint, filters, quick fix and F8

Date: 2026-12-23. Scope: the Problems modal from 0.102.0 only listed the
warnings and errors already in the output log, so a script had to be run
before a lint warning showed up, the rows had no filter or search, clicking a
row jumped in the active tab only, and there was no quick fix inside the
panel. This round turns it into a real Problems view with live checks on every
open tab, more lints, jump to the right tab and line, a quick fix, F8
stepping, and a clean render set.

## Sources checked

1. **Luau lints** <https://luau.org/lint/>. The list of lints Luau ships and
   the wording of the rules this round implements: `LocalUnused` (7) "Variable
   'y' is never used; prefix with '_' to silence", `FunctionUnused` (8)
   "Function 'bar' is never used; prefix with '_' to silence", and
   `UnreachableCode` (12) for code after a return or break that can never run.
   The `_` prefix convention is the one Luau uses to silence both unused
   warnings, so the new checks accept it too. Other lints on the page
   (`UnknownGlobal`, `LocalShadow`, `UnknownType`, `UnbalancedAssignment`, ...)
   need a full parser and type checker, so they stay open.
2. **VS Code - Code Navigation (errors and warnings, Code Actions)**
   <https://code.visualstudio.com/docs/editing/editingevolved>. VS Code
   shows the Problems panel with `Ctrl+Shift+M` (the same chord this round
   adds), loops through errors and warnings with `F8` / `Shift+F8` (this
   round adds `F8` / `Shift+F8`), and offers Code Actions ("Quick Fixes") on
   the diagnostics: the per-row `fix` button for deprecated calls follows
   that idea.
3. **Roblox Studio Script Editor**
   <https://create.roblox.com/docs/studio/script-editor>. Roblox's editor
   gives real-time feedback through Script Analysis diagnostics and lets
   Ctrl+click jump to a declaration; the live lint pass on every open tab
   follows the same idea (feedback before pressing run).
4. **Rive Debug Panel** <https://rive.app/docs/scripting/debugging/debug-panel>.
   Rive pairs a Console tab with a Problems tab in the same panel; Caesium
   keeps one Problems view that merges the output errors with the live tab
   checks and drops a run lint line while the live row for it is shown.
5. **Previous round's render list** (`src/ui/main.cpp`, `docs/renders/`). The
   `-toasts` and `-wcpop` renders in 0.111.0 still showed the Problems modal
   from the capture before them because `preview_toasts` and
   `preview_wc_popover` never closed it. Both now close the modal, and
   `-problems-errors` is a new capture on the errors-only chip.

## What changed

- `src/common/lint.hpp/.cpp`: `LintKind` (`Deprecated`, `LongLine`,
  `UnusedLocal`, `Unreachable`), `LintResult::unused` and `unreachable`
  counters, the token walk for `local` declarations (multi-name lists, typed
  locals, `<const>` attributes, `local function`, member access excluded),
  and the line walk for statements after `return <value>` or `break`.
- `src/ui/problems_model.hpp`: pure logic for the view - reference parsing
  (`script.lua:9:`, `C:\scripts\farm.lua:21:`, `line 3:`, plain `:N`),
  editor rows, output rows, dedupe, sort, filter by severity and search
  query, counts, clipboard text, F8 index stepping, and tab matching by file
  name.
- `src/ui/app.cpp/.hpp`, `app_editor.cpp`, `app_palette.cpp`, `look.cpp`,
  `main.cpp`: the rebuilt modal (chips, search, rows, fix button, jump,
  narrow layout), `open_problems` / `toggle_problems` / `rebuild_problems` /
  `problem_step` / `fix_deprecated_tab`, palette and Ctrl+K entries, `F8`,
  `Ctrl+Shift+M`, the sidebar tile badge, the shortcuts table rows, the new
  `-problems-errors` capture, and the modal leak fix for the toast renders.
- `tests/test_common.cpp`, `tests/test_ui_fx.cpp`: 4 new lint tests (existing
  lint fixtures use `_` names or use their locals so the old checks assert
  the same lines) and 4 new problems model tests.

## What is still open

- Quick fixes for checks other than deprecated globals (for example removing
  a prefix `_` on an unused local is not offered).
- Lints that need a real parse or type information: unknown globals, local
  shadowing, type mismatches, duplicate conditions, unbalanced assignments.
- Problems per tab in the editor gutter (the modal lists every tab; only the
  errors reported by a run draw error markers today).
