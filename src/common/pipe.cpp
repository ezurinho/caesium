#include "common/pipe.hpp"

#include "common/paths.hpp"

#include <bcrypt.h>
#include <windows.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

namespace cae::pipe {

void (*g_pipe_trace)(const char* text) = nullptr;

void trace(const char* text) {
    if (g_pipe_trace) g_pipe_trace(text);
}

namespace {
constexpr DWORD kBufferSize = 64u * 1024u;

// Client rights for the workspace pipe: read and write data, read and write
// attributes, synchronize. No FILE_CREATE_PIPE_INSTANCE (the same bit as
// FILE_APPEND_DATA, which GENERIC_WRITE includes): a client that can create
// pipe instances can squat the name. Microsoft's pipe docs recommend
// individual rights for this reason.
constexpr DWORD kPipeClientRights =
    FILE_READ_DATA | FILE_WRITE_DATA | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE;

// Read the current user SID with ntdll. No advapi32 call: the core is
// manually mapped into targets where advapi32 is mapped without DllMain, and
// calling it there killed the engine thread on CI.
DWORD current_user_sid(unsigned char* out, DWORD capacity) {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return 0;
    using NtOpenProcessTokenFn = LONG(NTAPI*)(HANDLE, DWORD, PHANDLE);
    using NtQueryInformationTokenFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    auto nt_open = reinterpret_cast<NtOpenProcessTokenFn>(
        GetProcAddress(ntdll, "NtOpenProcessToken"));
    auto nt_query = reinterpret_cast<NtQueryInformationTokenFn>(
        GetProcAddress(ntdll, "NtQueryInformationToken"));
    if (!nt_open || !nt_query) return 0;
    HANDLE token = nullptr;
    if (nt_open(GetCurrentProcess(), TOKEN_QUERY, &token) < 0) return 0;
    DWORD length = 0;
    nt_query(token, 1 /* TokenUser */, nullptr, 0, &length);
    unsigned char buffer[256] = {};
    DWORD sid_length = 0;
    if (length > 0 && length <= sizeof(buffer) &&
        nt_query(token, 1 /* TokenUser */, buffer, length, &length) >= 0) {
        const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer);
        const auto* sid = reinterpret_cast<const unsigned char*>(user->User.Sid);
        const DWORD bytes = 8u + 4u * sid[1];
        if (sid >= buffer && bytes <= sizeof(buffer) - static_cast<size_t>(sid - buffer) &&
            bytes <= capacity) {
            std::memcpy(out, sid, bytes);
            sid_length = bytes;
        }
    }
    CloseHandle(token);
    return sid_length;
}

// Self-relative descriptor built as plain bytes: DACL with the current user
// SID and ALL APPLICATION PACKAGES (S-1-15-2-1), both with the individual
// client rights. Everyone is not allowed and no client can create pipe
// instances. No advapi32 call is made here.
PSECURITY_DESCRIPTOR build_pipe_descriptor() {
    alignas(8) static unsigned char bytes[256] = {};
    static bool built = false;
    if (built) return reinterpret_cast<PSECURITY_DESCRIPTOR>(bytes);
    unsigned char user_sid[SECURITY_MAX_SID_SIZE] = {};
    const DWORD user_sid_length = current_user_sid(user_sid, sizeof(user_sid));
    if (user_sid_length == 0) return nullptr;
    auto put16 = [](unsigned char* at, unsigned short v) {
        at[0] = static_cast<unsigned char>(v & 0xFF);
        at[1] = static_cast<unsigned char>(v >> 8);
    };
    auto put32 = [](unsigned char* at, unsigned int v) {
        at[0] = static_cast<unsigned char>(v & 0xFF);
        at[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
        at[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
        at[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
    };
    const DWORD ace_user_size = 8u + user_sid_length;
    const DWORD ace_app_size = 24u;
    const DWORD acl_size = 8u + ace_user_size + ace_app_size;
    if (20u + acl_size > sizeof(bytes)) return nullptr;
    bytes[0] = 1;                     // Revision
    bytes[1] = 0;
    put16(bytes + 2, 0x8004);         // SE_SELF_RELATIVE | SE_DACL_PRESENT
    put32(bytes + 4, 0);
    put32(bytes + 8, 0);
    put32(bytes + 12, 0);
    put32(bytes + 16, 20);            // Dacl offset
    unsigned char* acl = bytes + 20;
    acl[0] = 2;                       // ACL_REVISION
    acl[1] = 0;
    put16(acl + 2, static_cast<unsigned short>(acl_size));
    put16(acl + 4, 2);                // AceCount
    put16(acl + 6, 0);
    // ACE 1: current user SID, individual client rights.
    unsigned char* ace1 = acl + 8;
    ace1[0] = 0;                      // ACCESS_ALLOWED_ACE_TYPE
    ace1[1] = 0;
    put16(ace1 + 2, static_cast<unsigned short>(ace_user_size));
    put32(ace1 + 4, kPipeClientRights);
    std::memcpy(ace1 + 8, user_sid, user_sid_length);
    // ACE 2: ALL APPLICATION PACKAGES S-1-15-2-1, individual client rights.
    unsigned char* ace2 = ace1 + ace_user_size;
    ace2[0] = 0;
    ace2[1] = 0;
    put16(ace2 + 2, 24);
    put32(ace2 + 4, kPipeClientRights);
    unsigned char* sid2 = ace2 + 8;
    sid2[0] = 1; sid2[1] = 2;         // revision 1, 2 sub-authorities
    sid2[7] = 15;                     // SECURITY_APP_PACKAGE_AUTHORITY
    put32(sid2 + 8, 2);
    put32(sid2 + 12, 1);
    built = true;
    return reinterpret_cast<PSECURITY_DESCRIPTOR>(bytes);
}
}

std::wstring name_for(std::wstring_view stem, uint32_t pid) {
    std::wstring name = L"\\\\.\\pipe\\caesium-";
    name.append(stem);
    name.push_back(L'-');
    name += std::to_wstring(pid);
    return name;
}

PSECURITY_DESCRIPTOR pipe_descriptor() {
    return build_pipe_descriptor();
}

namespace {

// A synchronous ConnectNamedPipe on a worker thread inside a manually
// mapped image was seen hanging forever on Windows Server 2025 (the boot
// trace stops at "creating pipe server" and no server ever appears).
// Overlapped IO keeps the wait bounded and cancellable.
bool wait_for_client(HANDLE pipe, DWORD* last_error, int connect_timeout_ms) {
    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const bool use_overlapped = overlapped.hEvent != nullptr;
    const BOOL connected = ConnectNamedPipe(pipe, use_overlapped ? &overlapped : nullptr);
    DWORD error = connected ? ERROR_SUCCESS : GetLastError();
    if (use_overlapped && !connected && error == ERROR_IO_PENDING) {
        const DWORD wait = WaitForSingleObject(
            overlapped.hEvent,
            connect_timeout_ms > 0 ? static_cast<DWORD>(connect_timeout_ms) : INFINITE);
        if (wait != WAIT_OBJECT_0) {
            CancelIoEx(pipe, &overlapped);
            if (last_error) *last_error = WAIT_TIMEOUT;
            CloseHandle(overlapped.hEvent);
            return false;
        }
        error = ERROR_SUCCESS;
    }
    if (use_overlapped) CloseHandle(overlapped.hEvent);
    // ERROR_PIPE_CONNECTED means a client arrived between create and wait.
    if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED) {
        if (last_error) *last_error = error;
        return false;
    }
    if (last_error) *last_error = ERROR_SUCCESS;
    return true;
}

} // namespace

HANDLE create_server(const std::wstring& pipe_name, DWORD* last_error,
                     int connect_timeout_ms) {
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    PSECURITY_DESCRIPTOR descriptor = pipe_descriptor();
    if (descriptor) {
        attributes.lpSecurityDescriptor = descriptor;
        attributes.bInheritHandle = FALSE;
    }
    HANDLE pipe = CreateNamedPipeW(
        pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        PIPE_UNLIMITED_INSTANCES,
        kBufferSize,
        kBufferSize,
        0,
        descriptor ? &attributes : nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        if (last_error) *last_error = GetLastError();
        return INVALID_HANDLE_VALUE;
    }
    if (!wait_for_client(pipe, last_error, connect_timeout_ms)) {
        CloseHandle(pipe);
        return INVALID_HANDLE_VALUE;
    }
    return pipe;
}

bool reconnect_server(HANDLE pipe, DWORD* last_error, int connect_timeout_ms) {
    if (!valid(pipe)) {
        if (last_error) *last_error = ERROR_INVALID_HANDLE;
        return false;
    }
    if (!DisconnectNamedPipe(pipe)) {
        const DWORD error = GetLastError();
        if (error != ERROR_PIPE_NOT_CONNECTED) {
            if (last_error) *last_error = error;
            return false;
        }
    }
    return wait_for_client(pipe, last_error, connect_timeout_ms);
}

HANDLE connect(const std::wstring& pipe_name, int timeout_ms, DWORD* last_error) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 1);
    DWORD last = ERROR_SUCCESS;

