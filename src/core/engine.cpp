#include "core/engine.hpp"

#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/pipe.hpp"
#include "common/version.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

void cae_boot_trace(const char* text);

namespace cae {

namespace {

std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

uint32_t load_le32(const unsigned char* bytes) {
    return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8u) |
           (static_cast<uint32_t>(bytes[2]) << 16u) | (static_cast<uint32_t>(bytes[3]) << 24u);
}

std::string hex_address(uintptr_t value) {
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "0x%llX", static_cast<unsigned long long>(value));
    return buffer;
}

} // namespace

bool Engine::initialize(std::string& error) {
    started_at_ = GetTickCount64();
    log_path_ = paths::join(paths::temp_directory(),
                            L"caesium-" + std::to_wstring(GetCurrentProcessId()) + L".log");
    file_log_.open(log_path_);

    const auto sink = [this](std::string_view level, std::string_view text) {
        send_log(level, text);
    };

    // The host is Roblox when one of its client modules is loaded, or when the
    // host executable lives under a Roblox install folder. Checking modules
    // alone missed builds whose module is named differently (RobloxPlayer.dll)
    // and silently ran the game process in Sandbox mode.
    const bool roblox_module = GetModuleHandleW(L"RobloxPlayerBeta.dll") ||
                               GetModuleHandleW(L"RobloxPlayer.dll") ||
                               GetModuleHandleW(L"RobloxApp.dll");
    wchar_t host_path[MAX_PATH * 2] = {};
    const DWORD host_size = GetModuleFileNameW(
        nullptr, host_path, static_cast<DWORD>(sizeof(host_path) / sizeof(host_path[0])));
    std::wstring host_lower(host_size ? host_path : L"");
    for (wchar_t& c : host_lower) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    const bool roblox_path = host_lower.find(L"\\roblox\\versions\\") != std::wstring::npos ||
                             (host_lower.find(L"\\windowsapps\\") != std::wstring::npos &&
                              host_lower.find(L"roblox") != std::wstring::npos);
    if (roblox_module || roblox_path) {
        mode_ = CoreMode::Player;
        file_log_.info("player host detected; pipe opens first, bridge comes up on first run");
    } else {
        mode_ = CoreMode::Sandbox;
    }

    if (mode_ == CoreMode::Sandbox) {
        if (!sandbox_.initialize(sink, error)) {
            // A dead sandbox used to kill the engine before the pipe opened,
            // so the host saw "could not reach the core pipe" with no reason.
            // Run degraded instead: the pipe answers and every execute
            // reports the real init error.
            file_log_.error("sandbox init failed (degraded mode): " + error);
            init_error_ = error;
            error.clear();
            return true;
        }
        file_log_.info("sandbox ready (Luau " + std::string("0.750") + ")");
    }
    error.clear();
    return true;
}

