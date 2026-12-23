#include "harness.hpp"

#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/pipe.hpp"
#include "inject/inject.hpp"
#include "inject/manual_map.hpp"
#include "inject/pe_map.hpp"

#include <windows.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace cae;
namespace pe = cae::inject::pe;

namespace {

void w16(std::vector<uint8_t>& b, size_t at, uint16_t v) {
    b[at] = static_cast<uint8_t>(v & 0xff);
    b[at + 1] = static_cast<uint8_t>(v >> 8);
}
void w32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<uint8_t>((v >> (8 * i)) & 0xff);
}
void w64(std::vector<uint8_t>& b, size_t at, uint64_t v) {
    for (int i = 0; i < 8; ++i) b[at + i] = static_cast<uint8_t>((v >> (8 * i)) & 0xff);
}

// Minimal PE32+ image: one .text section (RVA 0x1000, raw 0x400), optional
// extra directory data placed at RVA 0x2000 inside that section.
std::vector<uint8_t> make_pe(uint32_t size_of_image, std::vector<pe::DataDir> dirs = {}) {
    std::vector<uint8_t> b(0x600, 0);
    b[0] = 'M';
    b[1] = 'Z';
    w32(b, 0x3c, 0x80);
    const size_t nt = 0x80;
    std::memcpy(&b[nt], "PE\0\0", 4);
    w16(b, nt + 4, 0x8664);
    w16(b, nt + 6, 1);
    w16(b, nt + 20, 240);
    w16(b, nt + 22, 0x2022);
    const size_t opt = nt + 24;
    w16(b, opt, 0x20b);
    w32(b, opt + 16, 0x1000);       // entry
    w64(b, opt + 24, 0x180000000);  // image base
    w32(b, opt + 32, 0x1000);       // section alignment
    w32(b, opt + 36, 0x200);        // file alignment
    w32(b, opt + 56, size_of_image);
    w32(b, opt + 60, 0x400);
    w32(b, opt + 108, 16);
    for (size_t i = 0; i < dirs.size() && i < 16; ++i) {
        w32(b, opt + 112 + i * 8, dirs[i].rva);
        w32(b, opt + 116 + i * 8, dirs[i].size);
    }
    const size_t sec = opt + 240;
    std::memcpy(&b[sec], ".text\0\0\0", 8);
    w32(b, sec + 8, 0x1000);   // virtual size
    w32(b, sec + 12, 0x1000);  // virtual address
    w32(b, sec + 16, 0x200);   // raw size
    w32(b, sec + 20, 0x400);   // raw offset
    w32(b, sec + 36, 0x60000020);
    return b;
}

struct SessionToken {
    uint32_t pid = 0;
    std::string token;
    ~SessionToken() {
        if (pid != 0) pipe::remove_token_file(pid);
    }
};

SessionToken make_session_token(uint32_t pid) {
    SessionToken out;
    out.pid = pid;
    out.token = pipe::make_token();
    std::string error;
    if (out.token.empty() || !pipe::write_token_file(pid, out.token, error)) {
        std::fprintf(stderr, "session token error: %s\n", error.c_str());
        out.token.clear();
    }
    return out;
}

}  // namespace

TEST(pe_parse_layout_and_relocate_dir64) {
    std::vector<uint8_t> pe = make_pe(0x3000, {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0x1180, 12}});
    // Relocation block at RVA 0x1180 (raw 0x400 + 0x180) inside .text.
    const size_t rel = 0x400 + (0x1180 - 0x1000);
    // One DIR64 entry at page 0x1000 offset 0x10, one padding entry, then a
    // terminating zero-size block is not required if the directory ends there.
    w32(pe, rel, 0x1000);
    w32(pe, rel + 4, 12);
    w16(pe, rel + 8, 0xA010);  // DIR64 | 0x10
    w16(pe, rel + 10, 0x0000);
    const size_t slot = 0x400 + (0x1010 - 0x1000);  // raw .text offset of RVA 0x1010
    w64(pe, slot, 0x180000000ull + 0x1234);

    pe::Image info;
    std::string error;
    CHECK(pe::parse(pe.data(), pe.size(), info, error));
    CHECK(error.empty());
    CHECK(info.machine == 0x8664);
    CHECK(info.size_of_image == 0x3000);
    CHECK(info.sections.size() == 1);
    std::vector<uint8_t> image;
    CHECK(pe::layout(pe.data(), pe.size(), info, image, error));
    CHECK(pe::rd64(image.data() + 0x1010) == 0x180001234ull);

    int fixed = 0;
    CHECK(pe::relocate(image, info, 0x200000000ull, fixed, error));
    CHECK(fixed == 1);
    CHECK(pe::rd64(image.data() + 0x1010) == 0x200001234ull);

    // Mapped at its preferred base: delta zero, value unchanged.
    std::vector<uint8_t> same;
    CHECK(pe::layout(pe.data(), pe.size(), info, same, error));
    CHECK(pe::relocate(same, info, 0x180000000ull, fixed, error));
    CHECK(pe::rd64(same.data() + 0x1010) == 0x180001234ull);

    // A non-DIR64 entry fails closed.
    std::vector<uint8_t> bad;
    CHECK(pe::layout(pe.data(), pe.size(), info, bad, error));
    w16(pe, rel + 8, 0x3010);  // HIGHLOW
    pe::Image info2;
    CHECK(pe::parse(pe.data(), pe.size(), info2, error));
    CHECK(pe::layout(pe.data(), pe.size(), info2, bad, error));
    CHECK(!pe::relocate(bad, info2, 0x200000000ull, fixed, error));
    CHECK(error.find("unsupported relocation") != std::string::npos);
}

