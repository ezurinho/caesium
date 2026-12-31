# Building Caesium

Caesium is a Windows C++20 project built with CMake and MSVC. Luau 0.750, Dear ImGui 1.93.1 and the syntax editor are fetched and pinned by CMake on the first configure; after that the build folder works offline.

## Requirements

- Windows 10 or 11 x64.
- Visual Studio 2022 or newer with the **Desktop development with C++** workload (MSVC v143+ and the Windows SDK). Visual Studio 2026 (v18) also works.
- CMake 3.24 or newer. It ships inside Visual Studio: `Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`. Add that folder to `PATH` or pass the full path.
- Network access on the first configure only (git fetch of Luau, download of the ImGui archive and the editor commit).

## Configure and build

```bat
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCAESIUM_BUILD_TESTS=ON
cmake --build build --config Release
```

Use your installed generator name if it differs (`cmake --help` lists them; for Visual Studio 2022 use `"Visual Studio 17 2022"`). From an ordinary shell without the VS generator, run `cmake` from the VS Developer Command Prompt and add `-G Ninja` if you prefer it.

Outputs land in `build\bin\Release`:

- `caesium.exe` — the workspace window.
- `caesium-core.dll` — the core that hosts the Luau sandbox and the pipe server.
- `caesium-sandbox.exe` — runs one script or a diagnostics pass without the window.
- `caesium-inject.exe` — injects the core into a running process by name or pid.
- `test-common.exe`, `test-core-e2e.exe`, `test-inject.exe`, `test-portable.exe`,
  `test-ui.exe` — the test suites.

## Tests

```bat
ctest --test-dir build -C Release --output-on-failure
```

`tests.bat` at the repo root runs the same configure, build and ctest steps for
a quick local check.

- `common` — JSON, framing across one-byte reads, versions, SHA-256 vectors, signature scanning, named pipes, the lint pass (`wait`/`spawn`/`delay`, long lines, comments and strings skipped, the Roblox API lints for unknown members, enum items, dot calls, deprecated members and enum items and read-only writes, and the API hover tooltip), the completion catalog, find/replace matching (`replace::count_matches`, `replace_all`, `replace_next`) and go-to-line parsing (`nav::goto_line`) and tab cycling (`nav::cycle_index`), recent files (`recent::push`/`drop`/`label`, capped at eight and deduplicated by key), output snapshot formatting (`outfmt::format_lines`, `outfmt::snapshot_name`), the edit operations (`editops`: duplicate line, toggle comment, line sorting alphabetically and by length, duplicate-line removal, trailing-whitespace trimming, line moving, indent and outdent, typing helpers), matching bracket lookup (`brackets::match` across nesting, strings, long strings, comments, unmatched and mismatched input), and the `--profile` helpers (`profile_slug`, `arg_value`, the per-profile folder).
- `core-e2e` — loads the real `caesium-core.dll`, connects to its pipe, runs Luau: `print`, `task.*`, `Instance`, the file API with its path guards, `rconsole*`, the `request`/`HttpGet` identity gates, diagnostics, the executor helpers (`cloneref`, `compareinstances`, `getinstances`, `getnilinstances`, `isreadonly`/`setreadonly`, `gethui`, `queue_on_teleport`, `setfpscap`, `firetouchinterest`) the instance signals (`Changed`, `GetPropertyChangedSignal`, `ChildAdded`/`ChildRemoved`, `Destroyed`, `BindableEvent`) and the instance helpers (`FindFirstChildOfClass`, `FindFirstChildWhichIsA`, `IsDescendantOf`, `IsAncestorOf`, `FindFirstAncestor`, `FindFirstAncestorOfClass`, `FindFirstAncestorWhichIsA`, `GetAttributeChangedSignal`, `GetAttributes`, `ClearAllChildren`).
- `inject` — starts a helper process, injects the core, refuses a second injection, runs a script over the pipe and reads the output.
- `portable` — builds and runs on Linux/macOS and Windows: version/JSON/frames/lint, completion, replace, navigation, recent files, output snapshots, settings files, signatures, the new line-ending and final-newline edits, the find-in-all-tabs scan (`search::find_all`, `search::summarize`), `update_feed` (GitHub release JSON, SHA256SUMS parsing and the fail-closed update plan), `update_apply` (installer script text, backup, verify and rollback), workspace presets (`workspace_presets`), the edit history (`transform_history`), the script run queue (`runqueue`), line bookmarks (`bookmarks`), the function outline (`outline`), case conversion (`caseops`), document statistics (`docstats`), encoding/BOM detection (`encoding`), replace preview (`replace::preview`), the run queue history (`queue_history`), the Luau formatter (`luau_format::format`/`preview`, block indentation, selection, strings/comments skipped, settings and preview rows) and the repo agent (`agent`: observe, decide, act, learn, `run_cycle`, status, memory schema, Laplace rate, context-aware and recency-weighted rates, time-aware recency with a three-day half-life, context recency, streak penalty, growing cooldown and shrinking explore factor, close-second explore cycle, docs links check and fix, docs anchors check and fix, doc paths check and fix, docs index order and descriptions, README flags check and fix, release inputs and render refs checks, pinned workflow actions, stale block cleanup, cycles and last observation, git head, check times and slowest check saved in memory, confidence, dry run, real repo cycle on a copy of the checkout, JSON output and memory reset).
- `update-apply` — runs the generated installer script against a temp folder: install with the ok marker, rollback on a checksum mismatch and rollback when the new build never starts (`update-helper.exe` stands in for `caesium.exe`).
- `ui-fx` — the window-free UI helpers behind the workspace: theme cycling, font zoom,
  focus mode, command palette, hub search/sort/transfer, settings search/transfer,
  toasts, tab pins/rename/reopen/duplicate, close guard, modal layout, log filter,
  word wrap/count, status banner, backup reminder, session stats/export/streak,
  preflight labels and the script rail filter.

