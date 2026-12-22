# Round 0.106.0 - UI polish: depth, hierarchy and clearer states

Date: 2026-12-22. Scope: the workspace look only. No behavior, shortcuts, text
or data changed; the same tests and the same 384 hidden renders pass.

## Sources checked

1. **How we redesigned the Linear UI** <https://linear.app/now/how-we-redesigned-the-linear-ui>
   Linear rebuilt its interface around three ideas: cut visual noise, align
   everything to one grid, and stack luminance so deeper surfaces are darker
   and raised surfaces are lighter. It also keeps the accent colour for state
   and selection only, and uses thin borders and small inner highlights to
   separate layers instead of heavy shadows.
2. **Command palette glossary - Mobbin** <https://mobbin.com/glossary/command-palette>
   A palette needs one clear selected row, a visible search field, a short
   footer with the keys, and a fast way to see what kind of row it is
   (command, file, tab). The selected row should read first without hiding
   the rest of the list.
3. **Code editor dashboards - Dribbble** <https://dribbble.com/search/code-editor>
   (Elipsee Code Editor Dashboard and similar shots)
   Modern editor dashboards use a dark base, one accent, rounded cards with a
   1 px top highlight, icon tiles inside tool grids, and a console that tints
   warnings and errors instead of only colouring the dot.
4. **Zed - Appearance** <https://zed.dev/docs/appearance>
   Zed keeps the editor surface calm and puts contrast in the chrome: the
   active tab merges into the editor, the status bar is a thin strip, and
   focus is shown with a single accent ring.
5. **Wave** <https://getwave.gg/>, **Potassium** <https://www.potassium.pro/>,
   **Xeno** <https://www.xeno.now/> (re-checked 2026-12-22)
   The paid workspaces keep a dark, low-noise frame around the editor and put
   the accent on the primary action and the live session state. Caesium
   already had the layout; this round gives it the same depth and state
   clarity.

## What changed

- **Top bar.** A 1 px inner highlight on the top edge, a soft accent glow
  behind the brand mark, and a top highlight on the version pill, the mode
  switch thumb and the update chip. The target picker is no longer a bare
  ImGui combo: it has a rounded border, a status dot (green with a breathing
  ring when a loaded game is found, amber on the home screen, faint when
  nothing is running) and the same 32 px height as the buttons next to it.
  The live session pill gets a breathing ring around its dot and a top
  highlight.
- **Sidebar.** A vertical gradient from the rail surface to the editor
  background, so the rail reads as raised at the top and recedes at the
  bottom. Section labels (`Session`, `Scripts`, `Workspace`, `Output`) gain a
  hairline rule after the text, like the settings sections. Workspace script
  rows get a small rounded icon tile. Tool tiles get a rounded icon container
  (accent tinted when the toggle is on) and a top highlight. The active tab
  row gets a soft accent glow behind its bar. The tab list now stops above
  the pinned tool grid and the `Workspace` section is skipped when there is
  no room, so a long tab list never draws over the tools.
- **Tab strip.** The active tab gets a soft accent wash under a 3 px rounded
  accent bar; inactive tabs get a thin border on hover; the strip has a 1 px
  highlight above its bottom border. The run button gets a top highlight.
- **Console.** A faint sheen and a hairline under the header, an inner shadow
  at the top of the log well, and a tinted row with a 2 px left bar for every
  warning (amber) and error (red) line. The empty state is a small rounded
  tile with a terminal glyph (or a filter glyph when filters hide every
  line) above the same two lines of text.
- **Status bar.** A 1 px inner highlight, a breathing ring on the live dot,
  and a thin accent border on the backup-now, version and color-swatch chips.
- **Dialogs and palettes.** A 2 px accent line fading from the left along the
  top edge of every dialog and both palettes, a hover border on the close
  button, and a border plus a glow bar on the selected palette row.
- **Inputs.** Focused text fields (settings search, log filter, explorer
  filter, rename, find, replace, go to line, tab search, completion, hub
  search and filter, sidebar script search) draw one accent ring while they
  own the keyboard.
- **Welcome panel.** A faint dot grid over the empty editor, a soft rounded
  card with a top highlight, an accent glow behind the brand mark, a short
  accent line under the tagline, and the same buttons and text as before.
- **Toasts.** A 1 px top highlight inside the toast card.
- **Simple and advanced modes.** The header switch (`simple | advanced`) is
  visible at every width and saves the choice in `settings.json` (`mode`).
  Simple keeps the basic workspace: no sidebar, no rgb chip in the top bar,
  no rgb cycle toggle in the themes panel, and the settings modal shows only
  the basic rows (theme, accent, reduce motion, simple mode, font size,
  format on save, autosave, auto save, auto-attach, auto-execute, output
  filters, session buttons, Script Hub, Updates, Shortcuts and the version
  line). Advanced shows every panel, fine setting and debug tool: focus mode,
  window and overlay opacity, Environment, Diagnostics, Activity, Presets,
  History, Stats, settings export/import and the full shortcut table. The
  settings search hides advanced rows in simple mode and the section headers
  follow, so an advanced search term never leaves an empty section behind.

## Tests and renders

- No logic changed: `test-common` 55/55, `test-portable` 50/50, `test-ui`
  167/167, `test-core-e2e` 1/1, `test-inject` 34/34, `test-update` 3/3,
  ctest 6/6.
- `caesium.exe --render` (hidden window): 390 captures at six sizes, 0
  failures, including the new `-settings-advanced` shots. `docs/renders` was
  refreshed with the new captures.