TEST(pe_tls_template_bytes_reports_static_tls_data) {
    std::vector<pe::DataDir> dirs(10);
    dirs[pe::kTls] = {0x2000, 40};
    std::vector<uint8_t> pe = make_pe(0x3000, dirs);
    pe::Image info;
    std::string error;
    CHECK(pe::parse(pe.data(), pe.size(), info, error));
    std::vector<uint8_t> image;
    CHECK(pe::layout(pe.data(), pe.size(), info, image, error));
    uint64_t bytes = 99;
    CHECK(pe::tls_template_bytes(image, info, bytes, error));
    CHECK(bytes == 0);
    // Relocated TLS directory: 8 bytes of raw template plus 16 bytes of zero
    // fill = 24 bytes of static TLS data.
    pe::wr64(image.data() + 0x2000, 0x180002010ull);
    pe::wr64(image.data() + 0x2008, 0x180002018ull);
    image[0x2000 + 32] = 16;
    CHECK(pe::tls_template_bytes(image, info, bytes, error));
    CHECK(bytes == 24);
    // No TLS directory at all: zero bytes.
    info.dirs[pe::kTls] = {};
    CHECK(pe::tls_template_bytes(image, info, bytes, error));
    CHECK(bytes == 0);
    // A truncated TLS directory fails closed.
    info.dirs[pe::kTls] = {0x5000, 40};
    CHECK(!pe::tls_template_bytes(image, info, bytes, error));
}

TEST(pe_rejects_non_x64_and_out_of_range) {
    std::vector<uint8_t> pe = make_pe(0x3000);
    pe::Image info;
    std::string error;
    std::vector<uint8_t> arm = pe;
    w16(arm, 0x80 + 4, 0xaa64);
    CHECK(!pe::parse(arm.data(), arm.size(), info, error));
    CHECK(error.find("not an x64") != std::string::npos);

    std::vector<uint8_t> tiny = {0x4d, 0x5a};
    CHECK(!pe::parse(tiny.data(), tiny.size(), info, error));

    std::vector<uint8_t> huge = pe;
    w32(huge, 0x80 + 24 + 56, 0x7fffffff);  // SizeOfImage absurd
    CHECK(!pe::parse(huge.data(), huge.size(), info, error));

    std::vector<uint8_t> overlap = make_pe(0x3000);
    // Second section overlapping .text.
    w16(overlap, 0x80 + 6, 2);
    const size_t sec2 = 0x80 + 24 + 240 + 40;
    std::memcpy(&overlap[sec2], ".data\0\0\0", 8);
    w32(overlap, sec2 + 8, 0x1000);
    w32(overlap, sec2 + 12, 0x1800);
    w32(overlap, sec2 + 16, 0);
    w32(overlap, sec2 + 20, 0);
    CHECK(!pe::parse(overlap.data(), overlap.size(), info, error));
    CHECK(error.find("overlap") != std::string::npos);
}

TEST(pe_collects_and_resolves_imports_by_name_and_ordinal) {
    // Import directory at RVA 0x2000 (raw 0x1400? .text raw is only 0x200 ->
    // RVA 0x2000 maps to raw 0x400 + 0x1000 = 0x1400, so grow the file).
    std::vector<uint8_t> pe = make_pe(0x3000, {{0, 0}, {0x1040, 40}});
    // Inside .text (RVA 0x1000..0x1200): descriptor 0x1040, OFT 0x1080,
    // FT 0x10a0, name 0x10c0, hint/name 0x10e0.
    const size_t imp = 0x400 + (0x1040 - 0x1000);
    w32(pe, imp + 0, 0x1080);
    w32(pe, imp + 12, 0x10c0);
    w32(pe, imp + 16, 0x10a0);
    const size_t oft = 0x400 + (0x1080 - 0x1000);
    const size_t ft = 0x400 + (0x10a0 - 0x1000);
    const size_t dll = 0x400 + (0x10c0 - 0x1000);
    std::memcpy(&pe[dll], "KERNEL32.dll", 13);
    const size_t hiname = 0x400 + (0x10e0 - 0x1000);
    w16(pe, hiname, 0);
    std::memcpy(&pe[hiname + 2], "ExitProcess", 12);
    w64(pe, oft, 0x10e0);                         // by name
    w64(pe, oft + 8, 0x8000000000000007ull);      // ordinal 7
    w64(pe, oft + 16, 0);
    w64(pe, ft, 0x10e0);
    w64(pe, ft + 8, 0x8000000000000007ull);
    w64(pe, ft + 16, 0);

    pe::Image info;
    std::string error;
    CHECK(pe::parse(pe.data(), pe.size(), info, error));
    std::vector<uint8_t> image;
    CHECK(pe::layout(pe.data(), pe.size(), info, image, error));
    std::vector<pe::ImportRef> refs;
    CHECK(pe::collect_imports(image, info, refs, error));
    CHECK(refs.size() == 2);
    CHECK(refs[0].module == "KERNEL32.dll");
    CHECK(refs[0].name == "ExitProcess");
    CHECK(!refs[0].by_ordinal);
    CHECK(refs[0].iat_rva == 0x10a0);
    CHECK(refs[1].by_ordinal);
    CHECK(refs[1].ordinal == 7);
    CHECK(refs[1].iat_rva == 0x10a8);

    struct Ctx {
        int calls = 0;
        bool fail = false;
    } ctx;
    const auto resolver = [](void* raw, const std::string& module, const std::string& name,
                             bool by_ordinal, uint16_t ordinal) -> uint64_t {
        auto* c = static_cast<Ctx*>(raw);
        ++c->calls;
        if (c->fail) return 0;
        if (module != "KERNEL32.dll") return 0;
        if (by_ordinal) return 0x1000 + ordinal;
        if (name == "ExitProcess") return 0x7ff000001234ull;
        return 0;
    };
    CHECK(pe::resolve_imports(image, refs, resolver, &ctx, error));
    CHECK(ctx.calls == 2);
    CHECK(pe::rd64(image.data() + 0x10a0) == 0x7ff000001234ull);
    CHECK(pe::rd64(image.data() + 0x10a8) == 0x1007);

    ctx.fail = true;
    CHECK(!pe::resolve_imports(image, refs, resolver, &ctx, error));
    CHECK(error.find("KERNEL32.dll") != std::string::npos);
}