Run one suite directly when you need its output: `build\bin\Release\test-core-e2e.exe`.

`build\bin\Release\caesium.exe --render docs\renders` writes the headless screenshot set: 588 frames across 1920x1080, 1440x900, 1366x768, 1280x720, 1024x768 and 390x844, including the `-apihover` API tooltip, the `-agent` and `-agentlight` repo agent panel captures, the `-format` preview, the `-scriptfilter` and `-scriptfilter-none` rail search captures, the `-shortcuts` sheet and the first-run `-tips` captures.

## Roblox API data

`src/common/roblox_api_data.cpp` is generated from the public Roblox API dump
(MaximumADHD/Roblox-Client-Tracker `API-Dump.json`):

```bash
python scripts/gen-api-data.py API-Dump.json src/common/roblox_api_data.cpp
```

The generator keeps public members in `#members`, deprecated scriptable
members in `#deprecated`, hidden scriptable members (such as
`BasePart.Position` and `TextLabel.Font`) in `#hidden`, read-only members in
`#readonly` (543) and deprecated enum items in `#deprecated_enums` (171);
`NotScriptable` members and callbacks are dropped.

## Run without the window

```bat
build\bin\Release\caesium-sandbox.exe scripts\hello.lua
build\bin\Release\caesium-sandbox.exe --diagnose
```

The repo agent has its own headless commands (run them from the repo root or a
build folder inside it; `--agent-root <dir>` points at another checkout):

```bat
build\bin\Release\caesium.exe --agent-run
build\bin\Release\caesium.exe --agent-status
build\bin\Release\caesium.exe --agent-run --agent-dry-run
build\bin\Release\caesium.exe --agent-run --agent-json
build\bin\Release\caesium.exe --agent-status --agent-json
build\bin\Release\caesium.exe --agent-reset
build\bin\Release\caesium.exe --agent-run --agent-cooldown 3600
```

`--agent-run` runs one observe -> decide -> act -> learn cycle and writes
`agent-memory.json` at the repo root. `--agent-dry-run` reports what would
change without writing files or memory. `--agent-reset` archives the memory to
`agent-memory.archive-<ts>.json` and writes a fresh one. `--agent-cooldown
<sec>` sets the base cooldown in seconds before a blocked action retries
(default 21600; it doubles for each failure past the second, up to 48 hours).
`--agent-json` also reports the time of every check (`check_times`) and the
slowest check (`slowest_check`, `slowest_check_ms`) inside the observation;
the slowest check is saved in memory with the last observation.

The runner loads `caesium-core.dll` from its own folder, prints every `print`/`warn` line and exits non-zero when the script fails. Keep `caesium.exe` and `caesium-core.dll` in the same folder.

## Release binaries

`.github/workflows/ci.yml` configures, builds Release and runs `ctest` on every push and pull request. `release.yml` builds, runs `ctest`, packages `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe`, the scripts, `caesium-signatures.json`, the licence and the limitations note into `caesium-<version>.zip`, writes `SHA256SUMS.txt` and uploads everything to the GitHub release for the tag. The owner creates the release first; on `workflow_dispatch` pass the version (for example `0.4.0`). Binaries are unsigned.

Steps for a release:

