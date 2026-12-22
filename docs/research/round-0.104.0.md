# Round 0.104.0 - Pipe security and UI modules

Date: 2026-12-22. Scope: close the two remaining items from the HOME-5 audit
for caesium: harden the workspace pipe and split the 9k-line `app.cpp` into
modules. No live Roblox client was driven by this machine; everything here is
checked by the test suites and the local build.

## Sources checked

1. **Named Pipe Security and Access Rights** <https://learn.microsoft.com/en-us/windows/win32/ipc/named-pipe-security-and-access-rights>
   The security descriptor controls access to both ends of the pipe. A client
   that calls `CreateFile` is checked against the DACL. The page warns that
   `FILE_GENERIC_WRITE` includes `FILE_APPEND_DATA`, and `FILE_APPEND_DATA`
   has the same value as `FILE_CREATE_PIPE_INSTANCE`, so a client with generic
   write can create another instance of the pipe. It recommends individual
   rights instead of `FILE_GENERIC_WRITE`.
2. **CreateNamedPipeW** <https://learn.microsoft.com/en-us/windows/win32/api/namedpipeapi/nf-namedpipeapi-createnamedpipew>
   To create an instance of a named pipe, the caller needs
   `FILE_CREATE_PIPE_INSTANCE` on the pipe object. The first instance sets the
   DACL for the pipe name.
3. **Impersonating a Named Pipe Client** and **Impersonation Levels**
   <https://learn.microsoft.com/en-us/windows/win32/ipc/impersonating-a-named-pipe-client>
   <https://learn.microsoft.com/en-us/windows/win32/secauthz/impersonation-levels>
   A pipe client can pass `SECURITY_SQOS_PRESENT` with
   `SECURITY_IDENTIFICATION` to `CreateFile`. The server can then get the
   client's identity but cannot impersonate the client. The default is
   `SecurityImpersonation`.
4. **Named Pipes Under Attack: Securing Windows Interprocess Communication**
   <https://www.bleepingcomputer.com/news/security/named-pipes-under-attack-securing-windows-interprocess-communication/>
   and **Windows Named Pipes: Design and Security**
   <https://comcomponent.com/en/blog/windows-named-pipes-practical-guide/>
   Both note that the default pipe DACL is wider than most apps need, that
   generic write lets a client create pipe instances, and that a local pipe
   should check who is on the other end instead of trusting the name.
5. **BCryptGenRandom** <https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/nf-bcrypt-bcryptgenrandom>
   Fills a buffer with random bytes from the system preferred RNG. The core
   already links `bcrypt` for SHA-256, so the host uses the same DLL to make
   the session token.

## What changed

- **Session token.** `pipe::make_token` makes 32 random bytes as 64 hex
  characters with `BCryptGenRandom`. The host writes the token to
  `%APPDATA%\Caesium\session-<pid>.token` before it loads the core in the
  sandbox or injects the core into a game. The core reads the token at the
  start of `Engine::run` and requires it in the first frame (`Auth`, message
  type 12). A missing token file stops the core before it opens the pipe. A
  wrong token or a skipped `Auth` gets an `Error` frame and a disconnect; the
  core keeps the same pipe handle and waits for the next client with
  `DisconnectNamedPipe` + `ConnectNamedPipe`. The token compare is a
  constant-time byte loop. The token file stays while the core runs so the
  workspace can reconnect to an already-loaded core; it is removed on shutdown
  and stale files for dead processes are removed on start.
- **Pipe rights.** The DACL grants `FILE_READ_DATA | FILE_WRITE_DATA |
  FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE` to the current
  user SID and ALL APPLICATION PACKAGES. No ACE has `FILE_CREATE_PIPE_INSTANCE`
  (0x4). The client opens the pipe with the same rights and
  `SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION`. The server reuses one pipe
  instance across clients, so it never needs to create a second instance while
  a rejected client still holds its handle.
- **Auth wait is bounded.** `Engine::authenticate` waits up to 5 seconds for
  the first frame and checks the frame size (at most 1024 bytes) before it
  reads the body. A client that connects and sends nothing cannot block the
  engine thread forever.
- **UI split.** `app.cpp` went from 9,445 lines to 5,032. `ui/app_util.cpp`
  holds the helpers shared by the UI files. `ui/app_hub.cpp` holds the script
  hub (fetch, view, save, run, favorites, lists, modal). `ui/app_palette.cpp`
  holds the quick open palette, command palette and presets.
  `ui/app_editor.cpp` holds find/replace, bookmarks, line tools, goto, tab
  search, encoding, format and completion. The method bodies are unchanged.
  The five `#if 0` blocks from 0.36.0 (946 lines of old UI code that
  `look.cpp` replaced) are removed.

## Tests

- `test-common` 52/52: new `session_token_round_trips_and_compares`; the pipe
  DACL test now checks that the ACEs include read/write data and do not include
  `FILE_CREATE_PIPE_INSTANCE`.
- `test-core-e2e` 1/1: a client with a wrong token and a client that skips
  `Auth` are both rejected; the real host then sends `Auth` and runs the full
  sandbox suite.
- `test-inject` 34/34 and `test-manual-map`: the tests write the token file
  before injecting the core and send `Auth` after connecting.
- `test-portable` 43/43, `test-ui` 167/167, `test-update` 3/3, ctest 6/6.