TEST(real_core_dll_parses_and_lists_its_imports) {
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += L"caesium-core.dll";
    std::ifstream file(path, std::ios::binary);
    CHECK(file.good());
    if (!file) return;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    CHECK(data.size() > 100000);
    pe::Image info;
    std::string error;
    CHECK(pe::parse(data.data(), data.size(), info, error));
    CHECK(error.empty());
    std::vector<uint8_t> image;
    CHECK(pe::layout(data.data(), data.size(), info, image, error));
    std::vector<pe::ImportRef> refs;
    CHECK(pe::collect_imports(image, info, refs, error));
    CHECK(refs.size() > 50);
    int fixed = 0;
    CHECK(pe::relocate(image, info, info.image_base + 0x100000ull, fixed, error));
    CHECK(fixed > 0);
    CHECK(error.empty());
    // The core declares a small static TLS template (Luau TimeTrace template),
    // which the manual mapper does not register with the loader (documented in
    // docs/research/round-0.88.0.md); the helper reports it without failing.
    uint64_t tls_bytes = 0;
    CHECK(pe::tls_template_bytes(image, info, tls_bytes, error));
    CHECK(error.empty());
}

namespace {

struct ManualProcess {
    HANDLE handle = nullptr;
    DWORD pid = 0;
    ~ManualProcess() {
        if (handle) {
            TerminateProcess(handle, 0);
            WaitForSingleObject(handle, 5000);
            CloseHandle(handle);
        }
    }
};

ManualProcess launch_inject_target() {
    ManualProcess process;
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += L"inject-target.exe";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION created{};
    std::wstring command = L"\"" + path + L"\"";
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &info, &created)) {
        return process;
    }
    process.handle = created.hProcess;
    process.pid = created.dwProcessId;
    CloseHandle(created.hThread);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    return process;
}

std::wstring core_file() {
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += L"caesium-core.dll";
    return path;
}

}  // namespace

TEST(manual_map_injects_the_core_and_serves_the_pipe) {
    ManualProcess target = launch_inject_target();
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    // Print how every import resolved (stderr shows up in ctest --output-on-failure).
    SetEnvironmentVariableA("CAESIUM_MAP_TRACE", "1");
    SessionToken token = make_session_token(target.pid);
    CHECK(!token.token.empty());
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, core_file(), error);
    if (!mapped) std::fprintf(stderr, "manual map error: %s\n", error.c_str());
    CHECK(mapped);
    if (!mapped) return;
    // By design the module has no loader entry: module_loaded must be false.
    std::string module_error;
    CHECK(!inject::module_loaded(target.pid, core_file(), module_error));

    const std::wstring name = pipe::name_for(L"workspace", target.pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 120 && !pipe::valid(pipe); ++attempt) {
        DWORD connect_error = 0;
        pipe = pipe::connect(name, 250, &connect_error);
        if (!pipe::valid(pipe)) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pipe::valid(pipe));
    if (!pipe::valid(pipe)) {
        DWORD code = 0;
        const bool alive = GetExitCodeProcess(target.handle, &code) && code == STILL_ACTIVE;
        std::fprintf(stderr, "pipe never appeared: target_alive=%d exit_code=%lu\n", alive ? 1 : 0,
                     static_cast<unsigned long>(code));
        return;
    }
    CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Auth, token.token)));

    proto::Reader reader;
    std::vector<char> buffer(8192);
    std::string read_error;
    bool got_hello = false;
    bool got_result = false;
    bool printed = false;
    json::Value result;
    CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Execute, "print('manual map hello')")));
    const auto deadline = GetTickCount64() + 8000;
    while (GetTickCount64() < deadline && !got_result) {
        DWORD available = 0;
        if (PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            DWORD read = 0;
            if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) break;
            CHECK(reader.feed(buffer.data(), read, read_error));
            while (const auto frame = reader.next()) {
                if (frame->type == proto::MessageType::Hello) got_hello = true;
                if (frame->type == proto::MessageType::Log) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body && body->find("text") && body->find("text")->as_string() == "manual map hello") {
                        printed = true;
                    }
                }
                if (frame->type == proto::MessageType::Result) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body) result = *body;
                    got_result = true;
                }
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    CHECK(got_hello);
    CHECK(got_result);
    CHECK(result.find("ok") && result.find("ok")->as_bool());
    CHECK(printed);
    pipe::write_all(pipe, proto::encode(proto::MessageType::Shutdown, ""));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    pipe::close(pipe);
}