1. Bump `project(caesium VERSION x.y.z)` in `CMakeLists.txt`, update `docs/RELEASE_NOTES.md`, commit and push.
2. Create the release as the owner: `gh release create vx.y.z --repo ezurinho/caesium --target main --title "CAESIUM x.y.z" --notes-file docs/RELEASE_NOTES.md`.
3. Push the tag `vx.y.z` (or run the release workflow with the version). The workflow uploads the assets; verify with `gh release view vx.y.z`.
4. `sha256sum -c SHA256SUMS.txt` on the downloaded files.



## Windows installer

`scripts/make-installer.ps1` turns the Release build into one
`dist/caesium-<version>-setup.exe` using the IExpress packer that ships with
Windows (`%SystemRoot%\System32\iexpress.exe`, driven with `/N /Q` so it asks
nothing). It stages `caesium.exe`, `caesium-core.dll`, `caesium-sandbox.exe`,
the example scripts, the signatures file, the docs and `scripts/installer/`
(`install.cmd`, `run.vbs`, `uninstall.cmd`).

```powershell
pwsh -File scripts/make-installer.ps1            # build dist\caesium-<version>-setup.exe
pwsh -File scripts/make-installer.ps1 -Verify    # also run a silent install + uninstall check
```

What the setup does when launched: copies the payload to
`%LOCALAPPDATA%\Caesium`, creates `Caesium.lnk` in the Start Menu, writes the
per-user uninstall entry (`HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Caesium`),
then opens `caesium.exe`. `caesium-<version>-setup.exe /Q` installs silently
with no window and does not launch the app; `uninstall.cmd` in the install
folder removes the files, the shortcut and the registry key. `CAESIUM_INSTALL_DIR`
overrides the destination and the verify pass uses it with a throwaway `APPDATA`.

CI job `build` runs `make-installer.ps1 -Verify` on `windows-latest`, and the
release workflow uploads `caesium-<version>-setup.exe` next to the zip.

## Linux and macOS: portable core and tests

The pure C++ modules (JSON, protocol frames, lint, completion, find/replace,
line and typing edits, settings files, signature patterns, version compare and
the GitHub release-feed parser) build outside Windows with any C++20 compiler.
The desktop window (DirectX 11 + Win32), the Luau core DLL, the injector, the
named-pipe transport and the WinHTTP updater are Windows-only because they
load into Roblox on Windows.

```bash
cmake -S . -B build-portable -DCAESIUM_BUILD_TESTS=ON
cmake --build build-portable --parallel
ctest --test-dir build-portable --output-on-failure
```

CI job `portable` in `.github/workflows/ci.yml` runs those three commands on
`ubuntu-latest` with `-Wall -Wextra -Wpedantic`. On Windows the same tests are
also part of `build/bin/Release/test-portable.exe` and the `portable` ctest
entry. Anything in `src/ui`, `src/core`, `src/inject`, `src/sandbox` and the
Win32 files in `src/common` (`http`, `pipe`, `paths`, `sha256`, `log.hpp`)
needs MSVC and stays out of the Linux build.

## Update check and verification

The **updates** modal asks
`https://api.github.com/repos/ezurinho/caesium/releases/latest`, compares the
`tag_name` with the built version, reads `caesium.exe` and `SHA256SUMS.txt`
from the release assets, downloads the executable and refuses it when its
SHA-256 does not match `SHA256SUMS.txt`. The parsing and checksum lookup live
in `src/common/update_feed.cpp` and are covered by `test-portable`; the fetch
and staging path is Windows-only.

`scripts/verify-update.py` runs the same contract end to end against the real
published release (feed tag, asset URLs, downloaded `caesium.exe`, checksum
match and comparison with the installed version). Run it after publishing a
release:

```bash
python scripts/verify-update.py --installed 0.9.0
```

It accepts `--api-url` for a local fixture server and `--expected-version`.

## Troubleshooting

- **Luau or ImGui fetch fails on configure** — check the network and remove `build/_deps` before configuring again.
- **`cmake` is not recognised** — it is inside Visual Studio; add its CMake `bin` folder to `PATH` (see Requirements).
- **`caesium-sandbox.exe` says the DLL is missing** — copy `caesium-core.dll` next to the exe.
- **Core e2e fails on a leftover temp file** — the file tests use `%APPDATA%\Caesium\workspace`; remove the test files they leave behind or rerun once.

## Headless renders

`caesium.exe --render docs\renders` draws 588 real workspace frames into PNG files (1920x1080, 1440x900, 1366x768, 1280x720, 1024x768 and 390x844) without calling `ShowWindow`, then exits. Build Release first; the command needs a desktop session for DX11 but opens no visible window. It uses its own temporary data folder, so `%APPDATA%\Caesium` is not read or written.
