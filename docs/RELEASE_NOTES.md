# CAESIUM 0.6.0

A completion popup in the editor, an animated rgb accent theme, and a dark carbon default. Player-side execution is still not in this build.

## Completion popup

- `Ctrl+Space` opens a filter box and list at the cursor.
- Snippets (`for loop`, `for pairs`, `if block`, `function`, `task.spawn`, `task.delay`, `pcall`), keywords, globals and executor helpers.
- After `game:`, `task.`, `Instance.`, `string.`, `table.`, `math.` or `os.` the list shows members (for example `game:GetService("Players")`).
- Enter or double click inserts and replaces the typed prefix; Esc closes.

## RGB theme

- The `rgb` theme rotates its accent, buttons, selection and borders through the hue circle in 9 seconds.
- When Windows animations are off the hue stays at 205 degrees.
- The theme choice is saved with the other settings.

## Interface

- Fresh installs start on the dark `carbon` theme; the old violet default is still available as `caesium`.
- Buttons and section labels are lowercase; the status bar lists `Ctrl+Space complete`.
- `caesium.exe --render <folder>` writes six PNGs for docs and checks without opening a window and without touching `%APPDATA%\Caesium`.

# CAESIUM 0.5.0

A lint pass before every run and named profiles for side-by-side windows. Player-side execution is still not in this build.

## Lint before F5

- Bare `wait()`, `spawn()` and `delay()` calls print `lint: line N: wait() is deprecated; use task.wait()` in the console before the script runs. The script still runs.
- Lines longer than 120 characters warn on the same way; comments and strings are not counted.
- `task.wait`, `obj:wait`, `function wait` and identifiers ending in the name are not flagged.

## Profiles

- `caesium.exe --profile <name>` keeps that window's settings and tabs under `%APPDATA%\Caesium\profiles\<name>`.
- The name is lower-cased and limited to 24 characters of letters, digits, `-` and `_`; anything else opens the default folder.

