#include "ui/app.hpp"
#include "ui/fonts.hpp"

#include "common/json.hpp"
#include "common/paths.hpp"
#include "common/pipe.hpp"
#include "common/version.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace cae::ui {

namespace {

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
    return out;
}

std::string ansi(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::wstring current_executable() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return std::wstring(buffer, size);
}

ImVec4 level_color(const std::string& level) {
    if (level == "error") return ImVec4(1.00f, 0.42f, 0.46f, 1.0f);
    if (level == "warn") return ImVec4(1.00f, 0.78f, 0.35f, 1.0f);
    if (level == "print") return ImVec4(0.86f, 0.89f, 0.98f, 1.0f);
    return ImVec4(0.55f, 0.86f, 0.90f, 1.0f);
}

const char* phase_label(UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Idle: return "not checked";
    case UpdateSnapshot::Phase::Checking: return "checking...";
    case UpdateSnapshot::Phase::Current: return "up to date";
    case UpdateSnapshot::Phase::Available: return "update available";
    case UpdateSnapshot::Phase::Downloading: return "downloading...";
    case UpdateSnapshot::Phase::Ready: return "ready to install";
    case UpdateSnapshot::Phase::Error: return "check failed";
    }
    return "unknown";
}

ImVec4 phase_color(UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Current: return ImVec4(0.47f, 0.90f, 0.62f, 1.0f);
    case UpdateSnapshot::Phase::Available: return ImVec4(0.49f, 0.80f, 1.00f, 1.0f);
    case UpdateSnapshot::Phase::Ready: return ImVec4(0.47f, 0.90f, 0.62f, 1.0f);
    case UpdateSnapshot::Phase::Error: return ImVec4(1.00f, 0.42f, 0.46f, 1.0f);
    case UpdateSnapshot::Phase::Downloading: return ImVec4(1.00f, 0.78f, 0.35f, 1.0f);
    default: return ImVec4(0.70f, 0.73f, 0.82f, 1.0f);
    }
}

} // namespace

bool App::initialize(HWND window, std::string& error) {
    window_ = window;
    updates_.start();
    editor_ =
        "-- Caesium sandbox demo\n"
        "print(\"Caesium\", identifyexecutor())\n"
        "for i = 1, 3 do\n"
        "    task.spawn(function() print(\"task\", i) end)\n"
        "end\n"
        "print(\"identity\", getidentity())\n";
    push("app", "workspace ready; attach a target to run a script");
    poll_targets();
    if (std::wstring_view(GetCommandLineW()).find(L"--sandbox") != std::wstring_view::npos) {
        attach_sandbox();
    }
    error.clear();
    return true;
}

void App::shutdown() {
    disconnect();
    updates_.stop();
}

std::wstring App::core_path() const {
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::filesystem::path path(module);
    path.replace_filename(L"caesium-core.dll");
    return path.wstring();
}

std::string App::core_utf8() const { return utf8(core_path()); }

void App::poll_targets() {
    const ULONGLONG now = GetTickCount64();
    if (now - last_target_poll_ < 2000) return;
    last_target_poll_ = now;
    targets_ = inject::find_roblox();
    if (targets_.empty()) selected_target_ = 0;
    else if (selected_target_ >= static_cast<int>(targets_.size())) {
        selected_target_ = static_cast<int>(targets_.size()) - 1;
    }
}

