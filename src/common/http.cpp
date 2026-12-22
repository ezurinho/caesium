#include "common/http.hpp"

#include "common/paths.hpp"

#include <windows.h>
#include <winhttp.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

// 1.94: the WinHTTP functions resolve at first use instead of static import.
// A mapped core in a guarded target then needs no winhttp resolution at all:
// either the game already loaded it (Roblox has) and GetProcAddress hands out
// the real thing, or HTTP reports a runtime error instead of the inject
// dealing with a missing import.
namespace cae::http {
namespace {
struct WinHttp {
    using OpenFn = void*(__stdcall*)(const wchar_t*, unsigned, const wchar_t*, const wchar_t*, unsigned);
    using SetTimeoutsFn = int(__stdcall*)(void*, int, int, int, int);
    using SetOptionFn = int(__stdcall*)(void*, unsigned, void*, unsigned);
    using CloseHandleFn = void(__stdcall*)(void*);
    using CrackUrlFn = int(__stdcall*)(const wchar_t*, unsigned, unsigned, void*);
    using ConnectFn = void*(__stdcall*)(void*, const wchar_t*, unsigned short, unsigned);
    using OpenRequestFn = void*(__stdcall*)(void*, const wchar_t*, const wchar_t*, const wchar_t*,
                                            const wchar_t*, const wchar_t**, unsigned);
    using AddRequestHeadersFn = int(__stdcall*)(void*, const wchar_t*, unsigned, unsigned);
    using SendRequestFn = int(__stdcall*)(void*, const wchar_t*, unsigned, void*, unsigned, unsigned, void*);
    using ReceiveResponseFn = int(__stdcall*)(void*, void*);
    using QueryHeadersFn = int(__stdcall*)(void*, unsigned, void*, void*, DWORD*, unsigned long*);
    using QueryDataAvailableFn = int(__stdcall*)(void*, DWORD*);
    using ReadDataFn = int(__stdcall*)(void*, void*, DWORD, DWORD*);

    HMODULE module = nullptr;
    OpenFn open = nullptr;
    SetTimeoutsFn setTimeouts = nullptr;
    SetOptionFn setOption = nullptr;
    CloseHandleFn closeHandle = nullptr;
    CrackUrlFn crackUrl = nullptr;
    ConnectFn connect = nullptr;
    OpenRequestFn openRequest = nullptr;
    AddRequestHeadersFn addRequestHeaders = nullptr;
    SendRequestFn sendRequest = nullptr;
    ReceiveResponseFn receiveResponse = nullptr;
    QueryHeadersFn queryHeaders = nullptr;
    QueryDataAvailableFn queryDataAvailable = nullptr;
    ReadDataFn readData = nullptr;
    bool tried = false;
    bool ok = false;

    template <typename Fn>
    static Fn proc(HMODULE m, const char* name) {
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(m, name)));
    }

    void load() {
        if (tried) return;
        tried = true;
        module = LoadLibraryW(L"winhttp.dll");
        if (!module) return;
        open = proc<OpenFn>(module, "WinHttpOpen");
        setTimeouts = proc<SetTimeoutsFn>(module, "WinHttpSetTimeouts");
        setOption = proc<SetOptionFn>(module, "WinHttpSetOption");
        closeHandle = proc<CloseHandleFn>(module, "WinHttpCloseHandle");
        crackUrl = proc<CrackUrlFn>(module, "WinHttpCrackUrl");
        connect = proc<ConnectFn>(module, "WinHttpConnect");
        openRequest = proc<OpenRequestFn>(module, "WinHttpOpenRequest");
        addRequestHeaders = proc<AddRequestHeadersFn>(module, "WinHttpAddRequestHeaders");
        sendRequest = proc<SendRequestFn>(module, "WinHttpSendRequest");
        receiveResponse = proc<ReceiveResponseFn>(module, "WinHttpReceiveResponse");
        queryHeaders = proc<QueryHeadersFn>(module, "WinHttpQueryHeaders");
        queryDataAvailable = proc<QueryDataAvailableFn>(module, "WinHttpQueryDataAvailable");
        readData = proc<ReadDataFn>(module, "WinHttpReadData");
        ok = open && setTimeouts && setOption && closeHandle && crackUrl && connect &&
             openRequest && addRequestHeaders && sendRequest && receiveResponse &&
             queryHeaders && queryDataAvailable && readData;
    }
};
WinHttp g_winhttp;
}  // namespace
}  // namespace cae::http

