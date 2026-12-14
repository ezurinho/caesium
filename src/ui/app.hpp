#pragma once

#include "common/frame.hpp"
#include "inject/inject.hpp"
#include "ui/updates.hpp"

#include <windows.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cae::ui {

struct ConsoleLine {
    std::string level;
    std::string text;
};

struct Session {
    bool connected = false;
    std::string mode;
    std::string core_version;
    std::string error;
    uint32_t pid = 0;
    std::wstring module;
    bool sandbox_loaded = false;
};

class App {
public:
    bool initialize(HWND window, std::string& error);
    void shutdown();
    void frame();

    bool wants_quit() const { return quit_; }

private:
    void draw_top_bar();
    void draw_sidebar();
    void draw_editor();
    void draw_console();
    void draw_status_bar();
    void draw_updates_modal();
    void draw_toasts();

    void poll_targets();
    void connect_pipe(uint32_t pid);
    void reader_loop();
    void stop_reader();

    bool attach_roblox();
    bool attach_sandbox();
    void disconnect();
    void execute();
    void open_script();
    void save_script();
    void open_release_page();
    void apply_update();
    void push(std::string level, std::string text);

    std::wstring core_path() const;
    std::string core_utf8() const;

    HWND window_ = nullptr;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    std::thread reader_;
    std::atomic<bool> reader_stop_{false};
    std::atomic<bool> connected_{false};
    std::atomic<bool> executing_{false};
    mutable std::mutex console_mutex_;
    std::deque<ConsoleLine> console_;
    std::mutex session_mutex_;
    Session session_;

    std::vector<inject::Target> targets_;
    int selected_target_ = 0;
    ULONGLONG last_target_poll_ = 0;

    std::string editor_;
    std::string script_path_;
    std::string last_result_;
    double last_result_ms_ = 0.0;

    UpdateService updates_;
    bool update_started_ = false;
    bool updates_open_ = false;
    std::string last_update_error_;
    bool quit_ = false;
    std::string status_;

    struct Toast {
        std::string text;
        ULONGLONG until = 0;
        bool error = false;
    };
    std::vector<Toast> toasts_;
};

} // namespace cae::ui