void App::push(std::string level, std::string text) {
    Toast toast;
    toast.text = text;
    toast.error = level == "error";
    toast.until = GetTickCount64() + 4000;
    {
        std::lock_guard lock(console_mutex_);
        console_.push_back({std::move(level), std::move(text)});
        while (console_.size() > 500) console_.pop_front();
    }
    toasts_.push_back(std::move(toast));
    while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

void App::reader_loop() {
    proto::Reader reader;
    std::vector<char> buffer(64 * 1024);
    while (!reader_stop_) {
        DWORD read = 0;
        if (!ReadFile(pipe_, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) ||
            read == 0) {
            break;
        }
        std::string error;
        if (!reader.feed(buffer.data(), read, error)) break;
        while (const auto frame = reader.next()) {
            if (frame->type == proto::MessageType::Hello) {
                std::string parse_error;
                const auto body = json::parse(frame->body, parse_error);
                if (body) {
                    std::lock_guard lock(session_mutex_);
                    session_.mode = body->find("mode") ? body->find("mode")->as_string() : "?";
                    session_.core_version =
                        body->find("version") ? body->find("version")->as_string() : "?";
                }
            } else if (frame->type == proto::MessageType::Log) {
                std::string parse_error;
                const auto body = json::parse(frame->body, parse_error);
                if (body) {
                    const std::string level =
                        body->find("level") ? body->find("level")->as_string() : "info";
                    const std::string text =
                        body->find("text") ? body->find("text")->as_string() : "";
                    push(level, text);
                }
            } else if (frame->type == proto::MessageType::Result) {
                std::string parse_error;
                const auto body = json::parse(frame->body, parse_error);
                executing_ = false;
                if (body) {
                    last_result_ms_ = body->find("ms") ? body->find("ms")->as_number() : 0.0;
                    const bool ok = body->find("ok") && body->find("ok")->as_bool();
                    if (ok) {
                        char text[64];
                        std::snprintf(text, sizeof(text), "finished in %.1f ms", last_result_ms_);
                        last_result_ = text;
                    } else {
                        last_result_ = body->find("error") ? body->find("error")->as_string()
                                                           : "execution failed";
                        push("error", last_result_);
                    }
                }
            } else if (frame->type == proto::MessageType::Error) {
                executing_ = false;
                last_result_ = frame->body;
                push("error", frame->body);
            } else if (frame->type == proto::MessageType::Diagnostics) {
                last_result_ = frame->body;
            }
        }
    }

    connected_ = false;
    {
        std::lock_guard lock(session_mutex_);
        session_.connected = false;
    }
    push("app", "disconnected");
}

void App::connect_pipe(uint32_t pid) {
    stop_reader();
    DWORD error = 0;
    const std::wstring name = pipe::name_for(L"workspace", pid);
    pipe_ = pipe::connect(name, 6000, &error);
    if (!pipe::valid(pipe_)) {
        {
            std::lock_guard lock(session_mutex_);
            session_.connected = false;
            session_.error = "pipe connect failed (GetLastError=" + std::to_string(error) + ")";
        }
        push("error", "could not reach the core pipe for pid " + std::to_string(pid));
        return;
    }

    {
        std::lock_guard lock(session_mutex_);
        session_.connected = true;
        session_.pid = pid;
        session_.mode.clear();
        session_.core_version.clear();
        session_.error.clear();
    }
    reader_stop_ = false;
    connected_ = true;
    reader_ = std::thread([this] { reader_loop(); });
    push("app", "attached to pid " + std::to_string(pid));
}

void App::stop_reader() {
    reader_stop_ = true;
    if (pipe::valid(pipe_)) CancelIoEx(pipe_, nullptr);
    if (reader_.joinable()) reader_.join();
    pipe::close(pipe_);
    connected_ = false;
}

void App::disconnect() {
    stop_reader();
    std::lock_guard lock(session_mutex_);
    session_.connected = false;
}

bool App::attach_roblox() {
    if (targets_.empty()) {
        push("warn", "no RobloxPlayerBeta.exe found; start the game first");
        return false;
    }
    const auto& target = targets_[static_cast<size_t>(selected_target_)];
    std::string error;
    if (!inject::inject(target.pid, core_path(), error)) {
        push("error", "inject failed: " + error);
        return false;
    }
    connect_pipe(target.pid);
    return true;
}

bool App::attach_sandbox() {
    {
        std::lock_guard lock(session_mutex_);
        if (!session_.sandbox_loaded) {
            const HMODULE module = LoadLibraryW(core_path().c_str());
            if (!module) {
                push("error", "could not load caesium-core.dll (GetLastError=" +
                                 std::to_string(GetLastError()) + ")");
                return false;
            }
            session_.sandbox_loaded = true;
        }
    }
    connect_pipe(GetCurrentProcessId());
    return true;
}

void App::execute() {
    if (!connected_) {
        push("warn", "attach a target before running a script");
        return;
    }
    if (executing_) {
        push("warn", "a script is already running");
        return;
    }
    if (editor_.empty()) {
        push("warn", "the editor is empty");
        return;
    }
    if (editor_.size() > proto::kMaxScriptBytes) {
        push("error", "script exceeds the 1 MiB cap");
        return;
    }
    if (!pipe::write_all(pipe_, proto::encode(proto::MessageType::Execute, editor_))) {
        push("error", "could not send the script");
        return;
    }
    executing_ = true;
    last_result_ = "running...";
}

void App::open_script() {
    wchar_t file[MAX_PATH * 2] = {};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window_;
    dialog.lpstrFilter = L"Luau scripts (*.lua;*.luau)\0*.lua;*.luau\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = static_cast<DWORD>(std::size(file));
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&dialog)) return;
    const auto text = paths::read_text(file);
    if (!text) {
        push("error", "could not read the selected file");
        return;
    }
    editor_ = *text;
    script_path_ = utf8(file);
    push("app", "opened " + script_path_);
}