namespace cae::http {

namespace {

std::wstring user_agent() {
    std::wstring agent = L"Caesium/" + std::wstring(CAESIUM_VERSION, CAESIUM_VERSION + std::char_traits<char>::length(CAESIUM_VERSION));
    return agent;
}

std::string win32_error_text(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD size = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::string text = "winhttp error " + std::to_string(code);
    if (size && buffer) {
        text += ": ";
        for (DWORD i = 0; i < size; ++i) {
            const wchar_t c = buffer[i];
            text.push_back(c < 0x80 ? static_cast<char>(c) : '?');
        }
        while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) {
            text.pop_back();
        }
    }
    if (buffer) LocalFree(buffer);
    return text;
}

struct HandleCloser {
    void operator()(HINTERNET handle) const {
        if (handle && g_winhttp.closeHandle) g_winhttp.closeHandle(handle);
    }
};

using Internet = std::unique_ptr<void, HandleCloser>;

Response request(const std::wstring& url, const std::vector<std::wstring>& headers,
                 size_t max_bytes, const wchar_t* method = L"GET",
                 const std::string* payload = nullptr) {
    Response response;
    if (url.empty()) {
        response.error = "empty URL";
        return response;
    }
    g_winhttp.load();
    if (!g_winhttp.ok) {
        response.error = "winhttp.dll is not available in this process";
        return response;
    }
    const WinHttp& w = g_winhttp;

    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwSchemeLength = static_cast<DWORD>(-1);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!w.crackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components)) {
        response.error = "invalid URL (" + win32_error_text(GetLastError()) + ")";
        return response;
    }

    const std::wstring scheme(components.lpszScheme, components.dwSchemeLength);
    const std::wstring host(components.lpszHostName, components.dwHostNameLength);
    std::wstring path(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0) {
        path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }
    if (path.empty()) path = L"/";

    const bool secure = _wcsicmp(scheme.c_str(), L"https") == 0;
    if (!secure && _wcsicmp(scheme.c_str(), L"http") != 0) {
        response.error = "unsupported scheme";
        return response;
    }

    Internet session(w.open(user_agent().c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) {
        response.error = win32_error_text(GetLastError());
        return response;
    }
    w.setTimeouts(session.get(), 10000, 10000, 15000, 20000);

    // GitHub refuses anything below TLS 1.2. WinHTTP keeps its own default
    // list, so pin the floor explicitly instead of trusting the OS build.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    w.setOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    Internet connection(w.connect(session.get(), host.c_str(), components.nPort, 0));
    if (!connection) {
        response.error = win32_error_text(GetLastError());
        return response;
    }

    Internet handle(w.openRequest(connection.get(), method, path.c_str(), nullptr,
                                  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                  secure ? WINHTTP_FLAG_SECURE : 0));
    if (!handle) {
        response.error = win32_error_text(GetLastError());
        return response;
    }

    for (const auto& header : headers) {
        w.addRequestHeaders(handle.get(), header.c_str(), static_cast<DWORD>(header.size()),
                            WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    LPVOID body_data = WINHTTP_NO_REQUEST_DATA;
    DWORD body_size = 0;
    if (payload && !payload->empty()) {
        body_data = const_cast<char*>(payload->data());
        body_size = static_cast<DWORD>(payload->size());
    }
    if (!w.sendRequest(handle.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                       body_data, body_size, body_size, nullptr)) {
        response.error = win32_error_text(GetLastError());
        return response;
    }
    if (!w.receiveResponse(handle.get(), nullptr)) {
        response.error = win32_error_text(GetLastError());
        return response;
    }

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (!w.queryHeaders(handle.get(),
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                        WINHTTP_NO_HEADER_INDEX)) {
        response.error = win32_error_text(GetLastError());
        return response;
    }
    response.status = static_cast<int>(status);

    std::string body;
    for (;;) {
        DWORD available = 0;
        if (!w.queryDataAvailable(handle.get(), &available)) {
            response.error = win32_error_text(GetLastError());
            return response;
        }
        if (available == 0) break;
        const size_t remaining = max_bytes > body.size() ? max_bytes - body.size() : 0;
        if (remaining == 0) {
            response.error = "response exceeds the size cap";
            return response;
        }
        const DWORD chunk = available > remaining ? static_cast<DWORD>(remaining) : available;
        const size_t offset = body.size();
        body.resize(offset + chunk);
        DWORD read = 0;
        if (!w.readData(handle.get(), body.data() + offset, chunk, &read)) {
            response.error = win32_error_text(GetLastError());
            return response;
        }
        body.resize(offset + read);
    }

    response.body = std::move(body);
    response.ok = response.status >= 200 && response.status < 300;
    if (!response.ok) {
        response.error = "HTTP " + std::to_string(response.status);
    }
    return response;
}

} // namespace

namespace {

// Transport errors (status 0), rate limits and 5xx are worth another try; a
// 403/404 is an answer, not a glitch.
bool transient(const Response& response) {
    return response.status == 0 || response.status == 429 ||
           (response.status >= 500 && response.status <= 599);
}

} // namespace

Response get(const std::wstring& url, const std::vector<std::wstring>& headers,
             size_t max_bytes) {
    Response response;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt > 0) Sleep(static_cast<DWORD>(300 * attempt));
        response = request(url, headers, max_bytes);
        if (response.ok || !transient(response)) return response;
    }
    return response;
}

