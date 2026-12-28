# Round 0.124.0 - Big UI/UX pass: simple mode, clear inputs, clean copy

Date: 2026-12-23. Scope: 0.123.0 added regex search, occurrence highlight
and todos. This round is a full UI/UX pass over every screen: Simple mode
becomes truly simple, inputs read as inputs inside modals, toasts never cut
their text, and every label, arrow and empty state is short, plain and
useful. Plus the normal small fixes.

## Sources checked

1. **KDE HIG, Simple vs. Advanced Settings** <https://blogs.kde.org/2016/02/08/hig-about-simple-vs-advanced-settings/>.
   "Simple by default, powerful when needed": smart defaults, advanced
   options hidden by default but one easy step away. Caesium's Simple mode
   now hides the update chip (unless it needs attention), the themes and
   help buttons, the minimap, the technical status chips and the fine
   settings, and the settings modal opens with a banner that says
   "simple mode · basic options only" and an `advanced` button.
2. **NN/g, Progressive Disclosure** <https://www.nngroup.com/articles/progressive-disclosure/>.
   The split must be obvious and the step to the next level must be easy
   and clearly labelled. The top bar now has a two-segment `simple | adv`
   switch (the compact bar says `simple | adv`, the wide bar says
   `simple | advanced`), and the settings banner names what the button
   shows.
3. **Tcules, Designing one interface for novice and expert users** <https://www.tcules.com/insights/designing-one-interface-for-novice-and-expert-users>.
   Keep one model, defer controls instead of deleting them, and keep the
   advanced controls in the same place every time. Every hidden control
   still exists in Advanced mode and in the settings search.
4. **VS Code, Modernizing the VS Code UI** <https://code.visualstudio.com/blogs/2026/10/15/modern-ui>.
   Clearer hierarchy and fewer distractions: the minimap and the shortcut
   hints are advanced-mode helpers, so Simple mode drops them.
5. **HPE Design System, Toast notifications** <https://design-system.hpe.design/templates/toast-notifications>.
   A toast has a fixed width that fits its content and a height that
   follows the text. Caesium's toasts now measure the text before the
   window opens, so the first frame draws the whole line instead of
   clipping it, and each toast gets its own window name (ImGui keys
   windows by name, so a shared name folded the whole stack into one
   window).
6. **WCAG 2.2, Focus Appearance (2.4.11 / 2.4.13)** <https://www.webability.io/blog/focus-visible-wcag-2-2>.
   Focus and UI boundaries need 3:1 contrast and a clear shape. Modal
   inputs now sit on the darker `Background` well instead of the modal
   surface, so an unfocused field still reads as a field.
7. **Design skills read before editing:** ui-ux-pro-max, anti-slop-ui,
   better-interface, better-ui, better-layout, better-typography,
   better-colors, better-motion, better-writing, better-accessibility,
   polish, critique-ui-screen, baseline-ui, clarify, frontend-design and
   impeccable. Rules used: 4.5:1 body contrast and 3:1 UI contrast, 24 px
   hit areas, visible focus, reduced motion, no motion-only feedback,
   typographic punctuation (`…`, `→`, `·`), sentence case, verb-first
   buttons, empty states that name the query and the next step, one
   primary action, 4/8/12/16/24/32 spacing, radius 6/10/14, inputs 16 px
   on mobile, tabular numbers, no `transition: all`, exits shorter than
   enters, press scale 0.96, modal enter 0.98, stagger 100 ms.

## What changed

- `src/ui/design.hpp`: `topbar_slots` gains an attach-only fallback so a
  phone-width window still shows the attach button when the target picker
  and the sandbox button do not fit; new `TopbarChrome` and
  `topbar_chrome(simple_mode, update_attention, tiny)` decide which top bar
  chips exist.