void App::save_script() {
    wchar_t file[MAX_PATH * 2] = {};
    if (!script_path_.empty()) {
        const std::wstring existing = wide(script_path_);
        wcsncpy_s(file, existing.c_str(), std::size(file) - 1);
    } else {
        wcscpy_s(file, L"script.lua");
    }

    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window_;
    dialog.lpstrFilter = L"Luau scripts (*.lua)\0*.lua\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = static_cast<DWORD>(std::size(file));
    dialog.lpstrDefExt = L"lua";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog)) return;

    std::string error;
    if (!paths::write_text(file, editor_, error)) {
        push("error", "save failed: " + error);
        return;
    }
    script_path_ = utf8(file);
    push("app", "saved " + script_path_);
}

void App::open_release_page() {
    const auto snapshot = updates_.snapshot();
    std::wstring url = wide(snapshot.release_url);
    if (url.empty()) url = L"https://github.com/ezurinho/caesium/releases";
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::apply_update() {
    const auto snapshot = updates_.snapshot();
    if (snapshot.phase != UpdateSnapshot::Phase::Ready || snapshot.staged_path.empty()) {
        push("warn", "no verified update is staged");
        return;
    }
    const std::wstring staged = wide(snapshot.staged_path);
    const std::wstring current = current_executable();
    const std::wstring script = paths::join(paths::temp_directory(), L"caesium-install.cmd");

    const std::wstring body =
        L"@echo off\r\n"
        L"setlocal\r\n"
        L"timeout /t 2 /nobreak >nul\r\n"
        L":wait\r\n"
        L"tasklist /FI \"PID eq " +
        std::to_wstring(GetCurrentProcessId()) +
        L"\" 2>nul | find \"" + std::to_wstring(GetCurrentProcessId()) +
        L"\" >nul\r\n"
        L"if not errorlevel 1 (\r\n"
        L"  timeout /t 1 /nobreak >nul\r\n"
        L"  goto wait\r\n"
        L")\r\n"
        L"copy /Y \"" +
        staged + L"\" \"" + current +
        L"\" >nul\r\n"
        L"start \"\" \"" +
        current + L"\"\r\n"
        L"del \"%~f0\"\r\n";

    std::string error;
    if (!paths::write_text(script, ansi(body), error)) {
        push("error", "could not write the installer: " + error);
        return;
    }

    std::wstring command = L"cmd.exe /c \"\"" + script + L"\"\"";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &info, &process)) {
        push("error", "could not start the installer");
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    push("app", "installer started; Caesium will restart");
    quit_ = true;
}

