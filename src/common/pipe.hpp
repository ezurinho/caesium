#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <windows.h>

namespace cae::pipe {

// Optional boot-trace hook (the mapped core sets it to its raw kernel32 trace).
extern void (*g_pipe_trace)(const char* text);

// Both sides derive the same name from the host process id, so the injected
// core never needs to be told where to listen.
std::wstring name_for(std::wstring_view stem, uint32_t pid);

// Blocking server: creates the pipe and waits for one client. Returns
// INVALID_HANDLE_VALUE on failure; last_error receives GetLastError().
// Self-relative SD with individual read/write rights for the current user
// and ALL APPLICATION PACKAGES (AppContainer clients). Everyone is not
// allowed and no client gets FILE_CREATE_PIPE_INSTANCE.
PSECURITY_DESCRIPTOR pipe_descriptor();

HANDLE create_server(const std::wstring& pipe_name, DWORD* last_error = nullptr,
                     int connect_timeout_ms = 0);

// Drops the current client and waits for the next one on the same server
// handle. Keeps the pipe name alive, so a rejected client cannot block the
// next connection.
bool reconnect_server(HANDLE pipe, DWORD* last_error = nullptr, int connect_timeout_ms = 0);

// Session token for the workspace pipe. The host writes the token file
// before it loads or injects the core. The core reads it at start and
// requires it in the first frame (Auth). The file lives in the user's
// Caesium data folder, so AppContainer clients can open the pipe but cannot
// read the token.
std::string make_token();
std::wstring token_path(uint32_t pid);
bool write_token_file(uint32_t pid, std::string_view token, std::string& error);
std::optional<std::string> read_token_file(uint32_t pid);
void remove_token_file(uint32_t pid);
bool token_matches(std::string_view expected, std::string_view actual);
// Removes token files whose process is gone.
void cleanup_stale_tokens();

// Client connect with retry until timeout_ms. Used after injection while the
// loader is still mapping the core DLL.
HANDLE connect(const std::wstring& pipe_name, int timeout_ms, DWORD* last_error = nullptr);

bool write_all(HANDLE pipe, std::string_view bytes);
bool read_exact(HANDLE pipe, void* buffer, size_t bytes);

// Bytes waiting in the pipe without blocking. False when the handle is closed
// or the peer went away, which is how the workspace notices a dead session.
bool available(HANDLE pipe, DWORD& bytes);

bool valid(HANDLE pipe);
void close(HANDLE& pipe);

} // namespace cae::pipe
