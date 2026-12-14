# Security

## Reporting

Open a private security advisory on this repository. Do not file a public issue for a vulnerability in the injector, the pipe protocol or the updater.

## Threat model

Caesium injects code into a process the user selects and runs Luau the user writes. It is a local tool: it does not listen on a network socket, does not phone home except for the release check, and does not collect telemetry.

- The pipe is local-only (`PIPE_REJECT_REMOTE_CLIENTS`) and named after the target pid.
- Frames are length-capped; a bad length fails the reader instead of allocating.
- Scripts are capped at 1 MiB.
- The updater verifies the downloaded executable against `SHA256SUMS.txt` before staging it.
- Signature dereferences use `ReadProcessMemory`; a bad chain reports an error.

## Known gaps

- The exe and DLL are unsigned.
- The sandbox exposes `HttpGet` to any script that sets identity 7 or higher; there is no per-host allowlist.
- The installer runs a generated `.cmd` from the temp folder. It is written by the app, but a user with write access to that folder could race it.