    while (std::chrono::steady_clock::now() < deadline) {
        // Individual rights, not GENERIC_READ | GENERIC_WRITE: generic write
        // includes FILE_CREATE_PIPE_INSTANCE. Identification level stops a
        // fake server from borrowing this process's privileges.
        HANDLE pipe = CreateFileW(pipe_name.c_str(), kPipeClientRights, 0, nullptr, OPEN_EXISTING,
                                  SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            if (last_error) *last_error = ERROR_SUCCESS;
            return pipe;
        }
        last = GetLastError();
        if (last == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(pipe_name.c_str(), 200);
        } else if (last == ERROR_FILE_NOT_FOUND || last == ERROR_PIPE_NOT_CONNECTED) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        } else {
            break;
        }
    }

    if (last_error) *last_error = last;
    return INVALID_HANDLE_VALUE;
}

std::string make_token() {
    unsigned char bytes[32] = {};
    if (BCryptGenRandom(nullptr, bytes, static_cast<ULONG>(sizeof(bytes)),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
        return {};
    }
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(sizeof(bytes) * 2);
    for (const unsigned char byte : bytes) {
        out.push_back(kHex[byte >> 4]);
        out.push_back(kHex[byte & 0x0F]);
    }
    return out;
}

std::wstring token_path(uint32_t pid) {
    return paths::join(paths::app_data_directory(),
                       L"session-" + std::to_wstring(pid) + L".token");
}

bool write_token_file(uint32_t pid, std::string_view token, std::string& error) {
    if (token.empty()) {
        error = "empty session token";
        return false;
    }
    return paths::write_text(token_path(pid), token, error);
}

std::optional<std::string> read_token_file(uint32_t pid) {
    const auto text = paths::read_text(token_path(pid));
    if (!text) return std::nullopt;
    const size_t first = text->find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::nullopt;
    const size_t last = text->find_last_not_of(" \t\r\n");
    return text->substr(first, last - first + 1);
}

void remove_token_file(uint32_t pid) { DeleteFileW(token_path(pid).c_str()); }

bool token_matches(std::string_view expected, std::string_view actual) {
    if (expected.empty() || expected.size() != actual.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < expected.size(); ++i) {
        diff |= static_cast<unsigned char>(expected[i] ^ actual[i]);
    }
    return diff == 0;
}

void cleanup_stale_tokens() {
    const std::wstring directory = paths::app_data_directory();
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        const std::wstring name = it->path().filename().wstring();
        if (name.rfind(L"session-", 0) != 0) continue;
        if (name.size() < 8 || name.compare(name.size() - 6, 6, L".token") != 0) continue;
        const std::wstring pid_text = name.substr(8, name.size() - 8 - 6);
        wchar_t* end_ptr = nullptr;
        const unsigned long pid = wcstoul(pid_text.c_str(), &end_ptr, 10);
        if (pid == 0 || !end_ptr || *end_ptr != 0) continue;
        HANDLE process =
            OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
        if (process) {
            CloseHandle(process);
            continue;
        }
        if (GetLastError() == ERROR_INVALID_PARAMETER) {
            std::error_code remove_error;
            std::filesystem::remove(it->path(), remove_error);
        }
    }
}