void App::draw_top_bar() {
    const auto snapshot = updates_.snapshot();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 8));
    ImGui::BeginChild("##topbar", ImVec2(0, 64), false, ImGuiWindowFlags_NoScrollbar);

    ImGui::SetCursorPos(ImVec2(20, 14));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.93f, 0.94f, 1.00f, 1.0f));
    ImGui::TextUnformatted("CAESIUM");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::SetCursorPosY(22);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::Text("workspace %s", version());
    ImGui::PopStyleColor();

    const float width = ImGui::GetWindowWidth();
    ImGui::SameLine();
    ImGui::SetCursorPosX(width - 470);
    ImGui::SetCursorPosY(16);

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.19f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.24f, 0.39f, 1.0f));
    if (ImGui::Button("Updates", ImVec2(110, 32))) updates_open_ = true;
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, phase_color(snapshot.phase));
    ImGui::SetCursorPosY(24);
    ImGui::TextUnformatted(phase_label(snapshot.phase));
    ImGui::PopStyleColor();

    const Session session = [this] {
        std::lock_guard lock(session_mutex_);
        return session_;
    }();

    ImGui::SameLine();
    ImGui::SetCursorPosX(width - 250);
    ImGui::SetCursorPosY(16);
    if (!targets_.empty()) {
        std::string preview = utf8(targets_[static_cast<size_t>(selected_target_)].name) + "  (" +
                              std::to_string(targets_[static_cast<size_t>(selected_target_)].pid) +
                              ")";
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo("##target", preview.c_str())) {
            for (int index = 0; index < static_cast<int>(targets_.size()); ++index) {
                const std::string label =
                    utf8(targets_[static_cast<size_t>(index)].name) + " (" +
                    std::to_string(targets_[static_cast<size_t>(index)].pid) + ")";
                if (ImGui::Selectable(label.c_str(), index == selected_target_)) {
                    selected_target_ = index;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
    } else {
        ImGui::SetCursorPosX(width - 190);
        ImGui::SetCursorPosY(24);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
        ImGui::TextUnformatted("no Roblox process");
        ImGui::PopStyleColor();
        ImGui::SameLine();
    }

    if (session.connected) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.42f, 0.17f, 0.21f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.52f, 0.21f, 0.26f, 1.0f));
        if (ImGui::Button("Detach", ImVec2(78, 32))) disconnect();
        ImGui::PopStyleColor(2);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.24f, 0.62f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.30f, 0.76f, 1.0f));
        if (ImGui::Button("Attach", ImVec2(78, 32))) {
            if (!attach_roblox()) attach_sandbox();
        }
        ImGui::PopStyleColor(2);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::Separator();
}