Response post(const std::wstring& url, const std::string& body,
              const std::vector<std::wstring>& headers, size_t max_bytes) {
    bool has_content_type = false;
    for (const auto& header : headers) {
        std::wstring lower = header;
        for (wchar_t& c : lower) {
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        }
        if (lower.rfind(L"content-type:", 0) == 0) has_content_type = true;
    }
    std::vector<std::wstring> all = headers;
    if (!has_content_type) all.push_back(L"Content-Type: text/plain; charset=utf-8");
    Response response;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (attempt > 0) Sleep(static_cast<DWORD>(300 * attempt));
        response = request(url, all, max_bytes, L"POST", &body);
        if (response.ok || !transient(response)) return response;
    }
    return response;
}

bool download(const std::wstring& url, const std::wstring& path,
              const std::vector<std::wstring>& headers, std::string& error) {
    error.clear();
    constexpr size_t kMaxBytes = 128u * 1024u * 1024u;
    // The partial file survives between attempts and between launches, so a slow
    // or dropped line resumes with `Range: bytes=<have>-` instead of starting over.
    const std::wstring part = path + L".part";
    std::string last_error;
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (attempt > 0) Sleep(static_cast<DWORD>(400 * attempt));
        size_t have = 0;
        {
            std::error_code code;
            const auto size = std::filesystem::file_size(part, code);
            if (!code) have = static_cast<size_t>(size);
        }
        std::vector<std::wstring> attempt_headers = headers;
        if (have > 0) {
            attempt_headers.push_back(L"Range: bytes=" + std::to_wstring(have) + L"-");
        }
        const Response response = request(url, attempt_headers, kMaxBytes);
        if (response.status == 416 && have > 0) {
            // The server says there is nothing past `have`: the part is already the
            // whole file. Move it into place; the SHA-256 check decides if it is good.
            if (!MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                error = "could not move the downloaded file into place";
                return false;
            }
            return true;
        }
        if (!response.ok) {
            last_error = response.error;
            if (!transient(response)) {
                error = response.error;
                return false;
            }
            continue;
        }
        // 206 = the server resumed where the part ended. 200 = full body: either
        // there was no part or the server ignored Range, so write it from zero.
        const bool append = have > 0 && response.status == 206;
        std::string body;
        if (append) {
            std::ifstream previous(part, std::ios::binary);
            if (previous) {
                body.assign(std::istreambuf_iterator<char>(previous), std::istreambuf_iterator<char>());
            }
        }
        body.append(response.body);
        if (!paths::write_binary(part, body.data(), body.size(), last_error)) {
            error = last_error;
            return false;
        }
        if (!MoveFileExW(part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            error = "could not move the downloaded file into place";
            return false;
        }
        return true;
    }
    error = last_error.empty() ? "download failed" : last_error;
    return false;
}

} // namespace cae::http