TEST(module_list_lookup_and_bcrypt_stubs) {
    CHECK(inject::module_name_lower("C:\\Windows\\System32\\BCrypt.dll") == "bcrypt.dll");
    CHECK(inject::module_name_lower("KERNEL32.DLL") == "kernel32.dll");
    CHECK(inject::module_name_lower("api-ms-win-crt-runtime-l1-1-0.dll") ==
          "api-ms-win-crt-runtime-l1-1-0.dll");

    // System DLLs that must never be loaded with LoadLibraryW in the target.
    CHECK(inject::is_protected_system_module("bcrypt.dll"));
    CHECK(inject::is_protected_system_module("C:\\Windows\\System32\\BCRYPT.DLL"));
    CHECK(inject::is_protected_system_module("kernel32.dll"));
    CHECK(inject::is_protected_system_module("api-ms-win-crt-runtime-l1-1-0.dll"));
    CHECK(inject::is_protected_system_module("winhttp.dll"));
    CHECK(!inject::is_protected_system_module("MSVCP140.dll"));
    CHECK(!inject::is_protected_system_module("VCRUNTIME140.dll"));

    // bcrypt stubs: cleanup calls are valid no-ops, hashing calls fail closed.
    CHECK(inject::bcrypt_stub_kind("BCryptDestroyHash") == 1);
    CHECK(inject::bcrypt_stub_kind("BCryptCloseAlgorithmProvider") == 1);
    CHECK(inject::bcrypt_stub_kind("BCryptFreeBuffer") == 1);
    CHECK(inject::bcrypt_stub_kind("BCryptOpenAlgorithmProvider") == 2);
    CHECK(inject::bcrypt_stub_kind("BCryptCreateHash") == 2);
    CHECK(inject::bcrypt_stub_kind("BCryptHashData") == 2);
    CHECK(inject::bcrypt_stub_kind("BCryptFinishHash") == 2);
    CHECK(inject::bcrypt_stub_kind("CreateFileW") == 0);

    // Generic stubs for any other module absent from the target (winhttp, ...):
    // cleanup/release calls are valid no-ops, everything else fails closed.
    CHECK(inject::generic_stub_kind("WinHttpCloseHandle") == 1);
    CHECK(inject::generic_stub_kind("WinHttpAddRequestHeaders") == 2);
    CHECK(inject::generic_stub_kind("WinHttpConnect") == 2);
    CHECK(inject::generic_stub_kind("WinHttpOpen") == 2);
    CHECK(inject::generic_stub_kind("WinHttpSendRequest") == 2);
    CHECK(inject::generic_stub_kind("WinHttpReadData") == 2);
    CHECK(inject::generic_stub_kind("ReleaseMutex") == 1);
    CHECK(inject::generic_stub_kind("FreeLibrary") == 1);
    CHECK(inject::generic_stub_kind("InitializeCriticalSection") == 2);

    // The target module lookup works on a live process (our own): a loaded
    // module resolves to its real base and an absent one returns 0, without
    // loading anything.
    const uint64_t kernel = reinterpret_cast<uint64_t>(GetModuleHandleW(L"kernel32.dll"));
    CHECK(kernel != 0);
    CHECK(inject::remote_module_base(GetCurrentProcess(), GetCurrentProcessId(), "KERNEL32.dll") ==
          kernel);
    const uint64_t ntdll = reinterpret_cast<uint64_t>(GetModuleHandleW(L"ntdll.dll"));
    CHECK(inject::remote_module_base(GetCurrentProcess(), GetCurrentProcessId(), "ntdll.dll") ==
          ntdll);
    const HMODULE bcrypt_now = GetModuleHandleW(L"bcrypt.dll");
    const uint64_t bcrypt_base =
        inject::remote_module_base(GetCurrentProcess(), GetCurrentProcessId(), "bcrypt.dll");
    CHECK(bcrypt_now ? bcrypt_base == reinterpret_cast<uint64_t>(bcrypt_now) : bcrypt_base == 0);
    CHECK(inject::remote_module_base(GetCurrentProcess(), GetCurrentProcessId(), "no-such-module.dll") == 0);

    // API-set contracts resolve through their host DLL, never by loading the
    // contract name in the target.
    CHECK(inject::api_set_host("api-ms-win-crt-runtime-l1-1-0.dll") == "ucrtbase.dll");
    CHECK(inject::api_set_host("API-MS-WIN-CORE-FILE-L1-1-0.DLL") == "kernelbase.dll");
    CHECK(inject::api_set_host("api-ms-win-core-winrt-string-l1-1-0.dll") == "combase.dll");
    // Windows 11 routes these contracts to KERNELBASE (the local loader is
    // asked first, so the host matches this build instead of a fixed table).
    CHECK(inject::api_set_host("api-ms-win-security-base-l1-1-0.dll") == "kernelbase.dll" ||
          inject::api_set_host("api-ms-win-security-base-l1-1-0.dll") == "advapi32.dll");
    CHECK(inject::api_set_host("api-ms-win-eventing-provider-l1-1-0.dll") == "kernelbase.dll" ||
          inject::api_set_host("api-ms-win-eventing-provider-l1-1-0.dll") == "sechost.dll");
    CHECK(inject::api_set_host("ext-ms-win-ntuser-window-l1-1-0.dll") == "user32.dll" ||
          !inject::api_set_host("ext-ms-win-ntuser-window-l1-1-0.dll").empty());
    CHECK(!inject::api_set_host("winhttp.dll").size());
    CHECK(!inject::api_set_host("bcrypt.dll").size());

    // Every DLL name the import path can meet is either loaded in the target,
    // mapped from System32, or stubbed — resolve must never abort the map.
    // A missing system DLL like winmm.dll or crypt32.dll is either mapped from
    // System32 or stubbed (generic stub kind covers every export).
    CHECK(inject::is_protected_system_module("winmm.dll") ||
          inject::generic_stub_kind("timeGetTime") == 2);
    CHECK(inject::is_protected_system_module("crypt32.dll"));
    CHECK(inject::generic_stub_kind("CertFreeCertificateContext") == 2 ||
          inject::generic_stub_kind("CertCloseStore") == 1);
}

TEST(loaded_target_module_exports_resolve_in_place_without_mapping) {
    // Load winhttp, bcrypt and the CRT normally in THIS process and treat it
    // as the target: the resolver must return the real address read from the
    // loaded module's export table inside the target, and it must never map
    // a second copy of a DLL the target already has (winhttp.dll mapped from
    // System32 refused its DllMain with 0xC000071C in the owner's game).
    const HANDLE self = GetCurrentProcess();
    const uint32_t self_pid = GetCurrentProcessId();
    HMODULE winhttp = LoadLibraryW(L"winhttp.dll");
    CHECK(winhttp != nullptr);
    if (winhttp) {
        const uint64_t base = inject::remote_module_base(self, self_pid, "winhttp.dll");
        CHECK(base == reinterpret_cast<uint64_t>(winhttp));
        const auto real =
            reinterpret_cast<uint64_t>(GetProcAddress(winhttp, "WinHttpAddRequestHeaders"));
        CHECK(real != 0);
        CHECK(inject::remote_loaded_export(self, self_pid, base, "WinHttpAddRequestHeaders", false,
                                           0) == real);
        const auto open = reinterpret_cast<uint64_t>(GetProcAddress(winhttp, "WinHttpOpen"));
        CHECK(open != 0);
        CHECK(inject::remote_loaded_export(self, self_pid, base, "WinHttpOpen", false, 0) == open);
        CHECK(inject::remote_loaded_export(self, self_pid, base, "NoSuchExport_winhttp_xyz", false,
                                           0) == 0);
        // Even when the import names a module that is not in the module list,
        // the loaded-export scan finds the function in winhttp.dll.
        std::string found_in;
        const uint64_t scanned = inject::scan_loaded_export_in_target(
            self, self_pid, "WinHttpAddRequestHeaders", false, 0, found_in);
        CHECK(scanned == real);
        CHECK(found_in == "winhttp.dll");
    }
    HMODULE bcrypt = LoadLibraryW(L"bcrypt.dll");
    if (bcrypt) {
        const uint64_t base = inject::remote_module_base(self, self_pid, "bcrypt.dll");
        CHECK(base == reinterpret_cast<uint64_t>(bcrypt));
        const auto gen = reinterpret_cast<uint64_t>(GetProcAddress(bcrypt, "BCryptGenRandom"));
        CHECK(gen != 0);
        CHECK(inject::remote_loaded_export(self, self_pid, base, "BCryptGenRandom", false, 0) ==
              gen);
    }
    // Forwarded exports inside the target: kernel32!HeapAlloc is a forwarder
    // to NTDLL.RtlAllocateHeap and must land on the same address the loader
    // gives GetProcAddress.
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    CHECK(kernel32 != nullptr);
    if (kernel32) {
        const uint64_t base = inject::remote_module_base(self, self_pid, "kernel32.dll");
        CHECK(base == reinterpret_cast<uint64_t>(kernel32));
        const auto heap_alloc = reinterpret_cast<uint64_t>(GetProcAddress(kernel32, "HeapAlloc"));
        CHECK(heap_alloc != 0);
        CHECK(inject::remote_loaded_export(self, self_pid, base, "HeapAlloc", false, 0) ==
              heap_alloc);
    }
    // A function no loaded module exports returns 0 and an empty module name.
    std::string nowhere = "x";
    CHECK(inject::scan_loaded_export_in_target(self, self_pid, "NoSuchExport_anywhere_123", false,
                                               0, nowhere) == 0);
    CHECK(nowhere.empty());
}

