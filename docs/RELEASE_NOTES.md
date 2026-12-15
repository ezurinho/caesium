# CAESIUM 0.5.0

A lint pass before every run and named profiles for side-by-side windows. Player-side execution is still not in this build.

## Lint before F5

- Bare `wait()`, `spawn()` and `delay()` calls print `lint: line N: wait() is deprecated; use task.wait()` in the console before the script runs. The script still runs.
- Lines longer than 120 characters warn on the same way; comments and strings are not counted.
- `task.wait`, `obj:wait`, `function wait` and identifiers ending in the name are not flagged.

## Profiles

- `caesium.exe --profile <name>` keeps that window's settings and tabs under `%APPDATA%\Caesium\profiles\<name>`.
- The name is lower-cased and limited to 24 characters of letters, digits, `-` and `_`; anything else opens the default folder.

