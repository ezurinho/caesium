#include "common/pipe.hpp"

#include <chrono>
#include <sddl.h>
#include <thread>

namespace cae::pipe {

void (*g_pipe_trace)(const char* text) = nullptr;

namespace {
void trace(const char* text) {
    if (g_pipe_trace) g_pipe_trace(text);
}
constexpr DWORD kBufferSize = 64u * 1024u;

// The default pipe DACL gives Everyone read access only. The injected core
// needs a duplex pipe: Roblox Store/MSIX builds and low-integrity hosts run in
// an AppContainer, so the server grants full access to Everyone and to ALL
// APPLICATION PACKAGES (S-1-15-2-1) explicitly. Without this the client's
// CreateFileW with GENERIC_WRITE fails with ERROR_ACCESS_DENIED and the
// workspace reports "could not reach the core pipe".
constexpr wchar_t kPipeSddl[] = L"D:(A;;GA;;;WD)(A;;GA;;;AC)";
}

std::wstring name_for(std::wstring_view stem, uint32_t pid) {
    std::wstring name = L"\\\\.\\pipe\\caesium-";
    name.append(stem);
    name.push_back(L'-');
    name += std::to_wstring(pid);
    return name;
}

PSECURITY_DESCRIPTOR pipe_descriptor() {
    // Exact self-relative descriptor that ConvertStringSecurityDescriptor(
    // "D:(A;;GA;;;WD)(A;;GA;;;AC)") produces: length 72 bytes.
    //   SECURITY_DESCRIPTOR (20) + ACL header (8) + ACE Everyone (20) +
    //   ACE ALL APPLICATION PACKAGES (24).
    alignas(8) static unsigned char bytes[72] = {};
    static bool built = false;
    if (built) return reinterpret_cast<PSECURITY_DESCRIPTOR>(bytes);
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
    put16(acl + 2, 52);               // AclSize
    put16(acl + 4, 2);                // AceCount
    put16(acl + 6, 0);
    // ACE 1: Everyone S-1-1-0, GENERIC_ALL.
    unsigned char* ace1 = acl + 8;
    ace1[0] = 0;
    ace1[1] = 0;
    put16(ace1 + 2, 20);
    put32(ace1 + 4, 0x10000000);
    unsigned char* sid1 = ace1 + 8;
    sid1[0] = 1; sid1[1] = 1;         // revision 1, 1 sub-authority
    sid1[7] = 1;                      // SECURITY_WORLD_SID_AUTHORITY
    put32(sid1 + 8, 0);               // SECURITY_WORLD_RID
    // ACE 2: ALL APPLICATION PACKAGES S-1-15-2-1, GENERIC_ALL.
    unsigned char* ace2 = ace1 + 20;
    ace2[0] = 0;
    ace2[1] = 0;
    put16(ace2 + 2, 24);
    put32(ace2 + 4, 0x10000000);
    unsigned char* sid2 = ace2 + 8;
    sid2[0] = 1; sid2[1] = 2;         // revision 1, 2 sub-authorities
    sid2[7] = 15;                     // SECURITY_APP_PACKAGE_AUTHORITY
    put32(sid2 + 8, 2);
    put32(sid2 + 12, 1);
    built = true;
    return reinterpret_cast<PSECURITY_DESCRIPTOR>(bytes);
}

HANDLE create_server(const std::wstring& pipe_name, DWORD* last_error) {
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    // A self-relative security descriptor built here as plain bytes: DACL with
    // Everyone (S-1-1-0) and ALL APPLICATION PACKAGES (S-1-15-2-1), both
    // GENERIC_ALL. ConvertStringSecurityDescriptorToSecurityDescriptorW lives in
    // advapi32 and terminated the engine thread when the core is manually mapped
    // into a bare target (advapi32 mapped there has no DllMain run); building the
    // bytes needs no API call at all. CreateNamedPipeW copies them.
    PSECURITY_DESCRIPTOR descriptor = pipe_descriptor();
    if (descriptor) {
        attributes.lpSecurityDescriptor = descriptor;
        attributes.bInheritHandle = FALSE;
    }
    trace("pipe: CreateNamedPipe");
    HANDLE pipe = INVALID_HANDLE_VALUE;
    __try {
        pipe = CreateNamedPipeW(
            pipe_name.c_str(),
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            PIPE_UNLIMITED_INSTANCES,
            kBufferSize,
            kBufferSize,
            0,
            descriptor ? &attributes : nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        trace("pipe: CreateNamedPipe raised an exception");
        pipe = INVALID_HANDLE_VALUE;
    }
    // descriptor is a static buffer, not a LocalAlloc block: nothing to free.
    trace(pipe == INVALID_HANDLE_VALUE ? "pipe: CreateNamedPipe returned invalid" : "pipe: ConnectNamedPipe wait");
    if (pipe == INVALID_HANDLE_VALUE) {
        if (last_error) *last_error = GetLastError();
        return INVALID_HANDLE_VALUE;
    }

    const BOOL connected = ConnectNamedPipe(pipe, nullptr);
    if (!connected) {
        const DWORD error = GetLastError();
        // ERROR_PIPE_CONNECTED means a client arrived between create and wait.
        if (error != ERROR_PIPE_CONNECTED) {
            if (last_error) *last_error = error;
            CloseHandle(pipe);
            return INVALID_HANDLE_VALUE;
        }
    }
    if (last_error) *last_error = ERROR_SUCCESS;
    return pipe;
}

HANDLE connect(const std::wstring& pipe_name, int timeout_ms, DWORD* last_error) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms > 0 ? timeout_ms : 1);
    DWORD last = ERROR_SUCCESS;

    while (std::chrono::steady_clock::now() < deadline) {
        HANDLE pipe = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                  OPEN_EXISTING, 0, nullptr);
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