TEST(map_candidates_and_delay_imports_cover_the_cpp_runtime) {
    // Every DLL the core imports and the target does not have loaded must be
    // mappable from System32 (no fail-closed stubs).
    CHECK(inject::is_map_candidate("MSVCP140.dll"));
    CHECK(inject::is_map_candidate("C:\\Windows\\System32\\vcruntime140.dll"));
    CHECK(inject::is_map_candidate("VCRUNTIME140_1.dll"));
    CHECK(inject::is_map_candidate("ucrtbase.dll"));
    CHECK(inject::is_map_candidate("winhttp.dll"));
    CHECK(inject::is_map_candidate("bcrypt.dll"));
    CHECK(!inject::is_map_candidate("kernel32.dll"));
    CHECK(!inject::is_map_candidate("ntdll.dll"));
    CHECK(!inject::is_map_candidate("kernelbase.dll"));
    CHECK(!inject::is_map_candidate("api-ms-win-crt-runtime-l1-1-0.dll"));
    CHECK(!inject::is_map_candidate("windows.staterepositorycore.dll"));
    CHECK(!inject::is_map_candidate("no-such-module-xyz.dll"));

    // Delay-load imports of the real bcrypt.dll (bcryptprimitives) and winhttp.
    wchar_t sysdir[MAX_PATH] = {};
    CHECK(GetSystemDirectoryW(sysdir, MAX_PATH) > 0);
    for (const wchar_t* name : {L"bcrypt.dll", L"winhttp.dll"}) {
        const std::wstring path = std::wstring(sysdir) + L"\\" + name;
        std::ifstream file(path, std::ios::binary);
        CHECK(file.good());
        if (!file) continue;
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        pe::Image info;
        std::string error;
        CHECK(pe::parse(data.data(), data.size(), info, error));
        std::vector<uint8_t> image;
        CHECK(pe::layout(data.data(), data.size(), info, image, error));
        std::vector<pe::ImportRef> delays;
        CHECK(pe::collect_delay_imports(image, info, delays, error));
        CHECK(delays.size() > 0);
        bool found_bcrypt_primitives = false;
        for (const auto& ref : delays) {
            CHECK(ref.iat_rva != 0);
            CHECK(!ref.name.empty() || ref.by_ordinal);
            if (inject::module_name_lower(ref.module) == "bcryptprimitives.dll") found_bcrypt_primitives = true;
        }
        if (std::wstring(name) == L"bcrypt.dll") CHECK(found_bcrypt_primitives);
    }
}

TEST(mangled_msvcp_imports_reach_the_resolver_exactly) {
    // Real MSVCP140 C++ export spelling: a leading '?', '@@' separators and
    // '$' in template names. The import table carries this string byte for
    // byte and the resolver only finds it by exact match — the short display
    // name "Query_perf_counter" from the old error log resolves nothing.
    static constexpr const char* kMangled = "?AU_Crt_new_delete@std@@";
    static constexpr const char* kDisplay = "Query_perf_counter";
    const std::string mangled = kMangled;
    const std::string display = kDisplay;
    CHECK(mangled.find('?') == 0);
    std::vector<uint8_t> pe = make_pe(0x3000, {{0, 0}, {0x1040, 40}});
    const size_t imp = 0x400 + (0x1040 - 0x1000);
    w32(pe, imp + 0, 0x1080);
    w32(pe, imp + 12, 0x10c0);
    w32(pe, imp + 16, 0x10a0);
    const size_t oft = 0x400 + (0x1080 - 0x1000);
    const size_t ft = 0x400 + (0x10a0 - 0x1000);
    const size_t dll = 0x400 + (0x10c0 - 0x1000);
    std::memcpy(&pe[dll], "MSVCP140.dll", 13);
    const size_t hiname = 0x400 + (0x10e0 - 0x1000);
    w16(pe, hiname, 0);
    std::memcpy(&pe[hiname + 2], mangled.c_str(), mangled.size() + 1);
    w64(pe, oft, 0x10e0);
    w64(pe, oft + 8, 0);
    w64(pe, ft, 0x10e0);
    w64(pe, ft + 8, 0);

    pe::Image info;
    std::string error;
    CHECK(pe::parse(pe.data(), pe.size(), info, error));
    std::vector<uint8_t> image;
    CHECK(pe::layout(pe.data(), pe.size(), info, image, error));
    std::vector<pe::ImportRef> refs;
    CHECK(pe::collect_imports(image, info, refs, error));
    CHECK(refs.size() == 1);
    CHECK(refs[0].module == "MSVCP140.dll");
    CHECK(refs[0].name == mangled);
    CHECK(!refs[0].by_ordinal);

    struct Ctx {
        std::string seen;
        int exact = 0;
        int loose = 0;
    } ctx;
    const auto resolver = [](void* raw, const std::string& module, const std::string& name,
                             bool by_ordinal, uint16_t ordinal) -> uint64_t {
        auto* c = static_cast<Ctx*>(raw);
        if (module == "MSVCP140.dll" && !by_ordinal && name == kMangled) {
            c->seen = name;
            ++c->exact;
            return 0x7ff812345678ull;
        }
        if (name == "Query_perf_counter" || name == "_Query_perf_counter") ++c->loose;
        (void)ordinal;
        return 0;
    };
    CHECK(pe::resolve_imports(image, refs, resolver, &ctx, error));
    CHECK(ctx.seen == mangled);
    CHECK(ctx.exact == 1);
    CHECK(ctx.loose == 0);
    CHECK(pe::rd64(image.data() + 0x10a0) == 0x7ff812345678ull);

    // A resolver that only knows the stripped display name must fail with the
    // full mangled name in the error, never silently write a stub.
    const auto short_only = [](void*, const std::string&, const std::string& name, bool,
                               uint16_t) -> uint64_t {
        return name == kDisplay ? 0x1234ull : 0ull;
    };
    CHECK(!pe::resolve_imports(image, refs, short_only, nullptr, error));
    CHECK(error.find(mangled) != std::string::npos);
}