- `src/ui/look.cpp`:
  - Top bar: the update chip only shows in Simple mode when an update
    needs attention; themes and help live in Advanced mode; tiny windows
    drop them too. The compact mode switch is a real two-segment
    `simple | adv` control with an accent thumb and a click on either
    half. The sandbox button only draws when the solver gave it a slot.
  - Modal inputs: `begin_modal` pushes `FrameBg` = `Background` (hover and
    active = `SurfaceRaised`) so unfocused fields read as fields; the
    sidebar script filter, the rail tab rename and the strip tab rename
    push the same well.
  - Status bar: the `disconnected` segment is a button that starts the
    attach flow, with a hover fill and a `attach Roblox · Ctrl+Alt+R`
    tooltip. Simple mode hides the offsets, result, ruler, selection, line
    ending, encoding, color, bookmark and queue chips, the backup-now pill
    and the shortcut hints; the cursor, word count, problems count, uptime
    and version stay.
  - Toasts: explicit size measured from the text (plus the `copied` tick
    when it shows), unique window name per toast (`##toast-0`, `##toast-1`,
    ...), no auto-resize first-frame clip, no folded stack.
  - Tab strip: the `ctrl+n new · ctrl+w close · ctrl+p files` hint only
    draws when it fits left of the run button.
  - Shortcuts sheet: shorter descriptions that no longer cut off, footer
    says `F1 opens this sheet · Esc closes`.
  - Sidebar empty line: `no .lua scripts yet · + makes one`.
- `src/ui/app.cpp`:
  - Settings modal: Simple mode shows a banner (`simple mode · basic
    options only` + `advanced` button) and only the basic rows: themes,
    accent, reduce motion, simple mode, font size, word wrap, follow,
    session, Script Hub, Updates, Shortcuts and version. The fine rows
    (focus mode, minimap, format on save, autosave, auto save,
    auto-attach, auto-execute, signature help, inlay hints, indent guides,
    occurrence highlight, streamer mode, always on top, output filters,
    opacity, environment, diagnostics, activity, presets, history, stats,
    export/import) stay in Advanced mode and in the settings search.
  - Editor: the minimap only draws in Advanced mode.
  - Welcome panel: a `recent` row with up to three recent file chips
    (click opens the file, hover shows the path); the card grows to fit.
  - Replace preview and tab replace preview: each row shows the old text
    in danger red with `-` and the new text in success green with `+`,
    and the subtitle uses `→`.
  - History detail uses `→`; `no tab open · Ctrl+N makes one`; the
    environment legend is shorter (`green = ready · red = missing (a
    script that calls it fails)`); the Problems footer is shorter and the
    empty state names the query; `probing the executor table…`.
- `src/ui/app_editor.cpp`: `→` in the tab replace subtitle, the rename
  symbol history detail and the require links arrow; the format preview
  colors `-` lines danger red and `+` lines success green.
- `src/ui/app_hub.cpp`: the two exchange pairs are renamed to `export
  results` / `import results` and `export stars` / `import stars` with
  tooltips that name the file, and they sit flush right on wide modals
  (wrapped in the flow on narrow ones).
- `src/ui/app_palette.cpp`: `skin` becomes `theme` and `current skin`
  becomes `current theme`; `wait/spawn/delay → task.wait/task.spawn/
  task.delay`; empty states name the query (`no commands match "x" · try
  "theme" or "run"`, `no matches for "x" · try a file name or "theme"`).
- `src/ui/app.hpp` / `src/ui/main.cpp`: `preview_welcome` seeds three
  recent files and Simple mode; the `-welcome` capture returns to Advanced
  mode right after.
- `tests/test_ui_fx.cpp`: `topbar_slots_attach_only_fallback` and
  `topbar_chrome_keeps_simple_mode_clean` (181 total).
- `CMakeLists.txt`: version 0.124.0.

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
- A few modals still use the default ImGui frame colors for combo boxes
  and sliders; they read fine on the modal surface but could use the same
  darker well as the text fields.