bool write_all(HANDLE pipe, std::string_view bytes) {
    size_t written = 0;
    while (written < bytes.size()) {
        DWORD chunk = 0;
        const DWORD requested =
            static_cast<DWORD>(bytes.size() - written > 0x7FFFFFFFu
                                   ? 0x7FFFFFFFu
                                   : bytes.size() - written);
        if (!WriteFile(pipe, bytes.data() + written, requested, &chunk, nullptr)) {
            return false;
        }
        if (chunk == 0) return false;
        written += chunk;
    }
    return true;
}

bool read_exact(HANDLE pipe, void* buffer, size_t bytes) {
    size_t read = 0;
    auto* out = static_cast<char*>(buffer);
    while (read < bytes) {
        DWORD chunk = 0;
        const DWORD requested =
            static_cast<DWORD>(bytes - read > 0x7FFFFFFFu ? 0x7FFFFFFFu : bytes - read);
        if (!ReadFile(pipe, out + read, requested, &chunk, nullptr)) return false;
        if (chunk == 0) return false;
        read += chunk;
    }
    return true;
}

bool valid(HANDLE pipe) { return pipe != INVALID_HANDLE_VALUE && pipe != nullptr; }

// Synchronous pipe handles serialize their I/O, so the workspace must never
// keep a blocking ReadFile pending while another thread writes. Peeking first
// turns the read into an operation that cannot block.
bool available(HANDLE pipe, DWORD& bytes) {
    bytes = 0;
    if (!valid(pipe)) return false;
    return PeekNamedPipe(pipe, nullptr, 0, nullptr, &bytes, nullptr) != FALSE;
}

void close(HANDLE& pipe) {
    if (valid(pipe)) CloseHandle(pipe);
    pipe = INVALID_HANDLE_VALUE;
}

} // namespace cae::pipe