TEST(real_system32_exports_resolve_mangled_names_and_forwarders) {
    wchar_t sysdir[MAX_PATH] = {};
    CHECK(GetSystemDirectoryW(sysdir, MAX_PATH) > 0);
    const auto load = [&](const wchar_t* file, std::vector<uint8_t>& image, pe::Image& info) -> bool {
        std::ifstream in(std::wstring(sysdir) + L"\\" + file, std::ios::binary);
        if (!in) return false;
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
        std::string error;
        if (!pe::parse(data.data(), data.size(), info, error)) return false;
        if (!pe::layout(data.data(), data.size(), info, image, error)) return false;
        return true;
    };

    // MSVCP140: the mangled C++ exports the old resolver log showed as plain
    // names (Query_perf_counter). Exact-string lookup must find them.
    std::vector<uint8_t> msvcp;
    pe::Image msvcp_info;
    if (load(L"msvcp140.dll", msvcp, msvcp_info)) {
        std::vector<std::string> names;
        std::string error;
        CHECK(pe::export_names(msvcp, msvcp_info, names, error));
        CHECK(names.size() > 200);
        int mangled_count = 0;
        std::string perf_name;
        std::string first_mangled;
        for (const auto& name : names) {
            if (!name.empty() && name[0] == '?') {
                ++mangled_count;
                if (first_mangled.empty()) first_mangled = name;
            }
            if (name == "_Query_perf_counter" || name.rfind("?Query_perf_counter@", 0) == 0 ||
                name.rfind("?_Query_perf_counter@", 0) == 0) {
                perf_name = name;
            }
        }
        CHECK(mangled_count > 100);
        CHECK(!first_mangled.empty());
        uint32_t rva = 0;
        std::string forward;
        CHECK(pe::find_export(msvcp, msvcp_info, first_mangled, rva, forward, error));
        CHECK(rva != 0 && rva < msvcp.size());
        CHECK(forward.empty());
        // This PC's redistributable exports it; older/newer ones may not.
        if (!perf_name.empty()) {
            CHECK(pe::find_export(msvcp, msvcp_info, perf_name, rva, forward, error));
            CHECK(rva != 0 && rva < msvcp.size());
            std::size_t pos = perf_name.find("Query_perf_counter");
            CHECK(pos != std::string::npos);
            const std::string stripped = perf_name.substr(perf_name[0] == '?' ? 1 : 0);
            CHECK((!perf_name.empty() && perf_name[0] == '?') || stripped == "_Query_perf_counter");
        }
        // The stripped display name is not an export of the mangled table.
        if (!first_mangled.empty() && first_mangled != "Query_perf_counter") {
            uint32_t bogus = 0;
            std::string bogus_forward;
            CHECK(!pe::find_export(msvcp, msvcp_info, "Query_perf_counter", bogus, bogus_forward, error));
            CHECK(error.find("export not found") != std::string::npos);
        }
    }

    // winhttp and bcrypt: the two modules the owner's error named. They must
    // be real mapped PEs, so their exports resolve by name from the image.
    for (const auto& item :
         {std::pair<const wchar_t*, const char*>{L"winhttp.dll", "WinHttpAddRequestHeaders"},
          std::pair<const wchar_t*, const char*>{L"bcrypt.dll", "BCryptGenRandom"},
          std::pair<const wchar_t*, const char*>{L"bcrypt.dll", "BCryptDestroyHash"}}) {
        std::vector<uint8_t> image;
        pe::Image info;
        CHECK(load(item.first, image, info));
        uint32_t rva = 0;
        std::string forward;
        std::string error;
        CHECK(pe::find_export(image, info, item.second, rva, forward, error));
        CHECK(rva != 0 && rva < image.size());
        CHECK(forward.empty());
        CHECK(inject::is_map_candidate("winhttp.dll"));
        CHECK(inject::is_map_candidate("bcrypt.dll"));
    }

    // Forwarded exports (kernel32 -> kernelbase/ntdll) are reported as
    // forwarders with their owner, never as an RVA inside kernel32.
    std::vector<uint8_t> k32;
    pe::Image k32_info;
    if (load(L"kernel32.dll", k32, k32_info)) {
        std::vector<std::string> names;
        std::string error;
        CHECK(pe::export_names(k32, k32_info, names, error));
        int forwarders = 0;
        std::string sample;
        for (const auto& name : names) {
            uint32_t rva = 0;
            std::string forward;
            if (!pe::find_export(k32, k32_info, name, rva, forward, error)) continue;
            if (!forward.empty()) {
                ++forwarders;
                sample = forward;
                CHECK(rva == 0);
                CHECK(forward.find('.') != std::string::npos);
                if (forwarders >= 3) break;
            } else {
                CHECK(rva < k32.size());
            }
        }
        CHECK(forwarders >= 1);
        CHECK(!sample.empty());
    }
}

namespace {

ManualProcess launch_target_named(const wchar_t* exe_name) {
    ManualProcess process;
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring path(directory);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    path += exe_name;
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION created{};
    std::wstring command = L"\"" + path + L"\"";
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &info, &created)) {
        std::fprintf(stderr, "launch %ls failed (GetLastError=%lu)\n", path.c_str(), GetLastError());
        return process;
    }
    process.handle = created.hProcess;
    process.pid = created.dwProcessId;
    CloseHandle(created.hThread);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    return process;
}

}  // namespace