void App::draw_sidebar() {
    ImGui::BeginChild("##sidebar", ImVec2(300, 0), false);
    ImGui::Dummy(ImVec2(0, 6));

    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::TextUnformatted("SESSION");
    ImGui::PopStyleColor();
    ImGui::Spacing();

    const Session session = [this] {
        std::lock_guard lock(session_mutex_);
        return session_;
    }();

    ImGui::PushStyleColor(ImGuiCol_Text,
                          session.connected ? ImVec4(0.47f, 0.90f, 0.62f, 1.0f)
                                            : ImVec4(0.62f, 0.65f, 0.76f, 1.0f));
    ImGui::TextUnformatted(session.connected ? "attached" : "detached");
    ImGui::PopStyleColor();
    ImGui::Text("mode      %s", session.mode.empty() ? "-" : session.mode.c_str());
    ImGui::Text("core      %s", session.core_version.empty() ? "-" : session.core_version.c_str());
    ImGui::Text("target    %s",
                session.pid ? std::to_string(session.pid).c_str() : "-");
    ImGui::Spacing();

    if (ImGui::Button("Attach Roblox", ImVec2(-1, 34))) attach_roblox();
    if (ImGui::Button("Open sandbox", ImVec2(-1, 34))) attach_sandbox();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.48f, 0.50f, 0.62f, 1.0f));
    ImGui::TextUnformatted("Ctrl+Shift+R attach, Ctrl+Shift+S sandbox");
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.22f, 0.33f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.31f, 0.28f, 0.44f, 1.0f));
    if (ImGui::Button("Detach", ImVec2(-1, 30))) disconnect();
    ImGui::PopStyleColor(2);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::TextUnformatted("CORE");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::TextWrapped("%s", core_utf8().c_str());
    ImGui::Spacing();
    if (ImGui::Button("Diagnose", ImVec2(-1, 30))) {
        if (connected_) {
            pipe::write_all(pipe_, proto::encode(proto::MessageType::Diagnose, ""));
            push("app", "diagnostics requested");
        } else {
            push("warn", "attach before asking for diagnostics");
        }
    }
    if (ImGui::Button("Open log folder", ImVec2(-1, 30))) {
        ShellExecuteW(nullptr, L"open", paths::temp_directory().c_str(), nullptr, nullptr,
                      SW_SHOWNORMAL);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::TextUnformatted("TARGETS");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    if (targets_.empty()) {
        ImGui::TextWrapped("RobloxPlayerBeta.exe not running.");
    } else {
        for (const auto& target : targets_) {
            ImGui::BulletText("%s (%lu)", target.name.c_str(), target.pid);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ImGui::Button("Updates", ImVec2(-1, 32))) updates_open_ = true;
    if (ImGui::Button("GitHub releases", ImVec2(-1, 30))) open_release_page();

    ImGui::EndChild();
}

void App::draw_editor() {
    ImGui::BeginChild("##editor", ImVec2(0, ImGui::GetContentRegionAvail().y * 0.62f), false);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12, 6));

    if (ImGui::Button("Run  F5", ImVec2(100, 32))) execute();
    ImGui::SameLine();
    if (ImGui::Button("Open", ImVec2(80, 32))) open_script();
    ImGui::SameLine();
    if (ImGui::Button("Save", ImVec2(80, 32))) save_script();
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 120);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::Text("%zu bytes", editor_.size());
    ImGui::PopStyleColor();

    ImGui::PopStyleVar();
    ImGui::Spacing();

    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.075f, 0.080f, 0.115f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14, 12));
    if (mono) ImGui::PushFont(mono);
    ImGui::InputTextMultiline("##script", &editor_,
                              ImVec2(-1, ImGui::GetContentRegionAvail().y - 8),
                              ImGuiInputTextFlags_AllowTabInput);
    if (mono) ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::EndChild();
}

void App::draw_console() {
    ImGui::BeginChild("##console", ImVec2(0, 0), false);
    if (ImGui::Button("Clear", ImVec2(70, 26))) {
        std::lock_guard lock(console_mutex_);
        console_.clear();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::TextUnformatted("OUTPUT");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (executing_) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.00f, 0.78f, 0.35f, 1.0f));
        ImGui::TextUnformatted("running...");
        ImGui::PopStyleColor();
    } else if (!last_result_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.86f, 0.90f, 1.0f));
        ImGui::TextUnformatted(last_result_.c_str());
        ImGui::PopStyleColor();
    }

    ImGui::Separator();
    ImGui::BeginChild("##console-scroll", ImVec2(0, 0), false,
                      ImGuiWindowFlags_HorizontalScrollbar);
    {
        std::lock_guard lock(console_mutex_);
        if (mono) ImGui::PushFont(mono);
        for (const auto& line : console_) {
            ImGui::PushStyleColor(ImGuiCol_Text, level_color(line.level));
            ImGui::TextUnformatted(line.text.c_str());
            ImGui::PopStyleColor();
        }
        if (mono) ImGui::PopFont();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::EndChild();
}

void App::draw_status_bar() {
    ImGui::Separator();
    const Session session = [this] {
        std::lock_guard lock(session_mutex_);
        return session_;
    }();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.55f, 0.58f, 0.70f, 1.0f));
    ImGui::Text("v%s", version());
    ImGui::SameLine();
    ImGui::TextUnformatted("|");
    ImGui::SameLine();
    ImGui::Text("%s", session.connected ? (session.mode + " attached").c_str() : "no session");
    if (!status_.empty()) {
        ImGui::SameLine();
        ImGui::TextUnformatted("|");
        ImGui::SameLine();
        ImGui::TextUnformatted(status_.c_str());
    }
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 220);
    ImGui::TextUnformatted("Insert toggles the menu; F5 runs");
    ImGui::PopStyleColor();
}

