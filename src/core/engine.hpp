#pragma once

#include "core/player_bridge.hpp"
#include "core/sandbox_runtime.hpp"
#include "core/vm_hook.hpp"

#include "common/frame.hpp"
#include "common/log.hpp"

#include <windows.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace cae {

class Engine {
public:
    bool initialize(std::string& error);
    void run();
    void request_stop();

    CoreMode mode() const { return mode_; }

private:
    bool read_frame(proto::Frame& frame, std::string& error);
    bool authenticate(std::string_view token);
    bool wait_for_client();
    bool ensure_bridge();
    void arm_vm_hooks();
    void disarm_vm_hooks();
    void send(proto::MessageType type, std::string_view body);
    void send_json(proto::MessageType type, const std::string& text);
    void send_log(std::string_view level, std::string_view text);
    void handle_execute(std::string_view source);
    void handle_drain(std::string_view body);
    void handle_explorer();
    std::string hello_json() const;
    std::string diagnostics_json();
    std::string pipe_name() const;

    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    mutable std::mutex pipe_mutex_;
    std::atomic<bool> stopping_{false};
    CoreMode mode_ = CoreMode::Sandbox;
    SandboxRuntime sandbox_;
    PlayerBridge bridge_;
    vmhook::LuauHooks vm_hooks_;
    bool vm_hooks_armed_ = false;
    FileLog file_log_;
    std::wstring log_path_;
    ULONGLONG started_at_ = 0;
    // The player bridge scans RobloxPlayerBeta.dll for signatures. That scan
    // must not delay the pipe: the workspace connects to the pipe first and
    // the bridge comes up on the first execute, with its own error text.
    bool bridge_attempted_ = false;
    bool bridge_ready_ = false;
    std::string bridge_error_;
    // Set when the sandbox fails to boot: the pipe still opens so the host
    // gets a real error instead of a silent dead core.
    std::string init_error_;
};

} // namespace cae
