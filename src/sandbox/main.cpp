#include "common/frame.hpp"
#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/pipe.hpp"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

using StartFn = int (*)();
using ShutdownFn = void (*)();

struct Core {
    HMODULE module = nullptr;
    StartFn start = nullptr;
    ShutdownFn shutdown = nullptr;
    // The process exits right after main returns, so the module is never
    // unloaded by hand: FreeLibrary while the engine thread is still leaving
    // run() pulls the code out from under it and crashes on exit.
};

std::wstring executable_directory() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    std::wstring path(buffer, size);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) path.resize(slash + 1);
    return path;
}

Core load_core(const std::wstring& directory) {
    Core core;
    core.module = LoadLibraryW((directory + L"caesium-core.dll").c_str());
    if (!core.module) return core;
    core.start = reinterpret_cast<StartFn>(
        reinterpret_cast<void*>(GetProcAddress(core.module, "CaesiumStart")));
    core.shutdown = reinterpret_cast<ShutdownFn>(
        reinterpret_cast<void*>(GetProcAddress(core.module, "CaesiumShutdown")));
    return core;
}

bool wait_connect(HANDLE& pipe, const std::wstring& name) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        DWORD error = 0;
        pipe = cae::pipe::connect(name, 100, &error);
        if (cae::pipe::valid(pipe)) return true;
        Sleep(25);
    }
    return false;
}

struct TokenFile {
    uint32_t pid = 0;
    ~TokenFile() {
        if (pid != 0) cae::pipe::remove_token_file(pid);
    }
};

} // namespace

int wmain(int argc, wchar_t** argv) {
    bool diagnose = false;
    double wait_seconds = 5.0;
    std::wstring script_path;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        if (arg == L"--diagnose") {
            diagnose = true;
        } else if (arg == L"--wait" && i + 1 < argc) {
            wait_seconds = _wtof(argv[++i]);
            if (!(wait_seconds >= 0.0)) wait_seconds = 0.0;
            if (wait_seconds > 120.0) wait_seconds = 120.0;
        } else if (script_path.empty()) {
            script_path = argv[i];
        }
    }
    if (!diagnose && script_path.empty()) {
        std::fwprintf(stderr,
                      L"usage: caesium-sandbox <script.lua> [--diagnose] [--wait <seconds>]\n");
        return 2;
    }

    std::string script;
    if (!diagnose && !script_path.empty()) {
        const auto text = cae::paths::read_text(script_path);
        if (!text) {
            std::fwprintf(stderr, L"could not read %ls\n", script_path.c_str());
            return 1;
        }
        script = *text;
    }

    const uint32_t self_pid = static_cast<uint32_t>(GetCurrentProcessId());
    const std::string token = cae::pipe::make_token();
    std::string token_error;
    if (token.empty() || !cae::pipe::write_token_file(self_pid, token, token_error)) {
        std::fwprintf(stderr, L"could not write the session token: %hs\n", token_error.c_str());
        return 1;
    }
    TokenFile token_file{self_pid};
    const std::wstring directory = executable_directory();
    Core core = load_core(directory);
    if (!core.module || !core.start) {
        std::fwprintf(stderr, L"could not load caesium-core.dll from %ls\n", directory.c_str());
        return 1;
    }
    core.start();
    if (!core.shutdown) {
        std::fwprintf(stderr, L"caesium-core.dll has no CaesiumShutdown export\n");
        return 1;
    }

    const std::wstring name = cae::pipe::name_for(L"workspace", self_pid);
    HANDLE pipe = INVALID_HANDLE_VALUE;
    if (!wait_connect(pipe, name)) {
        std::fwprintf(stderr, L"could not connect to the core pipe %ls\n", name.c_str());
        core.shutdown();
        return 1;
    }
    if (!cae::pipe::write_all(pipe, cae::proto::encode(cae::proto::MessageType::Auth, token))) {
        std::fwprintf(stderr, L"could not send the session token\n");
        cae::pipe::close(pipe);
        core.shutdown();
        return 1;
    }

    const auto type = diagnose ? cae::proto::MessageType::Diagnose
                               : cae::proto::MessageType::Execute;
    const std::string body = diagnose ? std::string() : script;
    if (!cae::pipe::write_all(pipe, cae::proto::encode(type, body))) {
        std::fwprintf(stderr, L"could not send the frame\n");
        cae::pipe::close(pipe);
        core.shutdown();
        return 1;
    }

    cae::proto::Reader reader;
    std::vector<char> buffer(16 * 1024);
    bool finished = false;
    bool draining = false;
    int exit_code = 1;
    while (!finished) {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) ||
            read == 0) {
            break;
        }
        std::string error;
        if (!reader.feed(buffer.data(), read, error)) break;
        while (const auto frame = reader.next()) {
            if (frame->type == cae::proto::MessageType::Hello) continue;
            if (frame->type == cae::proto::MessageType::Log) {
                std::string parse_error;
                const auto parsed = cae::json::parse(frame->body, parse_error);
                if (!parsed) continue;
                const std::string level =
                    parsed->find("level") ? parsed->find("level")->as_string() : "info";
                const std::string text =
                    parsed->find("text") ? parsed->find("text")->as_string() : "";
                std::printf("[%s] %s\n", level.c_str(), text.c_str());
            } else if (frame->type == cae::proto::MessageType::Result) {
                std::string parse_error;
                const auto parsed = cae::json::parse(frame->body, parse_error);
                if (draining) {
                    const int pending =
                        parsed && parsed->find("pending") && parsed->find("pending")->is_number()
                            ? static_cast<int>(parsed->find("pending")->as_number())
                            : 0;
                    if (pending > 0) {
                        std::fprintf(stderr, "tasks still running: %d (stopped after %.1f s)\n",
                                     pending, wait_seconds);
                    }
                    finished = true;
                    break;
                }
                bool ok = false;
                int pending = 0;
                if (parsed) {
                    ok = parsed->find("ok") && parsed->find("ok")->as_bool();
                    const double ms =
                        parsed->find("ms") ? parsed->find("ms")->as_number() : 0.0;
                    if (parsed->find("pending") && parsed->find("pending")->is_number()) {
                        pending = static_cast<int>(parsed->find("pending")->as_number());
                    }
                    if (ok) {
                        std::printf("ok  %.2f ms\n", ms);
                        exit_code = 0;
                    } else {
                        const std::string message =
                            parsed->find("error") ? parsed->find("error")->as_string()
                                                  : "unknown error";
                        std::fprintf(stderr, "error: %s\n", message.c_str());
                    }
                }
                if (ok && !diagnose && pending > 0 && wait_seconds > 0.0) {
                    const long timeout_ms = static_cast<long>(wait_seconds * 1000.0);
                    if (!cae::pipe::write_all(
                            pipe, cae::proto::encode(cae::proto::MessageType::Drain,
                                                     std::to_string(timeout_ms)))) {
                        finished = true;
                        break;
                    }
                    draining = true;
                    continue;
                }
                finished = true;
            } else if (frame->type == cae::proto::MessageType::Diagnostics) {
                std::printf("%s\n", frame->body.c_str());
                exit_code = 0;
                finished = true;
            } else if (frame->type == cae::proto::MessageType::Error) {
                std::fprintf(stderr, "error: %s\n", frame->body.c_str());
                finished = true;
            }
        }
    }

    cae::pipe::close(pipe);
    core.shutdown();
    return exit_code;
}