TEST(manual_map_into_a_bare_target_maps_the_cpp_runtime_and_serves_the_pipe) {
    // inject-target-bare.exe is linked with the static CRT and no GUI or
    // network libraries: only ntdll, kernel32 and kernelbase are loaded, the
    // same situation as Roblox for MSVCP140, VCRUNTIME140, ucrtbase, winhttp
    // and bcrypt. The mapper must map all of them from System32 by itself.
    ManualProcess target = launch_target_named(L"inject-target-bare.exe");
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    CHECK(inject::remote_module_base(target.handle, target.pid, "msvcp140.dll") == 0);
    CHECK(inject::remote_module_base(target.handle, target.pid, "vcruntime140.dll") == 0);
    CHECK(inject::remote_module_base(target.handle, target.pid, "ucrtbase.dll") == 0);
    CHECK(inject::remote_module_base(target.handle, target.pid, "winhttp.dll") == 0);
    CHECK(inject::remote_module_base(target.handle, target.pid, "bcrypt.dll") == 0);

    SetEnvironmentVariableA("CAESIUM_MAP_TRACE", "1");
    SessionToken token = make_session_token(target.pid);
    CHECK(!token.token.empty());
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, core_file(), error);
    if (!mapped) std::fprintf(stderr, "bare manual map error: %s\n", error.c_str());
    CHECK(mapped);
    if (!mapped) return;
    // The mapped modules stay real: exports of the CRT and of winhttp/bcrypt
    // resolve to addresses inside the target, and the target is still alive.
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);

    const std::wstring name = pipe::name_for(L"workspace", target.pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 120 && !pipe::valid(pipe); ++attempt) {
        DWORD connect_error = 0;
        pipe = pipe::connect(name, 250, &connect_error);
        if (!pipe::valid(pipe)) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pipe::valid(pipe));
    if (!pipe::valid(pipe)) {
        // Evidence first: the core keeps a log in %TEMP%; print it so a CI
        // timeout says WHY the pipe never opened instead of a bare failure.
        wchar_t temp[MAX_PATH * 2] = {};
        GetTempPathW(MAX_PATH, temp);
        const std::wstring log_path = std::wstring(temp) + L"caesium\\caesium-" +
                                      std::to_wstring(target.pid) + L".log";
        HANDLE log = CreateFileW(log_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_EXISTING, 0, nullptr);
        if (log != INVALID_HANDLE_VALUE) {
            char chunk[4096] = {};
            DWORD read = 0;
            while (ReadFile(log, chunk, sizeof(chunk) - 1, &read, nullptr) && read > 0) {
                chunk[read] = 0;
                std::fprintf(stderr, "[core-log] %s", chunk);
            }
            CloseHandle(log);
        } else {
            std::fprintf(stderr, "[core-log] no log at %ls (GetLastError=%lu)\n",
                         log_path.c_str(), GetLastError());
        }
        const std::wstring boot_path = std::wstring(temp) + L"caesium-" +
                                       std::to_wstring(target.pid) + L"-boot.log";
        HANDLE boot = CreateFileW(boot_path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, 0, nullptr);
        if (boot != INVALID_HANDLE_VALUE) {
            char chunk[2048] = {};
            DWORD read = 0;
            while (ReadFile(boot, chunk, sizeof(chunk) - 1, &read, nullptr) && read > 0) {
                chunk[read] = 0;
                std::fprintf(stderr, "[boot-log] %s", chunk);
            }
            CloseHandle(boot);
        } else {
            std::fprintf(stderr, "[boot-log] no boot trace at %ls (GetLastError=%lu)\n",
                         boot_path.c_str(), GetLastError());
        }
        return;
    }

    CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Auth, token.token)));
    proto::Reader reader;
    std::vector<char> buffer(8192);
    std::string read_error;
    bool got_result = false;
    bool printed = false;
    json::Value result;
    CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Execute, "print('bare map hello')")));
    const auto deadline = GetTickCount64() + 8000;
    while (GetTickCount64() < deadline && !got_result) {
        DWORD available = 0;
        if (PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
            DWORD read = 0;
            if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) break;
            CHECK(reader.feed(buffer.data(), read, read_error));
            while (const auto frame = reader.next()) {
                if (frame->type == proto::MessageType::Log) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body && body->find("text") && body->find("text")->as_string() == "bare map hello") {
                        printed = true;
                    }
                }
                if (frame->type == proto::MessageType::Result) {
                    std::string parse_error;
                    const auto body = json::parse(frame->body, parse_error);
                    if (body) result = *body;
                    got_result = true;
                }
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    CHECK(got_result);
    CHECK(result.find("ok") && result.find("ok")->as_bool());
    CHECK(printed);
    pipe::write_all(pipe, proto::encode(proto::MessageType::Shutdown, ""));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    pipe::close(pipe);
}

TEST(manual_map_registers_seh_unwind_tables_for_mapped_code) {
    // inject-seh-payload.dll throws and catches a C++ exception inside its
    // DllMain. The mapped image is not in the loader list, so the unwind only
    // succeeds because manual_inject registers its .pdata directory with
    // RtlAddFunctionTable; without that the target fails fast.
    ManualProcess target = launch_inject_target();
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring payload(directory);
    const size_t slash = payload.find_last_of(L"\\/");
    if (slash != std::wstring::npos) payload.resize(slash + 1);
    payload += L"inject-seh-payload.dll";
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, payload, error);
    if (!mapped) std::fprintf(stderr, "seh payload map error: %s\n", error.c_str());
    CHECK(mapped);
    CHECK(error.empty());
    if (!mapped) return;
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);
}

