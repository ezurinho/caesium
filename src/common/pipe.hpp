#pragma once

#include <cstdint>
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
// Self-relative SD with read/write for the current user and ALL
// APPLICATION PACKAGES (AppContainer clients). Everyone is not allowed.
PSECURITY_DESCRIPTOR pipe_descriptor();

HANDLE create_server(const std::wstring& pipe_name, DWORD* last_error = nullptr,
                     int connect_timeout_ms = 0);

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