void App::draw_updates_modal() {
    if (!updates_open_) return;
    ImGui::OpenPopup("Updates");
    ImGui::SetNextWindowSize(ImVec2(620, 480), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal("Updates", &updates_open_, ImGuiWindowFlags_NoResize)) {
        const auto snapshot = updates_.snapshot();
        ImGui::Text("Installed  %s", snapshot.installed.empty() ? version() : snapshot.installed.c_str());
        ImGui::Text("Latest     %s", snapshot.latest.empty() ? "-" : snapshot.latest.c_str());
        ImGui::Text("Checked    %s%s", snapshot.checked_at.empty() ? "-" : snapshot.checked_at.c_str(),
                    snapshot.from_cache ? "  (cache)" : "");
        ImGui::PushStyleColor(ImGuiCol_Text, phase_color(snapshot.phase));
        ImGui::Text("Status     %s", phase_label(snapshot.phase));
        ImGui::PopStyleColor();
        if (!snapshot.error.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.00f, 0.42f, 0.46f, 1.0f));
            ImGui::TextWrapped("%s", snapshot.error.c_str());
            ImGui::PopStyleColor();
        }

        ImGui::Spacing();
        ImGui::BeginDisabled(snapshot.phase == UpdateSnapshot::Phase::Checking ||
                             snapshot.phase == UpdateSnapshot::Phase::Downloading);
        if (ImGui::Button("Check now", ImVec2(120, 32))) updates_.check_now();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(snapshot.phase != UpdateSnapshot::Phase::Available);
        if (ImGui::Button("Download update", ImVec2(150, 32))) updates_.download();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(snapshot.phase != UpdateSnapshot::Phase::Ready);
        if (ImGui::Button("Install and restart", ImVec2(160, 32))) apply_update();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Release page", ImVec2(120, 32))) open_release_page();

        if (snapshot.phase == UpdateSnapshot::Phase::Ready && !snapshot.staged_path.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.47f, 0.90f, 0.62f, 1.0f));
            ImGui::TextWrapped("Verified download: %s", snapshot.staged_path.c_str());
            ImGui::PopStyleColor();
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Release notes");
        ImGui::BeginChild("##notes", ImVec2(0, 0), true);
        ImGui::TextWrapped("%s", snapshot.notes.empty() ? "No notes cached yet." : snapshot.notes.c_str());
        ImGui::EndChild();
        ImGui::EndPopup();
    }
}

void App::draw_toasts() {
    const ULONGLONG now = GetTickCount64();
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                 [now](const Toast& toast) { return toast.until < now; }),
                  toasts_.end());
    if (toasts_.empty()) return;

    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 20,
                                   ImGui::GetIO().DisplaySize.y - 70),
                            ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.94f);
    ImGui::Begin("##toasts", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoSavedSettings);
    for (const auto& toast : toasts_) {
        ImGui::PushStyleColor(ImGuiCol_Text, toast.error ? ImVec4(1.00f, 0.42f, 0.46f, 1.0f)
                                                         : ImVec4(0.55f, 0.86f, 0.90f, 1.0f));
        ImGui::TextUnformatted(toast.text.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::End();
}

void App::frame() {
    poll_targets();

    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
    if (ImGui::GetIO().KeyCtrl && ImGui::GetIO().KeyShift) {
        if (ImGui::IsKeyPressed(ImGuiKey_S, false)) attach_sandbox();
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) attach_roblox();
    }

    if (!update_started_) {
        update_started_ = true;
        updates_.check_background();
    }
    {
        const auto update = updates_.snapshot();
        if (!update.error.empty() && update.error != last_update_error_) {
            last_update_error_ = update.error;
            push("warn", "update check: " + update.error);
        }
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    draw_top_bar();
    draw_updates_modal();

    const float middle = ImGui::GetContentRegionAvail().y - 30;
    ImGui::BeginChild("##middle", ImVec2(0, middle), false);
    draw_sidebar();
    ImGui::SameLine();
    ImGui::BeginChild("##right", ImVec2(0, 0), false);
    draw_editor();
    ImGui::Separator();
    draw_console();
    ImGui::EndChild();
    ImGui::EndChild();

    draw_status_bar();
    ImGui::End();
    ImGui::PopStyleVar();

    draw_toasts();
}

} // namespace cae::ui