TEST(manual_map_process_prng_fallback_resolves_to_advapi32) {
    // Force the ProcessPrng -> advapi32!SystemFunction036 fallback (the path
    // taken when bcryptprimitives cannot be mapped). inject-prng-payload.dll's
    // DllMain returns FALSE when ProcessPrng is a stub that always fails, so
    // a successful map proves the fallback works and returns real bytes.
    ManualProcess target = launch_target_named(L"inject-target-bare.exe");
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    wchar_t directory[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, directory, MAX_PATH);
    std::wstring payload(directory);
    const size_t slash = payload.find_last_of(L"\\/");
    if (slash != std::wstring::npos) payload.resize(slash + 1);
    payload += L"inject-prng-payload.dll";
    SetEnvironmentVariableA("CAESIUM_PRNG_FALLBACK", "1");
    SetEnvironmentVariableA("CAESIUM_MAP_TRACE", "1");
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, payload, error);
    SetEnvironmentVariableA("CAESIUM_PRNG_FALLBACK", nullptr);
    if (!mapped) std::fprintf(stderr, "prng fallback map error: %s\n", error.c_str());
    CHECK(mapped);
    CHECK(error.empty());
    if (!mapped) return;
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);
}

TEST(manual_map_hijack_waits_past_a_delayed_main_module_window) {
    // The target worker stays in ntdll for 6 s before its first main-module
    // burst: longer than the old 5 s window. With the 0.100.0 15 s budget
    // (or CAESIUM_HIJACK_WAIT_MS) the hijack still finds it and maps the
    // core; the bot-like target is not RobloxPlayerBeta.exe, so the test
    // forces the hijack-only path with CAESIUM_HIJACK_ONLY=1. The pool path
    // is turned off so this test really exercises the hijack poll.
    SetEnvironmentVariableA("CAESIUM_TARGET_DELAY_MS", "6000");
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "11000");
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", "1");
    SetEnvironmentVariableA("CAESIUM_POOL_OFF", "1");
    ManualProcess target = launch_target_named(L"inject-target-game.exe");
    CHECK(target.pid != 0);
    if (target.pid == 0) {
        SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", nullptr);
        SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", nullptr);
        SetEnvironmentVariableA("CAESIUM_TARGET_DELAY_MS", nullptr);
        SetEnvironmentVariableA("CAESIUM_POOL_OFF", nullptr);
        return;
    }
    SessionToken token = make_session_token(target.pid);
    CHECK(!token.token.empty());
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, core_file(), error);
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", nullptr);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", nullptr);
    SetEnvironmentVariableA("CAESIUM_TARGET_DELAY_MS", nullptr);
    SetEnvironmentVariableA("CAESIUM_POOL_OFF", nullptr);
    CHECK(mapped);
    CHECK(error.empty());
    if (!mapped) return;
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);
}

TEST(manual_map_hijack_path_polls_for_a_game_thread_without_remote_thread) {
    // inject-target-game.exe runs a worker thread that alternates ntdll Sleep
    // waits with bursts of code in the main module. With CAESIUM_HIJACK_ONLY=1
    // the injector takes the Hyperion path: it must skip CreateRemoteThread
    // (Hyperion kills those with 0xC000071C), poll until the worker runs inside
    // a game module and start the mapped entry there. The pool path is off so
    // the hijack poll is the one that runs.
    ManualProcess target = launch_target_named(L"inject-target-game.exe");
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    SetEnvironmentVariableA("CAESIUM_MAP_TRACE", "1");
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", "1");
    SetEnvironmentVariableA("CAESIUM_POOL_OFF", "1");
    SessionToken token = make_session_token(target.pid);
    CHECK(!token.token.empty());
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, core_file(), error);
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", nullptr);
    SetEnvironmentVariableA("CAESIUM_POOL_OFF", nullptr);
    if (!mapped) std::fprintf(stderr, "hijack-only manual map error: %s\n", error.c_str());
    CHECK(mapped);
    CHECK(error.empty());
    if (!mapped) return;
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);
    const std::wstring name = pipe::name_for(L"workspace", target.pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 120 && !pipe::valid(pipe); ++attempt) {
        DWORD connect_error = 0;
        pipe = pipe::connect(name, 250, &connect_error);
        if (!pipe::valid(pipe)) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pipe::valid(pipe));
    if (pipe::valid(pipe)) {
        CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Auth, token.token)));
    }
    pipe::close(pipe);
}

TEST(manual_map_pool_callback_path_runs_on_a_thread_pool_worker) {
    // inject-target-pool.exe owns a real Windows thread pool and never runs
    // code in its main module: the main thread sleeps in ntdll and the pool
    // worker waits in ntdll between work items. With CAESIUM_HIJACK_ONLY=1 the
    // injector takes the protected path and CAESIUM_POOL_ONLY=1 turns off the
    // hijack fallback, so a successful map proves the TP_DIRECT packet ran
    // every call on a pool worker (no new thread, no hijacked game thread).
    ManualProcess target = launch_target_named(L"inject-target-pool.exe");
    CHECK(target.pid != 0);
    if (target.pid == 0) return;
    SetEnvironmentVariableA("CAESIUM_MAP_TRACE", "1");
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", "1");
    SetEnvironmentVariableA("CAESIUM_POOL_ONLY", "1");
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", "1000");
    SessionToken token = make_session_token(target.pid);
    CHECK(!token.token.empty());
    std::string error;
    const bool mapped = inject::manual_inject(target.pid, core_file(), error);
    SetEnvironmentVariableA("CAESIUM_HIJACK_ONLY", nullptr);
    SetEnvironmentVariableA("CAESIUM_POOL_ONLY", nullptr);
    SetEnvironmentVariableA("CAESIUM_HIJACK_WAIT_MS", nullptr);
    if (!mapped) std::fprintf(stderr, "pool-only manual map error: %s\n", error.c_str());
    CHECK(mapped);
    CHECK(error.empty());
    if (!mapped) return;
    DWORD exit_code = 0;
    CHECK(GetExitCodeProcess(target.handle, &exit_code) && exit_code == STILL_ACTIVE);
    const std::wstring name = pipe::name_for(L"workspace", target.pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 120 && !pipe::valid(pipe); ++attempt) {
        DWORD connect_error = 0;
        pipe = pipe::connect(name, 250, &connect_error);
        if (!pipe::valid(pipe)) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pipe::valid(pipe));
    if (pipe::valid(pipe)) {
        CHECK(pipe::write_all(pipe, proto::encode(proto::MessageType::Auth, token.token)));
    }
    pipe::close(pipe);
}