void Engine::run() {
    const std::wstring name = pipe::name_for(L"workspace", GetCurrentProcessId());
    const std::string token = pipe::read_token_file(GetCurrentProcessId()).value_or("");
    if (token.empty()) {
        file_log_.error("session token missing; pipe not opened");
        cae_boot_trace("engine: session token missing");
        return;
    }

    DWORD error = 0;
    cae_boot_trace("engine: creating pipe server");
    {
        std::lock_guard lock(pipe_mutex_);
        pipe_ = pipe::create_server(name, &error);
    }
    if (!pipe::valid(pipe_)) {
        file_log_.error("pipe server failed: " + std::to_string(error));
        char line[64] = "engine: pipe server failed err=";
        size_t at = 30;
        char digits[16] = {};
        int n = 0;
        DWORD code = error;
        do { digits[n++] = static_cast<char>('0' + (code % 10)); code /= 10; } while (code && n < 15);
        while (n > 0 && at < sizeof(line) - 2) line[at++] = digits[--n];
        line[at] = 0;
        cae_boot_trace(line);
        sandbox_.close();
        return;
    }
    cae_boot_trace("engine: pipe server ready");
    // The pipe opens first so the host connects fast; the hooks arm right
    // after, on the game's own module, and disarm when the engine stops.
    if (mode_ == CoreMode::Player) arm_vm_hooks();

    while (!stopping_) {
        file_log_.info("workspace connected");
        if (!authenticate(token)) {
            file_log_.error("pipe auth failed");
            if (stopping_ || !wait_for_client()) break;
            continue;
        }
        send(proto::MessageType::Hello, hello_json());

        while (!stopping_) {
            // Scripts with task.wait / task.delay keep running while the pipe
            // is quiet, so the engine ticks the sandbox before it waits.
            if (mode_ == CoreMode::Sandbox) sandbox_.tick();
            DWORD waiting = 0;
            if (!pipe::available(pipe_, waiting)) break;
            if (waiting == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            proto::Frame frame;
            std::string read_error;
            if (!read_frame(frame, read_error)) {
                if (!read_error.empty() && !stopping_) file_log_.error(read_error);
                break;
            }

            switch (frame.type) {
            case proto::MessageType::Ping:
                send(proto::MessageType::Pong, frame.body);
                break;
            case proto::MessageType::Execute:
                handle_execute(frame.body);
                break;
            case proto::MessageType::Drain:
                handle_drain(frame.body);
                break;
            case proto::MessageType::Explorer:
                handle_explorer();
                break;
            case proto::MessageType::Diagnose:
                send(proto::MessageType::Diagnostics, diagnostics_json());
                break;
            case proto::MessageType::Hello:
                send(proto::MessageType::Hello, hello_json());
                break;
            case proto::MessageType::Shutdown:
                send(proto::MessageType::Result, R"({"ok":true,"ms":0,"bye":true})");
                stopping_ = true;
                break;
            default:
                send(proto::MessageType::Error,
                     std::string("unexpected message: ") + proto::name(frame.type));
                break;
            }
        }

        file_log_.info("workspace disconnected");
        if (stopping_ || !wait_for_client()) break;
    }

    disarm_vm_hooks();
    {
        std::lock_guard lock(pipe_mutex_);
        pipe::close(pipe_);
    }
    pipe::remove_token_file(GetCurrentProcessId());
    sandbox_.close();
}

bool Engine::wait_for_client() {
    while (!stopping_) {
        DWORD error = 0;
        if (pipe::reconnect_server(pipe_, &error, 200)) return true;
        if (error != WAIT_TIMEOUT) {
            file_log_.error("pipe reconnect failed: " + std::to_string(error));
            return false;
        }
    }
    return false;
}

bool Engine::authenticate(std::string_view token) {
    const ULONGLONG deadline = GetTickCount64() + 5000;
    const auto wait_bytes = [this, deadline](DWORD need) {
        while (!stopping_) {
            DWORD waiting = 0;
            if (!pipe::available(pipe_, waiting)) return false;
            if (waiting >= need) return true;
            if (GetTickCount64() >= deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    };
    if (!wait_bytes(4)) return false;
    unsigned char header[4] = {};
    if (!pipe::read_exact(pipe_, header, sizeof(header))) return false;
    const uint32_t payload = load_le32(header);
    if (payload == 0 || payload > 1024) return false;
    if (!wait_bytes(payload)) return false;
    std::string body(payload, '\0');
    if (!pipe::read_exact(pipe_, body.data(), body.size())) return false;
    const auto type = static_cast<proto::MessageType>(static_cast<unsigned char>(body[0]));
    const std::string_view got(body.data() + 1, body.size() - 1);
    if (type != proto::MessageType::Auth) {
        send(proto::MessageType::Error, "auth required");
        return false;
    }
    if (!pipe::token_matches(token, got)) {
        send(proto::MessageType::Error, "auth failed");
        return false;
    }
    return true;
}

void Engine::request_stop() {
    stopping_ = true;
    std::lock_guard lock(pipe_mutex_);
    pipe::close(pipe_);
}

bool Engine::read_frame(proto::Frame& frame, std::string& error) {
    unsigned char header[4] = {};
    if (!pipe::read_exact(pipe_, header, sizeof(header))) {
        error = "pipe read failed";
        return false;
    }
    const uint32_t payload = load_le32(header);
    if (payload == 0 || payload > proto::kMaxFrameBytes) {
        error = "invalid frame length";
        return false;
    }
    std::string body(payload, '\0');
    if (!pipe::read_exact(pipe_, body.data(), body.size())) {
        error = "pipe body read failed";
        return false;
    }
    frame.type = static_cast<proto::MessageType>(static_cast<unsigned char>(body[0]));
    frame.body.assign(body.data() + 1, body.size() - 1);
    return true;
}

void Engine::send(proto::MessageType type, std::string_view body) {
    std::lock_guard lock(pipe_mutex_);
    if (!pipe::valid(pipe_)) return;
    pipe::write_all(pipe_, proto::encode(type, body));
}

void Engine::send_json(proto::MessageType type, const std::string& text) {
    send(type, text);
}

void Engine::send_log(std::string_view level, std::string_view text) {
    json::Value body = json::Value::object();
    body["level"] = std::string(level);
    body["text"] = std::string(text);
    send(proto::MessageType::Log, json::dump(body));
    if (level == "error") file_log_.error(text);
    else file_log_.info(text);
}

void Engine::handle_execute(std::string_view source) {
    if (!init_error_.empty()) {
        json::Value body = json::Value::object();
        body["ok"] = false;
        body["ms"] = 0.0;
        body["mode"] = mode_name(mode_);
        body["error"] = "core init failed: " + init_error_;
        send_json(proto::MessageType::Result, json::dump(body));
        return;
    }
    if (source.size() > proto::kMaxScriptBytes) {
        send_json(proto::MessageType::Error,
                  R"({"ok":false,"error":"script exceeds the 1 MiB cap"})");
        return;
    }

    ExecResult result;
    if (mode_ == CoreMode::Sandbox) {
        result = sandbox_.execute(source);
    } else if (!ensure_bridge()) {
        json::Value body = json::Value::object();
        body["ok"] = false;
        body["ms"] = 0.0;
        body["mode"] = mode_name(mode_);
        body["error"] = "player bridge unavailable: " + bridge_error_;
        send_json(proto::MessageType::Result, json::dump(body));
        return;
    } else {
        result = bridge_.execute(source);
    }

    json::Value body = json::Value::object();
    body["ok"] = result.ok;
    body["ms"] = result.ms;
    body["mode"] = mode_name(mode_);
    if (mode_ == CoreMode::Sandbox) {
        body["pending"] = static_cast<int>(sandbox_.pending_tasks());
    }
    if (!result.ok) body["error"] = result.error;
    send_json(proto::MessageType::Result, json::dump(body));
}

void Engine::handle_drain(std::string_view body) {
    int timeout_ms = 5000;
    if (!body.empty()) {
        char* end = nullptr;
        const long value = std::strtol(std::string(body).c_str(), &end, 10);
        if (end != nullptr && value >= 0) {
            timeout_ms = static_cast<int>(std::min<long>(value, 120000));
        }
    }
    const auto started = std::chrono::steady_clock::now();
    int remaining = 0;
    if (mode_ == CoreMode::Sandbox) {
        remaining = static_cast<int>(sandbox_.wait_idle(timeout_ms));
    }
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
            .count();
    json::Value reply = json::Value::object();
    reply["ok"] = true;
    reply["ms"] = ms;
    reply["pending"] = remaining;
    send_json(proto::MessageType::Result, json::dump(reply));
}

void Engine::handle_explorer() {
    json::Value reply = json::Value::object();
    if (mode_ != CoreMode::Player) {
        reply["ok"] = false;
        reply["error"] = "the explorer needs a live Roblox session";
        send_json(proto::MessageType::Explorer, json::dump(reply));
        return;
    }
    if (!ensure_bridge()) {
        reply["ok"] = false;
        reply["error"] = "player bridge unavailable: " + bridge_error_;
        send_json(proto::MessageType::Explorer, json::dump(reply));
        return;
    }
    bridge_.refresh_player();
    send_json(proto::MessageType::Explorer, bridge_.explorer_json(3, 400));
}

void Engine::arm_vm_hooks() {
    if (mode_ != CoreMode::Player) return;
    const HMODULE module = GetModuleHandleW(L"RobloxPlayerBeta.dll");
    if (!module) {
        file_log_.info("vm hooks: RobloxPlayerBeta.dll is not loaded");
        return;
    }
    std::vector<vmhook::Fingerprint> fingerprints = vmhook::default_fingerprints();
    const std::wstring config_path =
        paths::join(paths::module_directory(nullptr), L"caesium-signatures.json");
    if (const auto text = paths::read_text(config_path)) {
        std::vector<vmhook::Fingerprint> from_file;
        std::string parse_error;
        if (vmhook::fingerprints_from_json(*text, from_file, parse_error)) {
            fingerprints = std::move(from_file);
        } else if (!parse_error.empty()) {
            file_log_.error("vm hooks: " + parse_error + "; using the built-in fingerprints");
        }
    }
    vm_hooks_.set_callbacks(
        [this](const char* chunk, size_t size) {
            file_log_.info("vm hook: luau_load " + std::string(chunk ? chunk : "?") + " " +
                           std::to_string(size) + " bytes");
        },
        []() {},
        [this](int code) {
            file_log_.info("vm hook: luaD_throw code " + std::to_string(code));
        });
    std::string error;
    const int armed = vm_hooks_.arm(module, fingerprints, error);
    vm_hooks_armed_ = armed > 0;
    for (const auto& result : vm_hooks_.results()) {
        if (result.armed) {
            file_log_.info("vm hook armed: " + result.name + " at " + hex_address(result.address));
        } else {
            file_log_.info("vm hook skipped: " + result.name + " (" + result.error + ")");
        }
    }
    if (armed == 0) file_log_.error("vm hooks: " + error);
}

void Engine::disarm_vm_hooks() {
    if (!vm_hooks_armed_) return;
    vm_hooks_.disarm();
    vm_hooks_armed_ = false;
    file_log_.info("vm hooks disarmed");
}

bool Engine::ensure_bridge() {
    if (bridge_attempted_) return bridge_ready_;
    bridge_attempted_ = true;
    std::string error;
    bridge_ready_ = bridge_.initialize(error);
    if (bridge_ready_) {
        file_log_.info("player bridge ready");
    } else {
        bridge_error_ = error;
        file_log_.error("player bridge: " + error);
    }
    return bridge_ready_;
}

std::string Engine::hello_json() const {
    json::Value root = json::Value::object();
    root["name"] = "caesium-core";
    root["version"] = version();
    root["mode"] = mode_name(mode_);
    root["pid"] = static_cast<int>(GetCurrentProcessId());
    root["pipe"] = pipe_name();
    root["log"] = narrow(log_path_);
    if (!init_error_.empty()) root["init_error"] = init_error_;
    return json::dump(root);
}

std::string Engine::diagnostics_json() {
    if (mode_ == CoreMode::Player) {
        ensure_bridge();
        bridge_.refresh_player();
    }
    json::Value root = json::Value::object();
    root["version"] = version();
    root["mode"] = mode_name(mode_);
    root["pid"] = static_cast<int>(GetCurrentProcessId());
    root["uptime_ms"] = static_cast<double>(GetTickCount64() - started_at_);
    root["pipe"] = pipe_name();
    root["log"] = narrow(log_path_);

    std::string runtime_text =
        mode_ == CoreMode::Sandbox ? sandbox_.describe() : bridge_.describe();
    if (mode_ == CoreMode::Player) {
        // No Lua VM runs inside the game process yet: the player bridge reads
        // the DataModel but cannot call Roblox's script context (see
        // docs/limitations.md). Say so instead of reporting sandbox numbers.
        json::Value sunc = json::Value::object();
        sunc["pass"] = 0;
        sunc["total"] = 81;
        sunc["line"] = "sUNC: player mode has no script context in this build; official test must "
                       "run in Roblox (r.sunc.io)";
        root["sunc"] = std::move(sunc);
        root["player_context"] = bridge_.player_info().in_game;

        json::Value hooks = json::Value::object();
        const vmhook::Stats stats = vm_hooks_.stats();
        hooks["armed"] = vm_hooks_armed_;
        hooks["luau_load_calls"] = static_cast<double>(stats.luau_load_calls);
        hooks["lua_resume_calls"] = static_cast<double>(stats.lua_resume_calls);
        hooks["luaD_throw_calls"] = static_cast<double>(stats.luaD_throw_calls);
        hooks["last_script_size"] = static_cast<double>(stats.last_script_size);
        hooks["last_error_code"] = stats.last_error_code;
        hooks["last_chunk"] = stats.last_chunk;
        json::Value targets = json::Value::array();
        for (const auto& result : vm_hooks_.results()) {
            json::Value entry = json::Value::object();
            entry["name"] = result.name;
            entry["armed"] = result.armed;
            entry["address"] = static_cast<double>(result.address);
            if (!result.error.empty()) entry["error"] = result.error;
            targets.push_back(std::move(entry));
        }
        hooks["targets"] = std::move(targets);
        root["vm_hooks"] = std::move(hooks);
    }
    std::string parse_error;
    if (const auto runtime = json::parse(runtime_text, parse_error); runtime) {
        root["runtime"] = *runtime;
    } else {
        root["runtime_error"] = parse_error;
    }
    return json::dump(root, true);
}

std::string Engine::pipe_name() const {
    return narrow(pipe::name_for(L"workspace", GetCurrentProcessId()));
}

} // namespace cae
