#pragma once

#include <string>
#include <vector>

namespace cae::http {

struct Response {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string error;
};

// GET over WinHTTP with sensible caps. `headers` holds full lines such as
// L"Accept: application/vnd.github+json". Redirects follow by default.
Response get(const std::wstring& url, const std::vector<std::wstring>& headers = {},
             size_t max_bytes = 32u * 1024u * 1024u);

// POST with a body (used by HttpPost / request{Method="POST"} in the sandbox).
// A Content-Type header is added only when the caller did not pass one. Same
// caps and retry rule as get().
Response post(const std::wstring& url, const std::string& body,
              const std::vector<std::wstring>& headers = {},
              size_t max_bytes = 32u * 1024u * 1024u);

// Convenience for the updater: GET then write bytes to disk. `get` already
// enforces the cap, so a malicious Content-Length cannot exhaust memory.
bool download(const std::wstring& url, const std::wstring& path,
              const std::vector<std::wstring>& headers, std::string& error);

} // namespace cae::http
