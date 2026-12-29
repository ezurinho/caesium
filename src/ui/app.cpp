#include "ui/app.hpp"
#include "ui/app_util.hpp"
#include "ui/fonts.hpp"
#include "ui/search_scope.hpp"

#include "common/bookmarks.hpp"
#include "common/caseops.hpp"
#include "common/color.hpp"
#include "common/complete.hpp"
#include "common/docstats.hpp"
#include "common/editops.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/luau_format.hpp"
#include "common/minimap.hpp"
#include "common/paths.hpp"
#include "common/sha256.hpp"
#include "common/nav.hpp"
#include "common/outline.hpp"
#include "common/outfmt.hpp"
#include "common/pipe.hpp"
#include "common/recent.hpp"
#include "common/replace.hpp"
#include "common/regex.hpp"
#include "common/queue_history.hpp"
#include "common/search.hpp"
#include "common/version.hpp"
#include "common/workspace_presets.hpp"
#include "common/runqueue.hpp"
#include "common/http.hpp"
#include "common/update_schedule.hpp"
#include "common/update_feed.hpp"
#include "common/update_apply.hpp"

#include <ctime>
#include "common/scripthub.hpp"
#include "common/sunc.hpp"
#include "common/transform_history.hpp"
#include "ui/auto_save.hpp"
#include "ui/design.hpp"
#include "ui/recovery.hpp"
#include "ui/backup_now.hpp"
#include "ui/backup_remind.hpp"
#include "ui/session_words.hpp"
#include "ui/close_guard.hpp"
#include "ui/close_others.hpp"
#include "ui/first_run.hpp"
#include "ui/focus_mode.hpp"
#include "ui/tab_duplicate.hpp"
#include "ui/tab_rename.hpp"
#include "ui/word_wrap.hpp"
#include "ui/hub_clear.hpp"
#include "ui/font_zoom.hpp"
#include "ui/zoom_badge.hpp"
#include "ui/hub_search.hpp"
#include "ui/hub_sort.hpp"
#include "ui/hub_transfer.hpp"
#include "ui/log_filter.hpp"
#include "ui/modal_layout.hpp"
#include "inject/preflight.hpp"
#include "ui/session_export.hpp"
#include "ui/settings_transfer.hpp"
#include "ui/tab_reopen.hpp"
#include "ui/update_gate.hpp"
#include "ui/title_uptime.hpp"
#include "ui/word_count.hpp"
#include "ui/session_words.hpp"

#include <TextEditor.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string_view>

namespace cae::ui {


// 0.80.0: attach retry ceiling shared by attach_roblox and finish_inject_worker.
constexpr int kAttachMaxTries = 5;


bool App::initialize(HWND window, std::string& error) {
    window_ = window;
    updates_.start();
    {
        wchar_t user_buf[256] = {};
        const DWORD user_len = GetEnvironmentVariableW(L"USERNAME", user_buf, 256);
        if (user_len > 0 && user_len < 256) user_name_ = utf8(std::wstring(user_buf, user_len));
    }

    // A named profile gets its own settings and tabs, so a second window with
    // another profile runs side by side without sharing state.
    profile_name_ = paths::profile_slug(paths::arg_value(GetCommandLineW(), L"--profile"));
    if (data_root_.empty()) data_root_ = paths::app_data_directory(profile_name_);
    if (!render_mode_) pipe::cleanup_stale_tokens();

    load_state();
    active_theme_ = theme_at(theme_index_);

    // First-run tips: only when the marker file is missing, and never in the
    // render harness (its temp data root is wiped every pass).
    if (!render_mode_) {
        const std::wstring marker = paths::join(data_root_, wide(fx::kFirstRunMarkerName));
        if (fx::should_show_tips(paths::file_exists(marker), tips_dismissed_)) tips_open_ = true;
    }

    if (tabs_.empty()) {
        tabs_.add("demo.lua", {}, 
                  "-- Caesium sandbox demo\n"
                  "print(\"Caesium\", identifyexecutor())\n"
                  "for i = 1, 3 do\n"
                  "    task.spawn(function() print(\"task\", i) end)\n"
                  "end\n"
                  "print(\"identity\", getidentity())\n");
    }
    for (auto& tab : tabs_.items()) {
        tab.text = normalize_text(tab.text);
        auto editor = std::make_unique<TextEditor>();
        apply_editor_palette(*editor, active_theme_);
        editor->SetText(tab.text);
        tab.dirty = false;
        editors_.push_back(std::move(editor));
    }
    apply_current_theme();
    apply_always_on_top();
    refresh_workspace_scripts();

    refresh_agent_status();
    push("app", "workspace ready; F5 runs, Ctrl+N opens a tab");
    finish_update_marker();
    poll_targets();
    if (std::wstring_view(GetCommandLineW()).find(L"--sandbox") != std::wstring_view::npos) {
        attach_sandbox();
    }
    error.clear();
    return true;
}

// A close mid-inject must not terminate: a joinable std::thread destructor
// calls std::terminate. Detach instead; the bounded inject finishes or fails
// alone and the process is tearing down anyway.
App::~App() {
    if (inject_worker_.joinable()) inject_worker_.detach();
}

void App::shutdown() {
    save_state();
    disconnect();
    updates_.stop();
    if (hub_worker_.joinable()) hub_worker_.join();
}

std::wstring App::core_path() const {
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::filesystem::path path(module);
    path.replace_filename(L"caesium-core.dll");
    return path.wstring();
}

std::string App::core_utf8() const { return utf8(core_path()); }

// ---------------------------------------------------------------------------
// State

void App::load_state() {
    state_load_attempted_ = true;
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;

    const std::wstring settings_path = paths::join(root, L"settings.json");
    if (const auto text = paths::read_text(settings_path)) {
        std::string parse_error;
        if (const auto settings = json::parse(*text, parse_error); settings && settings->is_object()) {
            if (const auto* id = settings->find("theme"); id && id->is_string()) {
                theme_index_ = theme_index_for(id->as_string(), 0);
            }
            if (const auto* accent = settings->find("accent"); accent && accent->is_string()) {
                accent_preset_ = accent_preset_find(accent->as_string());
            }
            if (const auto* rgb = settings->find("rgb"); rgb && rgb->is_bool()) {
                rgb_cycle_ = rgb->as_bool();
            }
            if (const auto* follow = settings->find("follow"); follow && follow->is_bool()) {
                follow_ = follow->as_bool();
            }
            if (const auto* motion = settings->find("reduce_motion"); motion && motion->is_bool()) {
                reduce_motion_ = motion->as_bool();
            }
            if (const auto* focus = settings->find("focus_mode"); focus && focus->is_bool()) {
                focus_mode_ = focus->as_bool();
            }
            word_wrap_ = wrap::from_settings(settings->find(wrap::kSettingsKey), word_wrap_);
            if (const auto* map = settings->find("minimap"); map && map->is_bool()) {
                minimap_ = map->as_bool();
            }
            if (const auto* mode = settings->find("mode"); mode && mode->is_string()) {
                simple_mode_ = mode->as_string() != "advanced";
            }
            if (const auto* height = settings->find("console_height");
                height && height->is_number()) {
                console_height_ = std::clamp(static_cast<float>(height->as_number()), 96.0f, 520.0f);
            }
            if (const auto* recent = settings->find("recent"); recent && recent->is_array()) {
                std::vector<std::string> loaded;
                for (const auto& item : recent->items()) {
                    if (!item.is_string()) continue;
                    loaded = cae::recent::push(loaded, item.as_string());
                }
                recent_ = std::move(loaded);
            }
            if (const auto* font = settings->find("font_size"); font && font->is_number()) {
                font_size_ = settings_io::clamp_font_size(static_cast<int>(font->as_number()));
            }
            if (const auto* autoexec = settings->find("autoexec"); autoexec && autoexec->is_bool()) {
                autoexec_enabled_ = autoexec->as_bool();
            }
            if (const auto* autoattach = settings->find("auto_attach"); autoattach && autoattach->is_bool()) {
                auto_attach_enabled_ = autoattach->as_bool();
            }
            if (const auto* sig = settings->find("signature_help"); sig && sig->is_bool()) {
                signature_help_ = sig->as_bool();
            }
            if (const auto* inlay = settings->find("inlay_hints"); inlay && inlay->is_bool()) {
                inlay_hints_ = inlay->as_bool();
            }
            if (const auto* guides = settings->find("indent_guides"); guides && guides->is_bool()) {
                indent_guides_ = guides->as_bool();
            }
            if (const auto* occurrence = settings->find("occurrence_highlight");
                occurrence && occurrence->is_bool()) {
                occurrence_highlight_ = occurrence->as_bool();
            }
            if (const auto* streamer_mode = settings->find("streamer_mode");
                streamer_mode && streamer_mode->is_bool()) {
                streamer_mode_ = streamer_mode->as_bool();
            }
            if (const auto* top = settings->find("always_on_top"); top && top->is_bool()) {
                always_on_top_ = top->as_bool();
            }
            if (const auto* autosave = settings->find("autosave"); autosave && autosave->is_bool()) {
                autosave_enabled_ = autosave->as_bool();
            }
            if (const auto* auto_save = settings->find("auto_save"); auto_save && auto_save->is_bool()) {
                auto_save_enabled_ = auto_save->as_bool();
            }
            if (const auto* format_save = settings->find("format_on_save");
                format_save && format_save->is_bool()) {
                format_on_save_ = format_save->as_bool();
            }
            if (const auto* indent = settings->find("format_indent"); indent && indent->is_number()) {
                const int width = static_cast<int>(indent->as_number());
                if (width == 2 || width == 4) format_indent_width_ = width;
            }
            if (const auto* opacity = settings->find("window_opacity");
                opacity && opacity->is_number()) {
                window_opacity_ = std::clamp(static_cast<float>(opacity->as_number()), 0.55f, 1.0f);
            }
            if (const auto* overlay = settings->find("overlay_opacity");
                overlay && overlay->is_number()) {
                overlay_opacity_ = fx::clamp_overlay_opacity(static_cast<float>(overlay->as_number()));
            }
            if (const auto* last_tab = settings->find("last_tab");
                last_tab && last_tab->is_number()) {
                last_tab_ = static_cast<int>(last_tab->as_number());
            }
            // Command palette recents (0.75.0): newest first, deduped and
            // capped by the loader; junk keys and rows are skipped.
            palette_recents_ = fx::palette_recents_from_settings(settings->find(fx::kPaletteRecentsKey));
            // Session streak (0.76.0): the recorded UTC days come back sorted
            // and deduped regardless of what the file holds.
            session_days_ = fx::session_days_from_settings(settings->find(fx::kSessionDaysKey));
        }
    }

    TabsState state;
    if (load_tabs(paths::join(root, L"tabs.json"), state)) {
        tabs_.restore(state);
    }
    // Tab history: the persisted last visited tab wins over tabs.json "active"
    // when it is still in range; the clamp refuses junk and empty states.
    const int restored_tab = fx::clamp_last_tab(last_tab_, tabs_.count());
    if (restored_tab >= 0) {
        tabs_.set_active(restored_tab);
        last_tab_hint_ = tabs_.items()[static_cast<size_t>(restored_tab)].name;
    } else {
        last_tab_ = -1;
        last_tab_hint_.clear();
    }
    if (const auto text = paths::read_text(paths::join(root, L"presets.json"))) {
        std::string preset_error;
        std::vector<cae::presets::Preset> loaded;
        if (cae::presets::from_json(*text, loaded, preset_error)) presets_ = std::move(loaded);
    }
    if (const auto text = paths::read_text(paths::join(root, L"history.json"))) {
        std::string history_error;
        std::vector<cae::txn::Entry> loaded;
        if (cae::txn::from_json(*text, loaded, history_error)) history_ = std::move(loaded);
    }
    if (const auto text = paths::read_text(paths::join(root, L"queue_history.json"))) {
        std::string queue_error;
        std::vector<cae::qh::Entry> loaded;
        if (cae::qh::from_json(*text, loaded, queue_error)) queue_history_ = std::move(loaded);
    }
    // Crash recovery (0.92.0): recovery-*.lua snapshots left by the previous
    // session mean dirty tabs that never made it to disk. One toast, once,
    // naming the count — the palette entries do the opening and the clearing.
    // Never in --render: the captures must not read the developer's temp dir.
    if (!render_mode_) {
        const std::vector<std::wstring> recovery_files = recovery_files_in_temp();
        if (!recovery_files.empty()) {
            push("app", "recovery: " + std::to_string(recovery_files.size()) +
                            " recovery file(s) in the temp directory");
            toast(std::to_string(recovery_files.size()) +
                      " unsaved tabs recovered - see recovery files",
                  fx::ToastKind::Info, 8000);
        }
    }
    // Opening Caesium is the recorded session: today joins the day set, so
    // the streak badge counts it from the first frame on.
    record_session_day();
}

// Session streak (0.76.0): today's UTC epoch day joins the day set. The
// saved state carries the set back out in save_state, so the streak survives
// restarts and grows one day at a time.
void App::record_session_day() {
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    fx::session_days_record(session_days_,
                            fx::epoch_day_from_systemtime(utc.wYear, utc.wMonth, utc.wDay));
    touch_state();
}

void App::save_state() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;

    json::Value settings = json::Value::object();
    settings.set("theme", json::Value(active_theme_.id));
    settings.set("accent", json::Value(accent_preset_ >= 0
                                            ? std::string(accent_presets()[static_cast<size_t>(accent_preset_)].id)
                                            : std::string("default")));
    settings.set("rgb", json::Value(rgb_cycle_));
    settings.set("follow", json::Value(follow_));
    settings.set("reduce_motion", json::Value(reduce_motion_));
    settings.set("focus_mode", json::Value(focus_mode_));
    settings.set(wrap::kSettingsKey, wrap::to_settings(word_wrap_));
    settings.set("minimap", json::Value(minimap_));
    settings.set("mode", json::Value(simple_mode_ ? "simple" : "advanced"));
    settings.set("console_height", json::Value(static_cast<double>(console_height_)));
    json::Value recent = json::Value::array();
    for (const std::string& path : recent_) recent.push_back(path);
    settings.set("recent", std::move(recent));
    settings.set("font_size", json::Value(static_cast<double>(font_size_)));
    settings.set("autoexec", json::Value(autoexec_enabled_));
    settings.set("auto_attach", json::Value(auto_attach_enabled_));
    settings.set("signature_help", json::Value(signature_help_));
    settings.set("inlay_hints", json::Value(inlay_hints_));
    settings.set("indent_guides", json::Value(indent_guides_));
    settings.set("occurrence_highlight", json::Value(occurrence_highlight_));
    settings.set("streamer_mode", json::Value(streamer_mode_));
    settings.set("always_on_top", json::Value(always_on_top_));
    settings.set("autosave", json::Value(autosave_enabled_));
    settings.set("auto_save", json::Value(auto_save_enabled_));
    settings.set("format_on_save", json::Value(format_on_save_));
    settings.set("format_indent", json::Value(static_cast<double>(format_indent_width_)));
    settings.set("window_opacity", json::Value(static_cast<double>(window_opacity_)));
    settings.set("overlay_opacity", json::Value(static_cast<double>(overlay_opacity_)));
    settings.set("last_tab", json::Value(last_tab_));
    settings.set(fx::kPaletteRecentsKey, fx::palette_recents_to_settings(palette_recents_));
    settings.set(fx::kSessionDaysKey, fx::session_days_to_settings(session_days_));
    paths::write_text(paths::join(root, L"settings.json"), json::dump(settings), error);

    save_tabs(paths::join(root, L"tabs.json"), tabs_.snapshot(), error);
    save_presets_file();
    save_history_file();
    save_queue_history_file();
    state_save_pending_ = false;
}

void App::touch_state() {
    state_save_pending_ = true;
    state_change_at_ = GetTickCount64();
}

// Window opacity: the whole window fades to the chosen alpha through a layered
// window; 100 % removes WS_EX_LAYERED so the default composited path is back.
void App::apply_window_opacity() {
    if (!window_) return;
    const int alpha = static_cast<int>(std::clamp(window_opacity_, 0.55f, 1.0f) * 255.0f + 0.5f);
    if (alpha == applied_opacity_) return;
    applied_opacity_ = alpha;
    LONG_PTR ex = GetWindowLongPtrW(window_, GWL_EXSTYLE);
    if (alpha >= 255) {
        if (ex & WS_EX_LAYERED) {
            SetWindowLongPtrW(window_, GWL_EXSTYLE, ex & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
            SetWindowPos(window_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
        return;
    }
    if (!(ex & WS_EX_LAYERED)) {
        SetWindowLongPtrW(window_, GWL_EXSTYLE, ex | WS_EX_LAYERED);
    }
    SetLayeredWindowAttributes(window_, 0, static_cast<BYTE>(alpha), LWA_ALPHA);
}

void App::log_action(std::string kind, const std::string& text) {
    action_log_.push(now_text(), std::move(kind), text);
}

void App::toast(std::string text, fx::ToastKind kind, ULONGLONG ms) {
    const char* kind_text = kind == fx::ToastKind::Success ? "success"
                            : kind == fx::ToastKind::Error ? "error"
                                                           : "info";
    const std::string time = now_text();
    action_log_.push(time, kind_text, text);
    // 0.68.0: the toast fades, the record stays. The viewer shows the last 50
    // under the activity log so a message that scrolled off can still be read.
    toast_history_.push(time, kind_text, text);
    const ULONGLONG now = GetTickCount64();
    toasts_.push_back(Toast{std::move(text), now, now + ms, kind});
    while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

void App::cycle_accent_preset() {
    accent_preset_ = fx::accent_preset_next(accent_preset_,
                                            static_cast<int>(accent_presets().size()));
    apply_current_theme();
    touch_state();
    const std::string name = accent_preset_ < 0
                                 ? "theme default"
                                 : accent_presets()[static_cast<size_t>(accent_preset_)].name;
    toast("accent · " + name);
}

void App::cycle_theme() {
    theme_index_ = fx::theme_cycle_next(theme_index_, static_cast<int>(themes().size()));
    apply_current_theme();
    touch_state();
    toast("theme · " + theme_at(theme_index_).name, fx::ToastKind::Success);
}

void App::toggle_rgb_cycle() {
    rgb_cycle_ = !rgb_cycle_;
    apply_current_theme();
    touch_state();
    toast(rgb_cycle_ ? "rgb cycling on" : "rgb cycling off");
}

void App::set_session_banner(std::string text, bool error) {
    session_banner_ = std::move(text);
    session_banner_error_ = error;
}

void App::clear_session_banner() {
    session_banner_.clear();
    session_banner_error_ = false;
}

void App::preview_theme(const std::string& id) {
    theme_index_ = theme_index_for(id, theme_index_);
    apply_current_theme();
}

void App::apply_current_theme() {
    const Theme& base = theme_at(theme_index_);
    // Hue resolution order: RGB cycling over time wins, then the accent preset
    // chosen in the themes panel, then the theme's own accent.
    float hue = -1.0f;
    if (rgb_cycle_) {
        hue = rgb_hue_now(reduce_motion_);
    } else if (accent_preset_ >= 0 &&
               accent_preset_ < static_cast<int>(accent_presets().size())) {
        hue = accent_presets()[static_cast<size_t>(accent_preset_)].hue;
    }
    last_rgb_hue_ = hue;
    // Every custom-drawn widget reads active_theme_, so a cycling hue reaches
    // the whole workspace, not only the ImGui style colours.
    active_theme_ = hue >= 0.0f ? theme_with_hue(base, hue) : base;
    apply_theme(active_theme_, window_);
    for (auto& editor : editors_) apply_editor_palette(*editor, active_theme_);
}

// ---------------------------------------------------------------------------
// Targets and session

void App::poll_targets() {
    if (preview_targets_frozen_) return;
    const ULONGLONG now = GetTickCount64();
    if (now - last_target_poll_ < 2000) return;
    last_target_poll_ = now;
    targets_ = inject::find_roblox();
    if (targets_.empty()) selected_target_ = 0;
    else if (selected_target_ >= static_cast<int>(targets_.size())) {
        selected_target_ = static_cast<int>(targets_.size()) - 1;
    }
    // 0.80.0: the inject + pipe-wait used to run right here on the UI thread
    // (a slow inject white-washed the window). Drain any finished worker first.
    pump_inject_worker();

    // Armed "wait for game": attach the moment a loaded copy shows up, give up
    // after kWaitForGameMs. Runs from the 2 s poll so the UI never blocks.
    if (wait_started_ != 0 && !connected_.load()) {
        const int elapsed = static_cast<int>(now - wait_started_);
        const int left = inject::wait_remaining_ms(elapsed);
        if (left <= 0) {
            wait_started_ = 0;
            attach_status_ = "no game appeared in 60 s";
            push("warn", attach_status_);
        } else if (inject::pick_target(targets_) >= 0) {
            wait_started_ = 0;
            push("app", "game window found - attaching");
            if (!preview_hold_pending_core_ && !render_mode_) attach_roblox();
        }
    }
    // Auto-attach: a loaded place is detected and nobody is attached. The
    // session starts without the user pressing anything, and the 15 s gap plus
    // the detach pid keep a failed or detached session from looping.
    if (!connected_.load() && pending_core_pid_ == 0 && auto_attach_enabled_ &&
        !preview_hold_pending_core_ && !render_mode_ &&
        inject::attach_stage(targets_) == inject::AttachStage::Ready) {
        const int pick = inject::pick_target(targets_);
        if (pick >= 0) {
            const uint32_t pid = targets_[static_cast<size_t>(pick)].pid;
            if (pid != manual_detach_pid_ &&
                (pid != last_auto_attach_pid_ || now - last_auto_attach_tick_ >= 15000)) {
                last_auto_attach_pid_ = pid;
                last_auto_attach_tick_ = now;
                push("app", "game detected (pid " + std::to_string(pid) + ") - attaching automatically");
                attach_roblox();
            }
        }
    } else if (inject::attach_stage(targets_) != inject::AttachStage::Ready) {
        // The game closed or went back to the loading screen: forget the old
        // pid so the next place loads and attaches on its own.
        last_auto_attach_pid_ = 0;
        manual_detach_pid_ = 0;
    }
}

bool App::home_only_targets() const {
    if (targets_.empty()) return false;
    bool any_home = false;
    for (const auto& target : targets_) {
        if (target.kind == inject::RobloxKind::Store) {
            any_home = true;
            continue;
        }
        if (target.kind != inject::RobloxKind::Player || target.tray || target.secondary) continue;
        // A join command line, an experience title or the client log saying a
        // place loaded all mean a game is running, even when the command line
        // could not be read or a transient log stop left home set.
        if (!target.home || target.game_window || target.in_game_log) return false;
        any_home = true;
    }
    return any_home;
}

void App::push(std::string level, std::string text) {
    // rconsoleclear arrives as a log line with level "clear"; it wipes the
    // buffer instead of adding a line of its own.
    if (level == "clear") {
        std::lock_guard lock(console_mutex_);
        console_.clear();
        return;
    }
    // Prints belong in the log; only warnings, errors and app events pop a
    // toast, otherwise a chatty script buries the editor in notifications.
    const bool toast = level != "print" && level != "info";
    // Warn and error lines reach the activity log straight from the reader
    // thread; the ring is mutex-guarded for exactly that.
    const bool log_warn = level == "warn";
    const bool log_error = level == "error";
    std::string log_text;
    if (log_warn || log_error) log_text = text;
    const ULONGLONG until = GetTickCount64() + 4000;
    {
        std::lock_guard lock(console_mutex_);
        console_.push_back({std::move(level), std::move(text), now_text()});
        while (console_.size() > 500) console_.pop_front();
        if (toast) {
            Toast entry;
            entry.text = console_.back().text;
            entry.kind = console_.back().level == "error" ? fx::ToastKind::Error
                                                          : fx::ToastKind::Info;
            entry.born = GetTickCount64();
            entry.until = until;
            pending_toasts_.push_back(std::move(entry));
            while (pending_toasts_.size() > 4) pending_toasts_.pop_front();
        }
    }
    if (log_error) log_action("error", log_text);
    else if (log_warn) log_action("warn", log_text);
}

void App::set_result(std::string text, double ms) {
    std::lock_guard lock(session_mutex_);
    last_result_ = std::move(text);
    last_result_ms_ = ms;
}

void App::queue_error_marker(std::string message) {
    std::lock_guard lock(console_mutex_);
    pending_error_marker_ = std::move(message);
    pending_error_set_ = true;
}

void App::drain_actions() {
    std::deque<Toast> toasts;
    std::string marker;
    bool marker_set = false;
    {
        std::lock_guard lock(console_mutex_);
        toasts.swap(pending_toasts_);
        marker_set = pending_error_set_;
        if (marker_set) marker = std::move(pending_error_marker_);
        pending_error_set_ = false;
        pending_error_marker_.clear();
    }
    for (auto& toast : toasts) {
        toasts_.push_back(std::move(toast));
        // Script warn/error toasts reach the recent-toasts ring too; the ring
        // is mutex-guarded and this runs on the UI thread, same as App::toast.
        const Toast& placed = toasts_.back();
        toast_history_.push(now_text(),
                            placed.kind == fx::ToastKind::Error ? "error" : "info",
                            placed.text);
        while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
    }
    if (marker_set) mark_error_line(marker);
}

void App::reader_loop() {
    proto::Reader reader;
    std::vector<char> buffer(64 * 1024);
    while (!reader_stop_) {
        DWORD pending = 0;
        DWORD read = 0;
        bool have = false;
        bool gone = false;
        {
            std::lock_guard lock(io_mutex_);
            if (!pipe::available(pipe_, pending)) {
                gone = true;
            } else if (pending > 0) {
                const DWORD want =
                    static_cast<DWORD>(std::min<size_t>(pending, buffer.size()));
                if (ReadFile(pipe_, buffer.data(), want, &read, nullptr) && read > 0) {
                    have = true;
                } else {
                    gone = true;
                }
            }
        }
        if (!have) {
            if (gone) break;
            Sleep(4);
            continue;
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
                bool exec_ok = false;
                if (body) {
                    const double ms =
                        body->find("ms") ? body->find("ms")->as_number() : 0.0;
                    const bool ok = body->find("ok") && body->find("ok")->as_bool();
                    exec_ok = ok;
                    if (ok) {
                        char text[64];
                        std::snprintf(text, sizeof(text), "finished in %.1f ms", ms);
                        set_result(text, ms);
                    } else {
                        std::string message = body->find("error")
                                                  ? body->find("error")->as_string()
                                                  : "execution failed";
                        push("error", message);
                        set_result(message, ms);
                        queue_error_marker(std::move(message));
                    }
                }
                last_exec_ok_ = exec_ok;
                queue_advance_pending_ = true;
            } else if (frame->type == proto::MessageType::Error) {
                executing_ = false;
                push("error", frame->body);
                set_result(frame->body, 0.0);
                queue_error_marker(frame->body);
                last_exec_ok_ = false;
                queue_advance_pending_ = true;
            } else if (frame->type == proto::MessageType::Diagnostics) {
                set_result(frame->body, 0.0);
                // Environment panel source: the core probes its live global
                // table and sends the available and missing executor names.
                std::string parse_error;
                const auto body = json::parse(frame->body, parse_error);
                std::lock_guard lock(console_mutex_);
                env_api_.clear();
                env_missing_.clear();
                env_identity_.clear();
                offsets_line_.clear();
                if (body) {
                    // Degraded core: a non-empty init error surfaces as the
                    // dismissible warning strip at the top of the window.
                    if (const auto* init_error = body->find("init_error");
                        init_error && init_error->is_string()) {
                        fx::degraded_banner_report(degraded_banner_, init_error->as_string());
                    } else {
                        fx::degraded_banner_report(degraded_banner_, std::string());
                    }
                    if (const auto* runtime = body->find("runtime"); runtime && runtime->is_object()) {
                        const auto read_list = [runtime](const char* key, std::vector<std::string>& out) {
                            if (const auto* list = runtime->find(key); list && list->is_array()) {
                                for (const auto& item : list->items()) {
                                    if (item.is_string()) out.push_back(item.as_string());
                                }
                            }
                        };
                        read_list("api", env_api_);
                        read_list("missing", env_missing_);
                        if (const auto* idn = runtime->find("identity"); idn && idn->is_number()) {
                            env_identity_ = std::to_string(static_cast<int>(idn->as_number()));
                        }
                        if (const auto* off = runtime->find("offsets"); off && off->is_string()) {
                            offsets_line_ = off->as_string();
                        }
                    }
                    // Live diagnostics panel source: the same reply flattened
                    // into display rows (pid, uptime, mode, version, init
                    // state, init_error, pipe).
                    fx::DiagSnapshot snapshot;
                    snapshot.has_data = true;
                    if (const auto* pid = body->find("pid"); pid && pid->is_number()) {
                        snapshot.pid = std::to_string(static_cast<int>(pid->as_number()));
                    }
                    if (const auto* up = body->find("uptime_ms"); up && up->is_number()) {
                        snapshot.uptime_ms = static_cast<unsigned long long>(up->as_number());
                    }
                    if (const auto* mode = body->find("mode"); mode && mode->is_string()) {
                        snapshot.mode = mode->as_string();
                    }
                    if (const auto* ver = body->find("version"); ver && ver->is_string()) {
                        snapshot.version = ver->as_string();
                    }
                    if (const auto* pipe_name = body->find("pipe"); pipe_name && pipe_name->is_string()) {
                        snapshot.pipe = pipe_name->as_string();
                    }
                    if (const auto* err = body->find("init_error"); err && err->is_string()) {
                        snapshot.init_error = err->as_string();
                    }
                    diag_snapshot_ = std::move(snapshot);
                    diag_refreshed_at_ = GetTickCount64();
                }
            } else if (frame->type == proto::MessageType::Explorer) {
                std::string parse_error;
                const auto body = json::parse(frame->body, parse_error);
                if (body && body->is_object()) {
                    const bool ok = body->find("ok") && body->find("ok")->as_bool(false);
                    if (ok) {
                        std::vector<InstanceNode> nodes;
                        if (const auto* list = body->find("nodes"); list && list->is_array()) {
                            for (const auto& item : list->items()) {
                                if (!item.is_object()) continue;
                                InstanceNode node;
                                if (const auto* depth = item.find("depth"); depth && depth->is_number()) {
                                    node.depth = static_cast<int>(depth->as_number());
                                }
                                if (const auto* cls = item.find("class"); cls && cls->is_string()) {
                                    node.cls = cls->as_string();
                                }
                                if (const auto* name = item.find("name"); name && name->is_string()) {
                                    node.name = name->as_string();
                                }
                                if (const auto* path = item.find("path"); path && path->is_string()) {
                                    node.path = path->as_string();
                                }
                                if (const auto* service = item.find("service");
                                    service && service->is_bool()) {
                                    node.service = service->as_bool(false);
                                }
                                nodes.push_back(std::move(node));
                            }
                        }
                        int services = 0;
                        if (const auto* count = body->find("services"); count && count->is_number()) {
                            services = static_cast<int>(count->as_number());
                        }
                        explorer_nodes_ = std::move(nodes);
                        explorer_status_ = "live \xc2\xb7 " + std::to_string(explorer_nodes_.size()) +
                                           " instances \xc2\xb7 " + std::to_string(services) + " services";
                        if (explorer_selected_ >= static_cast<int>(explorer_nodes_.size())) {
                            explorer_selected_ = 0;
                        }
                    } else {
                        std::string message = "could not read the instance tree";
                        if (const auto* text = body->find("error"); text && text->is_string()) {
                            message = text->as_string();
                        }
                        explorer_nodes_.clear();
                        explorer_status_ = message;
                    }
                }
            }
        }
    }

    connected_ = false;
    explorer_requested_at_ = 0;
    {
        std::lock_guard lock(session_mutex_);
        session_.connected = false;
    }
    push("app", "disconnected");
}

std::string pipe_error_hint(DWORD error) {
    switch (error) {
        case ERROR_FILE_NOT_FOUND:
            return "the core has not opened its pipe yet";
        case ERROR_ACCESS_DENIED:
            return "access denied: the game runs at a higher integrity level or in a container";
        case ERROR_PIPE_BUSY:
            return "all pipe instances are busy";
        case ERROR_BROKEN_PIPE:
        case ERROR_PIPE_NOT_CONNECTED:
            return "the core closed the pipe";
        default:
            return "Windows error " + std::to_string(error);
    }
}

bool ensure_session_token(uint32_t pid, std::string& error) {
    if (pipe::read_token_file(pid)) return true;
    const std::string token = pipe::make_token();
    if (token.empty()) {
        error = "could not make a session token";
        return false;
    }
    if (!pipe::write_token_file(pid, token, error)) {
        error = "could not write the session token: " + error;
        return false;
    }
    return true;
}

void App::connect_pipe(uint32_t pid, int timeout_ms, bool quiet) {
    stop_reader();
    DWORD error = 0;
    const std::wstring name = pipe::name_for(L"workspace", pid);
    pipe_ = pipe::connect(name, timeout_ms, &error);
    std::string failure;
    if (!pipe::valid(pipe_)) {
        failure = pipe_error_hint(error);
    } else {
        const auto token = pipe::read_token_file(pid);
        if (!token) {
            failure = "session token missing for pid " + std::to_string(pid);
        } else if (!pipe::write_all(pipe_, proto::encode(proto::MessageType::Auth, *token))) {
            failure = "could not send the session token";
        }
    }
    if (!failure.empty()) {
        pipe::close(pipe_);
        pending_core_error_ = failure;
        if (!quiet) {
            set_session_banner("attach failed: " + pending_core_error_, true);
            toast("attach failed: " + pending_core_error_, fx::ToastKind::Error, 3200);
        }
        {
            std::lock_guard lock(session_mutex_);
            session_.connected = false;
            session_.error = "pipe connect failed (GetLastError=" + std::to_string(error) + "): " +
                             pending_core_error_;
        }
        if (!quiet) {
            push("error", "could not reach the core pipe for pid " + std::to_string(pid) + " - " +
                              pending_core_error_);
        }
        return;
    }
    pending_core_pid_ = 0;
    clear_session_banner();
    if (!quiet) toast("attached to pid " + std::to_string(pid), fx::ToastKind::Success, 2600);

    env_requested_ = false;
    diag_requested_at_ = 0;
    {
        std::lock_guard lock(console_mutex_);
        offsets_line_.clear();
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

void App::retry_pending_core() {
    if (pending_core_pid_ == 0 || connected_.load()) {
        if (connected_.load() && !session_banner_.empty() && !preview_hold_pending_core_) clear_session_banner();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (preview_hold_pending_core_) {
        // Render-only previews: keep the strip pinned after a preview set it directly.
        if (session_banner_.empty()) set_session_banner("core pipe timeout for pid 7040", true);
        return;
    }
    const unsigned elapsed = static_cast<unsigned>((now - pending_core_at_) / 1000);
    if (elapsed < 45) {
        set_session_banner("waiting for core pipe · " + std::to_string(elapsed) + " s of 45 s" +
                           (pending_core_error_.empty() ? "" : " · " + pending_core_error_));
    }
    if (now - pending_core_at_ > 45000) {
        const uint32_t pid = pending_core_pid_;
        pending_core_pid_ = 0;
        attach_status_ = "core pipe timeout";
        set_session_banner("core pipe timeout for pid " + std::to_string(pid), true);
        toast("core did not open its pipe in 45 s; press attach again or use sandbox", fx::ToastKind::Error, 4200);
        push("error", "core did not answer for pid " + std::to_string(pid) + " after 45 s - " +
                          pending_core_error_ + "; press attach again or use sandbox");
        return;
    }
    if (now - pending_core_last_try_ < 400) return;
    pending_core_last_try_ = now;
    if (preview_hold_pending_core_) return;
    connect_pipe(pending_core_pid_, 150, true);
}

void App::stop_reader() {
    reader_stop_ = true;
    // The reader polls, so it leaves within one Sleep tick; join before the
    // handle closes so it never touches a dead pipe.
    if (reader_.joinable()) reader_.join();
    {
        std::lock_guard lock(io_mutex_);
        pipe::close(pipe_);
    }
    connected_ = false;
}

bool App::write_frame(std::string frame) {
    std::lock_guard lock(io_mutex_);
    if (!pipe::valid(pipe_)) return false;
    return pipe::write_all(pipe_, frame);
}

void App::disconnect() {
    const bool was = connected_.load();
    if (was) {
        std::lock_guard lock(session_mutex_);
        // Remember which pid the user detached from so auto-attach does not
        // immediately grab the same game again.
        if (session_.pid != 0 && session_.pid != GetCurrentProcessId()) manual_detach_pid_ = session_.pid;
    }
    pending_core_pid_ = 0;
    clear_session_banner();
    stop_reader();
    if (was) toast("disconnected", fx::ToastKind::Info, 1800);
    if (!run_queue_.jobs.empty()) queue_clear();
    {
        std::lock_guard lock(session_mutex_);
        session_.connected = false;
    }
    {
        std::lock_guard lock(console_mutex_);
        offsets_line_.clear();
    }
    wait_started_ = 0;
}

bool App::update_blocks_attach(std::string& reason) {
    // Mandatory update gate: a build below the minimum supported version is
    // blocked even with no cached answer or no network (0.40.0 can never load
    // the core), and any known newer release (available, downloading, staged)
    // blocks inject and sandbox until the app runs the new build.
    const UpdateSnapshot up = updates_.snapshot();
    const bool pending = up.phase == UpdateSnapshot::Phase::Available ||
                         up.phase == UpdateSnapshot::Phase::Downloading ||
                         up.phase == UpdateSnapshot::Phase::Ready;
    const std::string state = up.phase == UpdateSnapshot::Phase::Ready
                                  ? "verified download ready: installing and restarting now"
                              : up.phase == UpdateSnapshot::Phase::Downloading
                                  ? "downloading and verifying the update now"
                              : up.phase == UpdateSnapshot::Phase::Available
                                  ? "downloading the update now"
                                  : "";
    const fx::AttachGate gate = fx::attach_gate(version(), up.latest, pending, state);
    if (!gate.blocked) return false;
    reason = gate.reason;
    updates_open_ = true;
    return true;
}

bool App::attach_roblox() {
    {
        std::string reason;
        if (update_blocks_attach(reason)) {
            attach_status_ = reason;
            push("warn", reason);
            return false;
        }
    }
    poll_targets();
    // 0.82.0: log the preflight (loader, signal, pid, next step) before every
    // attach attempt, so a failure names the launcher and the reason.
    push("info", inject::preflight_line(targets_, inject::is_elevated()));
    switch (inject::attach_stage(targets_)) {
        case inject::AttachStage::NoProcess:
            attach_status_ = inject::kNoRobloxHint;
            push("warn", inject::kNoRobloxHint);
            return false;
        case inject::AttachStage::SecondaryOnly:
            attach_status_ = inject::kSecondaryOnlyHint;
            push("warn", inject::kSecondaryOnlyHint);
            return false;
        case inject::AttachStage::HomeOnly:
            attach_status_ = inject::kHomeScreenHint;
            push("warn", inject::kHomeScreenHint);
            return false;
        case inject::AttachStage::Ready:
            break;
        case inject::AttachStage::AccessDenied:
            break;
    }
    if (selected_target_ < 0 || selected_target_ >= static_cast<int>(targets_.size()))
        selected_target_ = 0;
    // pick_target ranks the copies: a game with a window first, then a game,
    // then a windowed copy, then any accessible player. Roblox leaves
    // windowless tray copies behind, so the first process in the list is not
    // always the one the user is playing.
    int pick = inject::pick_target(targets_);
    if (pick < 0) {
        const auto& target = targets_[static_cast<size_t>(selected_target_)];
        attach_status_ = "access denied (pid " + std::to_string(target.pid) + "): " + target.access_error;
        push("error", "Roblox Player (pid " + std::to_string(target.pid) +
                          ") is running but access was denied: " + target.access_error);
        return false;
    }
    // The client can refuse the first remote thread while a place is still
    // loading. inject::inject itself now runs on a worker (0.80.0) so the UI
    // keeps drawing; retries re-arm here from pump_inject_worker after the
    // usual backoff. Prep stays synchronous: every call below is a fast
    // process/module poll.
    constexpr int kAttachTries = 5;
    if (inject_phase_.load() == 3) {
        // Waiting to retry; leave the banner as the retry status set it.
        return true;
    }
    const int attempt = inject_attempts_ + 1;
    if (attempt > kAttachTries) return false; // pump guards this; belt and braces
    const auto& target = targets_[static_cast<size_t>(pick)];
    selected_target_ = pick;
    // A previous attach may have loaded the core and only missed the pipe
    // (slow load, old timeout). Injecting again would just bump the DLL
    // refcount without running DllMain, so connect to the existing core.
    std::string loaded_error;
    if (inject::module_loaded(target.pid, core_path(), loaded_error)) {
        if (!pipe::read_token_file(target.pid)) {
            attach_status_ = "core is loaded in pid " + std::to_string(target.pid) +
                             " but its session token is missing; restart the game";
            push("error", attach_status_);
            return false;
        }
        attach_status_.clear();
        wait_started_ = 0;
        // 0.80.0: no 3 s blocking wait on the UI thread - try quickly, then
        // hand the wait to the 45 s pending-core machinery.
        connect_pipe(target.pid, 500);
        if (!connected_.load()) {
            pending_core_pid_ = target.pid;
            pending_core_at_ = GetTickCount64();
            pending_core_last_try_ = 0;
            push("warn", "core already loaded in pid " + std::to_string(target.pid) +
                              " - waiting for its pipe");
        }
        return true;
    }
    {
        std::string token_error;
        if (!ensure_session_token(target.pid, token_error)) {
            attach_status_ = "attach failed: " + token_error;
            push("error", attach_status_);
            return false;
        }
    }
    inject_attempts_ = attempt;
    inject_worker_pid_ = target.pid;
    attach_status_ = "injecting into pid " + std::to_string(target.pid) +
                     " (attempt " + std::to_string(attempt) + "/" +
                     std::to_string(kAttachTries) + ")";
    push("app", attach_status_);
    wait_started_ = 0;
    if (inject_worker_.joinable()) inject_worker_.join();
    inject_worker_ok_.store(false);
    inject_phase_.store(1);
    inject_worker_ = std::thread([this, pid = target.pid, path = core_path()]() {
        std::string err;
        const bool ok = inject::inject(pid, path, err);
        {
            std::lock_guard lock(console_mutex_);
            inject_worker_error_ = std::move(err);
        }
        inject_worker_ok_.store(ok);
        inject_phase_.store(2);
    });
    return true;
}

// 0.80.0: picks up a finished inject worker. Success hands the pipe wait to
// the pending-core machinery (45 s of frame-friendly retries); a retryable
// failure re-arms attach_roblox after the usual backoff.
void App::finish_inject_worker() {
    if (inject_worker_.joinable()) inject_worker_.join();
    inject_phase_.store(0);
    const uint32_t pid = inject_worker_pid_;
    std::string err;
    {
        std::lock_guard lock(console_mutex_);
        err = std::move(inject_worker_error_);
        inject_worker_error_.clear();
    }
    if (inject_worker_ok_.load()) {
        attach_status_.clear();
        wait_started_ = 0;
        push("app", "core injected into pid " + std::to_string(pid) + "; waiting for its pipe");
        pending_core_pid_ = pid;
        pending_core_at_ = GetTickCount64();
        pending_core_last_try_ = 0;
        connect_pipe(pid, 500);
        if (!connected_.load()) {
            push("warn", "core pipe not up yet for pid " + std::to_string(pid) +
                              " - still trying for 45 s");
        }
        inject_attempts_ = 0;
        return;
    }
    if (inject::is_retryable_inject_error(err) && inject_attempts_ < kAttachMaxTries) {
        attach_status_ = "retrying attach (" + std::to_string(inject_attempts_) + "/" +
                         std::to_string(kAttachMaxTries) + "): " + err;
        push("warn", attach_status_);
        inject_next_retry_ = GetTickCount64() + inject::retry_delay_ms(inject_attempts_);
        last_target_poll_ = 0;
        inject_phase_.store(3);
        return;
    }
    attach_status_ = "inject failed: " + err;
    push("error", attach_status_);
    inject_attempts_ = 0;
}

void App::pump_inject_worker() {
    const int phase = inject_phase_.load();
    if (phase == 2) {
        finish_inject_worker();
    } else if (phase == 3 && GetTickCount64() >= inject_next_retry_) {
        inject_phase_.store(0);
        attach_roblox();
    }
}

bool App::attach_sandbox() {
    {
        std::string reason;
        if (update_blocks_attach(reason)) {
            attach_status_ = reason;
            push("warn", reason);
            return false;
        }
    }
    {
        std::string token_error;
        if (!ensure_session_token(GetCurrentProcessId(), token_error)) {
            push("error", token_error);
            return false;
        }
    }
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
    if (connected_.load() && autoexec_enabled_) run_autoexec();
    return true;
}

// ---------------------------------------------------------------------------
// Tabs

TextEditor& App::editor_at(int index) {
    return *editors_[static_cast<size_t>(index)];
}

EditorTab* App::active_tab() { return tabs_.active(); }

void App::sync_active_tab() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    std::string text = normalize_text(editor_at(index).GetText());
    if (text != tab.text) {
        tab.text = std::move(text);
        tab.dirty = true;
        touch_state();
    }
    // Backup reminder clock: stamp the tick the tab went dirty, clear it the
    // moment the buffer matches its durable snapshot again (saved or
    // autosaved). Session-only, never persisted.
    if (tab.dirty) {
        if (tab.dirty_since_ms == 0) tab.dirty_since_ms = GetTickCount64();
    } else {
        tab.dirty_since_ms = 0;
    }
}

void App::pin_tab(int index, bool pin) {
    if (index < 0 || index >= static_cast<int>(tabs_.count())) return;
    int moved_to = index;
    const std::vector<int> order =
        pin ? tabs_.pin(index, &moved_to) : tabs_.unpin(index, &moved_to);
    if (order.empty()) return;
    // The editors vector is index-parallel to the tabs: apply the same
    // permutation so every tab keeps its editor.
    std::vector<std::unique_ptr<TextEditor>> ordered;
    ordered.reserve(editors_.size());
    for (size_t i = 0; i < order.size() && i < editors_.size(); ++i) {
        ordered.push_back(std::move(editors_[static_cast<size_t>(order[i])]));
    }
    editors_ = std::move(ordered);
    select_tab(moved_to);
    EditorTab& tab = tabs_.items()[static_cast<size_t>(moved_to)];
    push("app", std::string(tab.pinned ? "pinned " : "unpinned ") + tab.name);
    toast(std::string(tab.pinned ? "pinned " : "unpinned ") + tab.name);
}

void App::new_tab() {
    const int index = tabs_.add_scratch();
    if (index < 0) {
        push("warn", "tab limit reached");
        return;
    }
    auto editor = std::make_unique<TextEditor>();
    apply_editor_palette(*editor, active_theme_);
    editors_.insert(editors_.begin() + index, std::move(editor));
    select_tab(index);
}

void App::select_tab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.count())) return;
    sync_active_tab();
    tabs_.set_active(index);
    // Tab history: remember the visited tab for the "last tab: X" status hint
    // and the "last_tab" entry in settings.json (restored clamped on launch).
    last_tab_ = index;
    last_tab_hint_ = tabs_.items()[static_cast<size_t>(index)].name;
    touch_state();
}

void App::close_tab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.count())) return;
    if (index == tabs_.active_index()) sync_active_tab();
    // Closed-file stack: tabs loaded from disk remember their path so the
    // Ctrl+Alt+O command can load the file again later. Scratch tabs (no
    // path) never enter the stack.
    if (!tabs_.items()[static_cast<size_t>(index)].path.empty()) {
        recentfiles::recent_files_push(recent_files_, tabs_.items()[static_cast<size_t>(index)].path);
    }
    // Closed-tab stack: snapshot after the sync so the buffer text is the
    // latest, with the strip position to restore it at.
    closed_tabs_.push(tabs_.items()[static_cast<size_t>(index)], index);
    tabs_.close(index);
    if (index < static_cast<int>(editors_.size())) {
        editors_.erase(editors_.begin() + index);
    }
    if (tabs_.empty()) {
        new_tab();
    }
    touch_state();
}

// The tab context menu's "close other tabs": every non-pinned tab except the
// clicked one, through the same close_tab(index) the "close" item uses so
// the closed_tabs_ snapshot and the recent-file stack stay consistent. The
// pinned protection lives in the wiring — the pure helper is pin-blind.
void App::close_other_tabs(int keep_index) {
    if (keep_index < 0 || keep_index >= static_cast<int>(tabs_.count())) return;
    const size_t keep = static_cast<size_t>(keep_index);
    std::vector<size_t> victims =
        close_others::close_other_indices(tabs_.count(), keep);
    std::erase_if(victims, [this](size_t i) { return tabs_.items()[i].pinned; });
    if (victims.empty()) return;
    const bool active_closed =
        std::find(victims.begin(), victims.end(),
                  static_cast<size_t>(tabs_.active_index())) != victims.end();
    // Highest index first: each erasure then cannot shift a victim still to
    // close, and the kept tab only ever slides down, never out.
    for (size_t n = victims.size(); n-- > 0;) {
        close_tab(static_cast<int>(victims[n]));
    }
    if (active_closed) {
        const int kept = keep_index - static_cast<int>(
            std::count_if(victims.begin(), victims.end(),
                          [keep](size_t i) { return i < keep; }));
        select_tab(kept);
    }
    // One tab closed is just a close; the toast earns its spot from two up.
    if (victims.size() > 1) {
        toast("closed " + std::to_string(victims.size()) + " tabs",
              fx::ToastKind::Success);
    }
}
// position (clamped over the live count) with its content, path, pin and
// bookmarks. An empty stack is a warning, not a crash.
void App::reopen_closed_tab() {
    reopen::ClosedTab closed;
    if (!closed_tabs_.pop(closed)) {
        push("warn", "no closed tab to reopen");
        return;
    }
    if (tabs_.count() >= Tabs::kMaxTabs) {
        push("warn", "tab limit reached");
        return;
    }
    const int index =
        reopen::reopen_insert_index(closed.index, static_cast<int>(tabs_.count()));
    // Keep the active tab pointing at the same tab when the insert lands
    // before or on it; select_tab then moves to the reopened one.
    if (tabs_.active_index() >= index) {
        tabs_.set_active(tabs_.active_index() + 1);
    }
    tabs_.items().insert(tabs_.items().begin() + index, std::move(closed.tab));
    auto editor = std::make_unique<TextEditor>();
    apply_editor_palette(*editor, active_theme_);
    editor->SetText(tabs_.items()[static_cast<size_t>(index)].text);
    editors_.insert(editors_.begin() + index, std::move(editor));
    select_tab(index);
    touch_state();
    push("app", "reopened " + tabs_.items()[static_cast<size_t>(index)].name);
    toast("reopened " + tabs_.items()[static_cast<size_t>(index)].name,
          fx::ToastKind::Success);
}

// Ctrl+Alt+O: the most recently closed file comes back through the same
// open_path route the "open" command uses. The path is re-checked on disk
// first — a deleted file is a warning toast, not a half-opened tab. An empty
// stack is a console warning, not a crash.
void App::reopen_closed_file() {
    if (recent_files_.empty()) {
        push("warn", "no closed file to reopen");
        return;
    }
    const recentfiles::RecentClosed entry = recent_files_.front();
    recent_files_.erase(recent_files_.begin());
    const std::wstring file = wide(entry.path);
    std::error_code exists_code;
    if (!std::filesystem::is_regular_file(std::filesystem::path(file), exists_code)) {
        push("warn", "file is gone: " + entry.path);
        toast("file is gone", fx::ToastKind::Error, 3200);
        return;
    }
    open_path(file);
}

void App::duplicate_tab() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(tabs_.count())) {
        push("warn", "no tab to duplicate");
        return;
    }
    if (tabs_.count() >= Tabs::kMaxTabs) {
        push("warn", "tab limit reached");
        return;
    }
    const int at = dup::duplicate_insert_index(index);
    // Keep the active tab pointing at the same tab when the insert lands
    // before or on it; select_tab then moves to the clone.
    if (tabs_.active_index() >= at) {
        tabs_.set_active(tabs_.active_index() + 1);
    }
    tabs_.items().insert(tabs_.items().begin() + at,
                         dup::clone_tab(tabs_.items()[static_cast<size_t>(index)]));
    auto editor = std::make_unique<TextEditor>();
    apply_editor_palette(*editor, active_theme_);
    editor->SetText(tabs_.items()[static_cast<size_t>(at)].text);
    editors_.insert(editors_.begin() + at, std::move(editor));
    select_tab(at);
    touch_state();
    push("app", "duplicated " + tabs_.items()[static_cast<size_t>(at)].name);
    toast("duplicated " + tabs_.items()[static_cast<size_t>(at)].name,
          fx::ToastKind::Success);
}

// Ctrl+Alt+W: the editor wrap preference flips and persists with the rest of
// the profile toggles; a toast names the new state.
void App::toggle_word_wrap() {
    word_wrap_ = wrap::toggled(word_wrap_);
    touch_state();
    log_action("app", word_wrap_ ? "word wrap on" : "word wrap off");
    toast(word_wrap_ ? "word wrap on" : "word wrap off", fx::ToastKind::Success);
}

// Ctrl+Alt+M: the minimap on the right of the editor flips and persists.
void App::toggle_minimap() {
    minimap_ = !minimap_;
    touch_state();
    log_action("app", minimap_ ? "minimap on" : "minimap off");
    toast(minimap_ ? "minimap on" : "minimap off", fx::ToastKind::Success);
}

// Signature help: the call signature popup while typing arguments.
void App::toggle_signature_help() {
    signature_help_ = !signature_help_;
    touch_state();
    log_action("app", signature_help_ ? "signature help on" : "signature help off");
    toast(signature_help_ ? "signature help on" : "signature help off", fx::ToastKind::Success);
}

// Inlay hints: the inferred type after local declarations without a type.
void App::toggle_inlay_hints() {
    inlay_hints_ = !inlay_hints_;
    touch_state();
    log_action("app", inlay_hints_ ? "inlay hints on" : "inlay hints off");
    toast(inlay_hints_ ? "inlay hints on" : "inlay hints off", fx::ToastKind::Success);
}

// Indent guides: faint vertical lines in the leading whitespace.
void App::toggle_indent_guides() {
    indent_guides_ = !indent_guides_;
    touch_state();
    log_action("app", indent_guides_ ? "indent guides on" : "indent guides off");
    toast(indent_guides_ ? "indent guides on" : "indent guides off", fx::ToastKind::Success);
}

// Occurrence highlight: every use of the symbol under the cursor.
void App::toggle_occurrence_highlight() {
    occurrence_highlight_ = !occurrence_highlight_;
    touch_state();
    log_action("app", occurrence_highlight_ ? "occurrence highlight on" : "occurrence highlight off");
    toast(occurrence_highlight_ ? "occurrence highlight on" : "occurrence highlight off",
          fx::ToastKind::Success);
}

// Streamer mode: hides the user name and the user profile folder in the
// output, toasts, activity log and recent files.
void App::toggle_streamer_mode() {
    streamer_mode_ = !streamer_mode_;
    touch_state();
    log_action("app", streamer_mode_ ? "streamer mode on" : "streamer mode off");
    toast(streamer_mode_ ? "streamer mode on" : "streamer mode off", fx::ToastKind::Success);
}

std::string App::shown_text(const std::string& text) const {
    return streamer_mode_ ? streamer::mask_text(text, user_name_) : text;
}

std::string App::shown_path(const std::string& path) const {
    return streamer_mode_ ? streamer::mask_path(path, user_name_) : path;
}

// Always on top: keep the window above other windows.
void App::toggle_always_on_top() {
    always_on_top_ = !always_on_top_;
    apply_always_on_top();
    touch_state();
    log_action("app", always_on_top_ ? "always on top on" : "always on top off");
    toast(always_on_top_ ? "always on top on" : "always on top off", fx::ToastKind::Success);
}

void App::apply_always_on_top() {
    if (!window_ || render_mode_) return;
    SetWindowPos(window_, always_on_top_ ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

// Tab rename in place: the context menu swaps the label for an inline edit;
// committing trims the trailing spaces and an all-whitespace candidate keeps
// the old name. Session-only, nothing on disk.
void App::rename_tab(int index, bool from_strip) {
    if (index < 0 || index >= static_cast<int>(tabs_.count())) return;
    tab_rename_index_ = index;
    tab_rename_strip_ = from_strip;
    tab_rename_buffer_ = tabs_.items()[static_cast<size_t>(index)].name;
    tab_rename_active_ = true;
    tab_rename_focus_ = true;
}

void App::commit_tab_rename(int index) {
    tab_rename_active_ = false;
    if (index < 0 || index >= static_cast<int>(tabs_.count())) return;
    EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    const std::string next = rename_tab::applied(tab.name, tab_rename_buffer_);
    if (next == tab.name) return;  // empty candidate or trimmed no-op
    tab.name = next;
    if (index == tabs_.active_index()) last_tab_hint_ = next;
    touch_state();
    log_action("app", "renamed tab to " + next);
    toast("renamed tab to " + next, fx::ToastKind::Success);
}

void App::cancel_tab_rename() { tab_rename_active_ = false; }

void App::update_tab_name(EditorTab& tab, const std::wstring& path) {
    tab.path = utf8(path);
    tab.name = file_name_utf8(path);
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
    open_path(file);
}

void App::open_path(const std::wstring& file) {
    const std::string path_utf8 = utf8(file);
    if (const int existing = tabs_.find_path(path_utf8); existing >= 0) {
        select_tab(existing);
        return;
    }
    const auto text = paths::read_text(file);
    if (!text) {
        push("error", "could not read " + path_utf8);
        return;
    }
    if (text->size() > proto::kMaxScriptBytes) {
        push("error", path_utf8 + " exceeds the 1 MiB editor cap");
        return;
    }
    // Tab-limit eviction happens inside Tabs::add (pinned tabs never drop
    // out); the evicted editor leaves the parallel storage here.
    int evicted = -1;
    const int index = tabs_.add(file_name_utf8(file), path_utf8, *text, &evicted);
    if (index < 0) {
        push("warn", "tab limit reached");
        return;
    }
    if (evicted >= 0) {
        if (evicted < static_cast<int>(editors_.size())) {
            editors_.erase(editors_.begin() + evicted);
        }
        push("warn", "evicted the oldest unpinned tab to make room");
    }
    auto editor = std::make_unique<TextEditor>();
    apply_editor_palette(*editor, active_theme_);
    editor->SetText(*text);
    editors_.insert(editors_.begin() + index, std::move(editor));
    select_tab(index);
    remember_recent(path_utf8);
    touch_state();
    push("app", "opened " + path_utf8);
}

void App::remember_recent(const std::string& path) {
    recent_ = cae::recent::push(recent_, path);
    touch_state();
}

void App::cycle_tab(int step) {
    const int next = cae::nav::cycle_index(tabs_.active_index(), static_cast<int>(tabs_.count()), step);
    if (next >= 0) select_tab(next);
}

void App::save_console_output() {
    std::vector<std::pair<std::string, std::string>> lines;
    {
        std::lock_guard lock(console_mutex_);
        lines.reserve(console_.size());
        for (const auto& line : console_) lines.emplace_back(line.level, line.text);
    }
    if (lines.empty()) {
        push("warn", "console is empty; nothing to save");
        return;
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    const std::string name = cae::outfmt::snapshot_name(now.wYear, now.wMonth, now.wDay, now.wHour,
                                                        now.wMinute, now.wSecond);
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    if (!paths::write_text(paths::join(folder, wide(name)), cae::outfmt::format_lines(lines), error)) {
        push("error", "output save failed: " + error);
        return;
    }
    push("app", "output saved · workspace/" + name);
}

void App::queue_drop(std::wstring path) {
    if (!path.empty()) pending_drops_.push_back(std::move(path));
}

void App::save_script(bool save_as) {
    EditorTab* tab = active_tab();
    if (!tab) return;

    std::wstring target;
    if (!save_as && !tab->path.empty()) {
        target = wide(tab->path);
    } else {
        wchar_t file[MAX_PATH * 2] = {};
        if (!tab->path.empty()) {
            const std::wstring existing = wide(tab->path);
            wcsncpy_s(file, existing.c_str(), std::size(file) - 1);
        } else {
            const std::wstring name = wide(tab->name);
            wcsncpy_s(file, name.c_str(), std::size(file) - 1);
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
        target = file;
    }

    sync_active_tab();
    apply_format_on_save(tab);
    // Crash recovery (0.92.0): the snapshot lives under the name the tab had
    // while dirty, so the stale file is computed before update_tab_name
    // renames the tab, and removed once the save has actually won.
    const std::wstring recovery_path =
        paths::join(paths::temp_directory(), wide(fx::recovery_file_name(tab->name)));
    std::string error;
    if (!paths::write_text(target, tab->text, error)) {
        push("error", "save failed: " + error);
        return;
    }
    update_tab_name(*tab, target);
    tab->dirty = false;
    std::error_code recovery_ec;
    std::filesystem::remove(recovery_path, recovery_ec);
    touch_state();
    push("app", "saved " + tab->path);
}

// The backup reminder's remedy on demand: the same save Ctrl+S does, with a
// toast naming the written path. The 60 s gate keeps button mashing from
// stacking Save-As dialogs or rewrite storms; a cancelled dialog stamps
// nothing, so the next press opens the dialog again.
void App::backup_now() {
    EditorTab* tab = active_tab();
    if (!tab) return;
    const unsigned long long now = GetTickCount64();
    if (!fx::backup_can_run_again(backup_now_last_ms_, now)) {
        toast(fx::backup_now_cooling_text(), fx::ToastKind::Info);
        return;
    }
    save_script(false);
    // Only a confirmed write confirms the toast: still dirty (failed write)
    // or no path (dialog cancelled) reads as no backup.
    if (tab->dirty || tab->path.empty()) return;
    backup_now_last_ms_ = now;
    toast("backup saved \xc2\xb7 " + tab->path, fx::ToastKind::Success);
    push("app", "backup now: saved " + tab->path);
}

void App::mark_error_line(const std::string& error) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    size_t first = error.find(':');
    if (first == std::string::npos) return;
    size_t second = error.find(':', first + 1);
    if (second == std::string::npos) return;
    int line = 0;
    for (size_t i = first + 1; i < second; ++i) {
        if (error[i] < '0' || error[i] > '9') return;
        line = line * 10 + (error[i] - '0');
        if (line > 100000) return;
    }
    if (line <= 0) return;
    TextEditor::ErrorMarkers markers;
    markers[line] = error;
    editor_at(index).SetErrorMarkers(markers);
}

void App::execute() {
    sync_active_tab();
    const EditorTab* tab = active_tab();
    if (!connected_) {
        push("warn", "attach a target before running a script");
        return;
    }
    if (executing_) {
        push("warn", "a script is already running");
        return;
    }
    if (!tab || tab->text.empty()) {
        push("warn", "the editor is empty");
        return;
    }
    if (tab->text.size() > proto::kMaxScriptBytes) {
        push("error", "script exceeds the 1 MiB cap");
        return;
    }
    const int index = tabs_.active_index();
    TextEditor::ErrorMarkers empty;
    editor_at(index).SetErrorMarkers(empty);
    if (!write_frame(proto::encode(proto::MessageType::Execute, tab->text))) {
        push("error", "could not send the script");
        return;
    }
    // Static warnings run before the script leaves: they never block it, the
    // console names the line and the replacement.
    const LintResult lint = lint_luau(tab->text);
    for (const LintFinding& finding : lint.findings) {
        push("warn", "lint: " + lint_message(finding));
    }
    executing_ = true;
    set_result("running...", 0.0);
}

// ---------------------------------------------------------------------------
// Chrome

void App::draw_theme_panel() {
    if (!theme_panel_open_) {
        theme_panel_anim_ = 0.0f;
        return;
    }
    const Theme& theme = active_theme_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = 304.0f;
    // Entrance micro-animation: a 160 ms alpha ramp with a 6 px drop, snapped
    // to the end when reduce motion is on so the sheet never sits half-drawn.
    if (reduce_motion_) {
        theme_panel_anim_ = 1.0f;
    } else {
        theme_panel_anim_ += (1.0f - theme_panel_anim_) *
                             std::clamp(ImGui::GetIO().DeltaTime * 1000.0f / 160.0f, 0.0f, 1.0f);
        if (theme_panel_anim_ > 0.996f) theme_panel_anim_ = 1.0f;
    }
    const float drop = (1.0f - theme_panel_anim_) * 6.0f;
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - width - 14.0f,
                                   viewport->WorkPos.y + 66.0f + drop));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, viewport->WorkSize.y - 80.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, theme_panel_anim_);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, design::kRadiusLg);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    if (ImGui::Begin("##theme-panel", &theme_panel_open_,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_AlwaysAutoResize)) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) theme_panel_open_ = false;
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float avail = ImGui::GetContentRegionAvail().x;

        // Header: bold title and a small close button.
        {
            if (bold) ImGui::PushFont(bold, 0.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
            ImGui::TextUnformatted("themes");
            ImGui::PopStyleColor();
            if (bold) ImGui::PopFont();
            ImGui::SameLine(avail - 26.0f);
            if (ui_button(theme, "##theme-close", "x", 26.0f, 24.0f, 2, false, reduce_motion_)) {
                theme_panel_open_ = false;
            }
            ImGui::Dummy(ImVec2(avail, 2.0f));
        }

        // Skins: every theme as a small card with a live mini preview. The
        // panel stays open so the accent row below can be tried on the new skin.
        const auto& list = themes();
        const float gap = 8.0f;
        const float card_w = (avail - gap) * 0.5f;
        const float card_h = 46.0f;
        for (size_t i = 0; i < list.size(); ++i) {
            const Theme& item = list[i];
            if (i % 2 != 0) ImGui::SameLine(0.0f, gap);
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const bool selected = static_cast<int>(i) == theme_index_;
            ImGui::InvisibleButton("##skin", ImVec2(card_w, card_h));
            const bool hovered = ImGui::IsItemHovered();
            const float e = ui_hover(hovered, reduce_motion_);
            if (ImGui::IsItemClicked()) {
                theme_index_ = static_cast<int>(i);
                apply_current_theme();
                touch_state();
                toast("theme · " + item.name, fx::ToastKind::Success);
            }
            draw->AddRectFilled(pos, ImVec2(pos.x + card_w, pos.y + card_h),
                                selected ? with_alpha(theme.color(ThemeField::Accent), 0.12f)
                                         : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f + 0.45f * e),
                                9.0f);
            draw->AddRect(pos, ImVec2(pos.x + card_w, pos.y + card_h),
                          selected ? with_alpha(theme.color(ThemeField::Accent), 0.7f)
                                   : with_alpha(theme.color(ThemeField::Border), 0.9f),
                          9.0f, 0, selected ? 1.5f : 1.0f);
            const ImVec2 sp(pos.x + 7.0f, pos.y + 8.0f);
            draw->AddRectFilled(sp, ImVec2(sp.x + 28.0f, sp.y + 30.0f), item.color(ThemeField::Background), 5.0f);
            draw->AddRect(sp, ImVec2(sp.x + 28.0f, sp.y + 30.0f), with_alpha(item.color(ThemeField::Border), 0.9f), 5.0f, 0, 1.0f);
            draw->AddRectFilled(ImVec2(sp.x + 4.0f, sp.y + 5.0f), ImVec2(sp.x + 24.0f, sp.y + 8.0f), item.color(ThemeField::Accent), 1.5f);
            draw->AddRectFilled(ImVec2(sp.x + 4.0f, sp.y + 12.0f), ImVec2(sp.x + 20.0f, sp.y + 15.0f), item.color(ThemeField::Text), 1.5f);
            draw->AddRectFilled(ImVec2(sp.x + 4.0f, sp.y + 18.0f), ImVec2(sp.x + 16.0f, sp.y + 21.0f), item.color(ThemeField::TextDim), 1.5f);
            draw->AddRectFilled(ImVec2(sp.x + 4.0f, sp.y + 24.0f), ImVec2(sp.x + 22.0f, sp.y + 27.0f), item.color(ThemeField::TextFaint), 1.5f);
            draw->PushClipRect(ImVec2(pos.x + 40.0f, pos.y), ImVec2(pos.x + card_w - 4.0f, pos.y + card_h), true);
            draw->AddText(ImVec2(pos.x + 41.0f, pos.y + 6.0f), theme.color(ThemeField::Text), item.name.c_str());
            draw->AddText(ImVec2(pos.x + 41.0f, pos.y + 24.0f),
                          selected ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextFaint),
                          selected ? "active" : (item.dark ? "dark" : "light"));
            draw->PopClipRect();
            ImGui::PopID();
        }
        ImGui::Dummy(ImVec2(avail, 4.0f));

        // Accent presets: a fixed hue applied on top of the skin. "default"
        // puts the skin's own accent back; the RGB cycle rides over both.
        const Theme& base = theme_at(theme_index_);
        const auto& presets = accent_presets();
        const int swatches = static_cast<int>(presets.size()) + 1;
        const float cell = 26.0f;
        const float sgap = 7.0f;
        const int per_row = std::max(1, static_cast<int>((avail + sgap) / (cell + sgap)));
        for (int i = 0; i < swatches; ++i) {
            if (i % per_row != 0 && i > 0) ImGui::SameLine(0.0f, sgap);
            const bool is_default = i == 0;
            const AccentPreset* preset = is_default ? nullptr : &presets[static_cast<size_t>(i - 1)];
            const bool selected = is_default ? accent_preset_ < 0 : accent_preset_ == i - 1;
            const ImU32 ink = is_default ? base.color(ThemeField::Accent)
                                         : theme_with_hue(base, preset->hue).color(ThemeField::Accent);
            ImGui::PushID(i);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##accent", ImVec2(cell, cell))) {
                accent_preset_ = is_default ? -1 : i - 1;
                apply_current_theme();
                touch_state();
                toast(is_default ? "accent · theme default"
                                 : std::string("accent · ") + preset->name);
            }
            draw->AddRectFilled(pos, ImVec2(pos.x + cell, pos.y + cell), ink, 8.0f);
            draw->AddCircleFilled(ImVec2(pos.x + cell * 0.5f, pos.y + cell * 0.5f), 4.0f,
                                  theme.color(ThemeField::Background), 14);
            if (selected) {
                draw->AddRect(ImVec2(pos.x - 2.0f, pos.y - 2.0f),
                              ImVec2(pos.x + cell + 2.0f, pos.y + cell + 2.0f),
                              theme.color(ThemeField::Text), 10.0f, 0, 1.8f);
            }
            ImGui::PopID();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", is_default ? "theme default" : preset->name);
            }
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        if (rgb_cycle_) {
            ImGui::TextUnformatted("accent: rgb cycle");
        } else if (accent_preset_ >= 0) {
            ImGui::Text("accent: %s", presets[static_cast<size_t>(accent_preset_)].name);
        } else {
            ImGui::TextUnformatted("accent: theme default");
        }
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(avail, 2.0f));
        if (!simple_mode_ && ui_toggle_row(theme, "##panel-rgb", "rgb cycle",
                                           "move the accent through the whole window", &rgb_cycle_,
                                           reduce_motion_)) {
            apply_current_theme();
            touch_state();
            toast(rgb_cycle_ ? "rgb cycling on" : "rgb cycling off");
        }
        if (ui_toggle_row(theme, "##panel-motion", "reduce motion", "hold the rgb accent still and skip fades",
                          &reduce_motion_, reduce_motion_)) {
            apply_current_theme();
            touch_state();
            toast("settings saved", fx::ToastKind::Success);
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

// Degraded-core banner: a persistent full-width warning strip under the
// topbar while the attached core reports a non-empty init error in its
// diagnostics. The X button hides the current message for the session (never
// written to disk); a different message re-opens the strip. The strip eases
// in with a short opacity ramp unless reduce motion is set.
void App::draw_degraded_banner() {
    if (!fx::degraded_banner_visible(degraded_banner_)) {
        degraded_banner_born_ = 0;
        return;
    }
    const Theme& theme = active_theme_;
    if (degraded_banner_born_ == 0) degraded_banner_born_ = GetTickCount64();
    const float appear = fx::banner_appear(GetTickCount64(), degraded_banner_born_, reduce_motion_);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::SurfaceRaised, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::Warning));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 5));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * appear);
    if (ImGui::BeginChild("##degraded-banner", ImVec2(0, 30.0f * appear), true,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
        ImGui::TextUnformatted("warning");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::TextUnformatted(degraded_banner_.message.c_str());
        ImGui::PopStyleColor();
        // The dismiss X sits pinned to the right edge of the strip.
        ImGui::SameLine(ImGui::GetWindowWidth() - 46.0f);
        ImGui::PushID("degraded-banner-dismiss");
        if (ImGui::Button("x", ImVec2(30, 20))) fx::degraded_banner_dismiss(degraded_banner_);
        ImGui::PopID();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hide until the core reports a different problem");
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void App::draw_settings_modal() {
    if (settings_open_) {
        ImGui::OpenPopup("##settings-modal");
        settings_open_ = false;
    }
    const Theme& theme = active_theme_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(720.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(660.0f, viewport->WorkSize.y - 32.0f);
    const std::string subtitle = std::string("caesium ") + version() + " · changes save as you go";
    const ModalSpec spec{"##settings-modal", "Settings", subtitle.c_str(), width, height, nullptr, true};
    if (!begin_modal(theme, spec)) return;
    // The shortcuts sheet opens over the settings modal: close this popup
    // first so only one surface is in front.
    if (shortcuts_open_) {
        ImGui::CloseCurrentPopup();
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        end_modal(true);
        return;
    }
    const float avail = ImGui::GetContentRegionAvail().x;
    const float content_h = ImGui::GetContentRegionAvail().y;
    // Simple mode shows the basic options only; advanced mode shows every
    // panel, fine setting and debug tool.
    const bool advanced = !simple_mode_;
    ImGui::SetNextItemWidth(avail);
    ImGui::InputTextWithHint("##settings-search", "search settings", settings_search_, sizeof(settings_search_));
    draw_focus_ring(theme, ImGui::IsItemActive());
    const std::string settings_query = fx::palette_lower(settings_search_);
    const auto shown = [settings_query](std::initializer_list<const char*> keys) {
        return fx::settings_row_visible(settings_query, keys);
    };
    // Changing a setting here saves it (debounced) and pops the toast.
    const auto saved = [this] {
        touch_state();
        toast("settings saved", fx::ToastKind::Success);
    };
    ImGui::Dummy(ImVec2(avail, 6.0f));
    // Simple mode banner: says what this list is and offers the full list in
    // one click, so the short settings never feel like the only settings.
    if (simple_mode_) {
        const ImVec2 bp = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(bp, ImVec2(bp.x + avail, bp.y + 38.0f),
                          with_alpha(theme.color(ThemeField::Accent), 0.10f), 9.0f);
        dl->AddRect(bp, ImVec2(bp.x + avail, bp.y + 38.0f),
                    with_alpha(theme.color(ThemeField::Accent), 0.35f), 9.0f, 0, 1.0f);
        dl->AddText(ImVec2(bp.x + 12.0f, bp.y + 11.0f), theme.color(ThemeField::Text),
                    "simple mode · basic options only");
        const float bw = 96.0f;
        ImGui::SetCursorScreenPos(ImVec2(bp.x + avail - bw - 6.0f, bp.y + 5.0f));
        if (ui_button(theme, "##settings-go-advanced", "advanced", bw, 28.0f, 1, false, reduce_motion_)) {
            simple_mode_ = false;
            saved();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("show every panel and option");
        ImGui::SetCursorScreenPos(ImVec2(bp.x, bp.y + 46.0f));
    }
    const float scroll_h = std::max(120.0f, content_h - 29.0f - 6.0f - 42.0f - (simple_mode_ ? 46.0f : 0.0f));
    ImGui::BeginChild("##settings-scroll", ImVec2(avail, scroll_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    const float label_x = std::min(220.0f, row_w * 0.45f);

    // ---- appearance -------------------------------------------------------
    if (shown({"appearance", "theme", "motion", "simple", "accent"}) ||
        (advanced && shown({"opacity"}))) {
        ui_section(theme, "Appearance");
    }
    const auto& list = themes();
    if (shown({"theme", "appearance", "accent"})) {
        const float gap = 8.0f;
        const int cols = row_w < 460.0f ? 2 : 3;
        const float card_w = (row_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        const float card_h = 52.0f;
        for (size_t i = 0; i < list.size(); ++i) {
            const Theme& item = list[i];
            if (i % static_cast<size_t>(cols) != 0) ImGui::SameLine(0.0f, gap);
            ImGui::PushID(static_cast<int>(i));
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const bool selected = static_cast<int>(i) == theme_index_;
            ImGui::InvisibleButton("##theme-card", ImVec2(card_w, card_h));
            const bool hovered = ImGui::IsItemHovered();
            const float e = ui_hover(hovered, reduce_motion_);
            if (ImGui::IsItemClicked()) {
                theme_index_ = static_cast<int>(i);
                apply_current_theme();
                touch_state();
                toast("theme · " + item.name, fx::ToastKind::Success);
            }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pos, ImVec2(pos.x + card_w, pos.y + card_h),
                              selected ? with_alpha(theme.color(ThemeField::Accent), 0.12f)
                                       : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f + 0.45f * e),
                              9.0f);
            dl->AddRect(pos, ImVec2(pos.x + card_w, pos.y + card_h),
                        selected ? with_alpha(theme.color(ThemeField::Accent), 0.65f)
                                 : with_alpha(theme.color(ThemeField::Border), 0.9f),
                        9.0f, 0, selected ? 1.5f : 1.0f);
            const ImVec2 sp(pos.x + 8.0f, pos.y + 8.0f);
            dl->AddRectFilled(sp, ImVec2(sp.x + 34.0f, sp.y + 36.0f), item.color(ThemeField::Background), 6.0f);
            dl->AddRect(sp, ImVec2(sp.x + 34.0f, sp.y + 36.0f), with_alpha(item.color(ThemeField::Border), 0.9f), 6.0f, 0, 1.0f);
            dl->AddRectFilled(ImVec2(sp.x + 5.0f, sp.y + 6.0f), ImVec2(sp.x + 29.0f, sp.y + 9.0f), item.color(ThemeField::Accent), 1.5f);
            dl->AddRectFilled(ImVec2(sp.x + 5.0f, sp.y + 14.0f), ImVec2(sp.x + 24.0f, sp.y + 17.0f), item.color(ThemeField::Text), 1.5f);
            dl->AddRectFilled(ImVec2(sp.x + 5.0f, sp.y + 21.0f), ImVec2(sp.x + 19.0f, sp.y + 24.0f), item.color(ThemeField::TextDim), 1.5f);
            dl->AddRectFilled(ImVec2(sp.x + 5.0f, sp.y + 28.0f), ImVec2(sp.x + 27.0f, sp.y + 31.0f), item.color(ThemeField::TextFaint), 1.5f);
            dl->PushClipRect(ImVec2(pos.x + 48.0f, pos.y), ImVec2(pos.x + card_w - 6.0f, pos.y + card_h), true);
            dl->AddText(ImVec2(pos.x + 50.0f, pos.y + 11.0f), theme.color(ThemeField::Text), item.name.c_str());
            dl->AddText(ImVec2(pos.x + 50.0f, pos.y + 30.0f),
                        selected ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextFaint),
                        selected ? "active" : (item.dark ? "dark" : "light"));
            dl->PopClipRect();
            ImGui::PopID();
        }
        ImGui::Dummy(ImVec2(row_w, 2.0f));
    }
    if (shown({"accent", "theme", "appearance"})) {
        const Theme& base = theme_at(theme_index_);
        const auto& presets = accent_presets();
        const int swatches = static_cast<int>(presets.size()) + 1;
        const float cell = 28.0f;
        const float sgap = 7.0f;
        for (int i = 0; i < swatches; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, sgap);
            const bool is_default = i == 0;
            const AccentPreset* preset = is_default ? nullptr : &presets[static_cast<size_t>(i - 1)];
            const bool selected = is_default ? accent_preset_ < 0 : accent_preset_ == i - 1;
            const ImU32 ink = is_default ? base.color(ThemeField::Accent)
                                         : theme_with_hue(base, preset->hue).color(ThemeField::Accent);
            ImGui::PushID(i);
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##accent", ImVec2(cell, cell))) {
                accent_preset_ = is_default ? -1 : i - 1;
                apply_current_theme();
                touch_state();
                toast(is_default ? "accent · theme default" : std::string("accent · ") + preset->name);
            }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pos, ImVec2(pos.x + cell, pos.y + cell), ink, 8.0f);
            dl->AddCircleFilled(ImVec2(pos.x + cell * 0.5f, pos.y + cell * 0.5f), 4.5f,
                                theme.color(ThemeField::Background), 14);
            if (selected) {
                dl->AddRect(ImVec2(pos.x - 2.0f, pos.y - 2.0f),
                            ImVec2(pos.x + cell + 2.0f, pos.y + cell + 2.0f),
                            theme.color(ThemeField::Text), 10.0f, 0, 1.8f);
            }
            ImGui::PopID();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", is_default ? "theme default" : preset->name);
        }
        ImGui::Dummy(ImVec2(row_w, 4.0f));
    }
    if (shown({"reduce motion", "motion", "animation", "rgb"})) {
        if (ui_toggle_row(theme, "##set-reduce-motion", "reduce motion",
                          "hold the rgb accent still and skip fades", &reduce_motion_, reduce_motion_)) {
            apply_current_theme();
            saved();
        }
    }
    if (shown({"simple mode", "sidebar", "advanced", "layout"})) {
        if (ui_toggle_row(theme, "##set-simple", "simple mode",
                          "clean layout; advanced shows every panel and option", &simple_mode_,
                          reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"focus mode", "focus", "distraction", "chrome"})) {
        if (ui_toggle_row(theme, "##set-focus", "focus mode",
                          "Ctrl+Alt+F: hide the tools while you type", &focus_mode_, reduce_motion_)) {
            saved();
            log_action("app", focus_mode_ ? "focus mode on" : "focus mode off");
        }
    }
    if (shown({"word wrap", "wrap", "editor", "line"})) {
        if (ui_toggle_row(theme, "##set-wrap", "word wrap",
                          "Ctrl+Alt+W: wrap long lines in the editor", &word_wrap_, reduce_motion_)) {
            saved();
            log_action("app", word_wrap_ ? "word wrap on" : "word wrap off");
        }
    }
    if (advanced && shown({"minimap", "map", "editor", "preview"})) {
        if (ui_toggle_row(theme, "##set-minimap", "minimap",
                          "Ctrl+Alt+M: code preview on the right of the editor", &minimap_,
                          reduce_motion_)) {
            saved();
            log_action("app", minimap_ ? "minimap on" : "minimap off");
        }
    }
    if (advanced && shown({"window opacity", "opacity", "transparent", "fade", "window"})) {
        int opacity_pct = static_cast<int>(std::lround(window_opacity_ * 100.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::TextUnformatted("window opacity");
        ImGui::PopStyleColor();
        ImGui::SameLine(label_x);
        ImGui::SetNextItemWidth(std::max(120.0f, row_w - label_x));
        if (ImGui::SliderInt("##win-opacity", &opacity_pct, 55, 100, "%d%%")) {
            window_opacity_ = static_cast<float>(opacity_pct) / 100.0f;
            saved();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fade the whole window; 100%% is the normal opaque window");
    }
    if (advanced && shown({"overlay opacity", "opacity", "alpha", "menu", "overlay"})) {
        int overlay_pct = fx::overlay_opacity_percent(overlay_opacity_);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::TextUnformatted("overlay opacity");
        ImGui::PopStyleColor();
        ImGui::SameLine(label_x);
        ImGui::SetNextItemWidth(std::max(120.0f, row_w - label_x));
        if (ImGui::SliderInt("##overlay-opacity", &overlay_pct, 50, 100, "%d%%")) {
            overlay_opacity_ = fx::overlay_opacity_from_percent(overlay_pct);
            saved();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Alpha of the whole menu overlay; 100%% is fully opaque");
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- editor -----------------------------------------------------------
    if (advanced ? shown({"editor", "font", "size", "format", "autosave", "attach", "execute"})
                 : shown({"editor", "font", "size", "wrap"})) {
        ui_section(theme, "Editor");
    }
    if (shown({"font", "size", "editor"})) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::TextUnformatted("font size");
        ImGui::PopStyleColor();
        if (row_w >= 480.0f) {
            ImGui::SameLine(label_x);
        } else {
            ImGui::Dummy(ImVec2(row_w, 0.0f));
        }
        if (ui_button(theme, "##font-minus", "font -", 64.0f, 28.0f, 0, false, reduce_motion_)) zoom_font(-1);
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%d", font_size_);
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##font-plus", "font +", 64.0f, 28.0f, 0, false, reduce_motion_)) zoom_font(1);
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##font-reset", "reset", 58.0f, 28.0f, 2, false, reduce_motion_)) reset_font();
        ImGui::Dummy(ImVec2(row_w, 2.0f));
    }
    if (advanced && shown({"format on save", "format", "save"})) {
        if (ui_toggle_row(theme, "##set-format-save", "format on save",
                          "format the tab before save and autosave", &format_on_save_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"autosave", "save"})) {
        if (ui_toggle_row(theme, "##set-autosave", "autosave",
                          "save tabs that have a file path", &autosave_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"auto save", "autosave", "save"})) {
        if (ui_toggle_row(theme, "##set-auto-save", "auto save",
                          "save the active tab on its own once the edit is old enough",
                          &auto_save_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"auto-attach", "attach"})) {
        if (ui_toggle_row(theme, "##set-auto-attach", "auto-attach",
                          "attach on its own when Roblox loads a place", &auto_attach_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"auto-execute", "autoexec", "execute"})) {
        if (ui_toggle_row(theme, "##set-autoexec", "auto-execute",
                          "run autoexec scripts when a session attaches", &autoexec_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"signature help", "signature", "arguments", "editor"})) {
        if (ui_toggle_row(theme, "##set-signature-help", "signature help",
                          "show the call signature while you type arguments", &signature_help_,
                          reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"inlay hints", "inlay", "hints", "types", "editor"})) {
        if (ui_toggle_row(theme, "##set-inlay-hints", "inlay hints",
                          "show the inferred type after local declarations", &inlay_hints_,
                          reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"indent guides", "indent", "guides", "editor"})) {
        if (ui_toggle_row(theme, "##set-indent-guides", "indent guides",
                          "show faint lines in the leading whitespace", &indent_guides_,
                          reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"occurrence highlight", "occurrence", "highlight", "editor"})) {
        if (ui_toggle_row(theme, "##set-occurrence-highlight", "occurrence highlight",
                          "highlight every use of the symbol under the cursor",
                          &occurrence_highlight_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"streamer mode", "streamer", "privacy", "paths", "window"})) {
        if (ui_toggle_row(theme, "##set-streamer-mode", "streamer mode",
                          "hide your user name and file paths in the window", &streamer_mode_,
                          reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"always on top", "top", "window"})) {
        if (ui_toggle_row(theme, "##set-always-on-top", "always on top",
                          "keep the window above other windows", &always_on_top_,
                          reduce_motion_)) {
            apply_always_on_top();
            saved();
        }
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- output -----------------------------------------------------------
    if (advanced ? shown({"output", "console", "follow", "print", "warn", "error", "filter"})
                 : shown({"output", "console", "follow"})) {
        ui_section(theme, "Output");
    }
    if (shown({"follow", "output"})) {
        if (ui_toggle_row(theme, "##set-follow", "follow", "keep the newest output line in view",
                          &follow_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"print", "output"})) {
        if (ui_toggle_row(theme, "##set-print", "print", "show print lines in the output",
                          &filter_print_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"warn", "output"})) {
        if (ui_toggle_row(theme, "##set-warn", "warn", "show warnings in the output",
                          &filter_warn_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"error", "output"})) {
        if (ui_toggle_row(theme, "##set-error", "error", "show errors in the output",
                          &filter_error_, reduce_motion_)) {
            saved();
        }
    }
    if (advanced && shown({"app", "output"})) {
        if (ui_toggle_row(theme, "##set-app", "app", "show workspace messages in the output",
                          &filter_app_, reduce_motion_)) {
            saved();
        }
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- repo agent -------------------------------------------------------
    if (advanced && shown({"repo agent", "agent", "memory", "checks"})) {
        ui_section(theme, "Repo agent");
        const ImVec2 ap = ImGui::GetCursorScreenPos();
        ImDrawList* adl = ImGui::GetWindowDrawList();
        adl->AddRectFilled(ap, ImVec2(ap.x + row_w, ap.y + 34.0f),
                           with_alpha(theme.color(ThemeField::SurfaceRaised), 0.8f), 8.0f);
        adl->AddRect(ap, ImVec2(ap.x + row_w, ap.y + 34.0f),
                     with_alpha(theme.color(ThemeField::Border), 0.9f), 8.0f, 0, 1.0f);
        adl->AddCircle(ImVec2(ap.x + 15.0f, ap.y + 17.0f), 5.5f, theme.color(ThemeField::Accent),
                       16, 1.4f);
        adl->AddCircleFilled(ImVec2(ap.x + 15.0f, ap.y + 17.0f), 2.0f,
                             theme.color(ThemeField::Accent), 10);
        const std::string line = ellipsize_text(
            agent_line_.empty() ? std::string("agent: no repo checkout") : agent_line_,
            std::max(80.0f, row_w - 130.0f), false);
        adl->AddText(ImVec2(ap.x + 28.0f, ap.y + 9.0f), theme.color(ThemeField::Text), line.c_str());
        ImGui::SetCursorScreenPos(ImVec2(ap.x + row_w - 92.0f, ap.y + 4.0f));
        if (ui_button(theme, "##set-agent-open", "open agent", 86.0f, 26.0f, 4, false,
                      reduce_motion_)) {
            open_agent();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetCursorScreenPos(ImVec2(ap.x, ap.y + 38.0f));
        ImGui::Dummy(ImVec2(row_w, 2.0f));
        ImGui::Dummy(ImVec2(row_w, 6.0f));
    }

    // ---- session ----------------------------------------------------------
    if (shown({"session", "attach", "disconnect", "sandbox", "wait", "game"})) {
        ui_section(theme, "Session");
        float row_x = 0.0f;
        auto place = [&](float w) {
            if (row_x > 0.0f && row_x + 6.0f + w <= row_w) {
                ImGui::SameLine(0.0f, 6.0f);
                row_x += 6.0f + w;
            } else {
                row_x = w;
            }
        };
        if (connected_.load()) {
            if (shown({"disconnect", "attach"})) {
                place(110.0f);
                if (ui_button(theme, "##set-disconnect", "disconnect", 110.0f, 30.0f, 3, false, reduce_motion_)) {
                    disconnect();
                }
            }
        } else {
            if (shown({"attach", "roblox", "connect"})) {
                place(116.0f);
                if (ui_button(theme, "##set-attach", "attach Roblox", 116.0f, 30.0f, 1, false, reduce_motion_)) {
                    attach_roblox();
                }
            }
            if (shown({"sandbox", "attach"})) {
                place(92.0f);
                if (ui_button(theme, "##set-sandbox", "sandbox", 92.0f, 30.0f, 0, false, reduce_motion_)) {
                    attach_sandbox();
                }
            }
            if (shown({"wait", "game", "load"})) {
                place(136.0f);
                if (ui_button(theme, "##set-wait", "wait game (60 s)", 136.0f, 30.0f, 0, false, reduce_motion_)) {
                    wait_started_ = GetTickCount64();
                    attach_status_.clear();
                    push("app", "waiting for the game to load (60 s)");
                }
            }
        }
        ImGui::Dummy(ImVec2(row_w, 2.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        if (connected_.load()) {
            ImGui::TextUnformatted("attached");
        } else if (pending_core_pid_ != 0) {
            ImGui::Text("injected into pid %u · waiting for the core pipe", pending_core_pid_);
        } else {
            ImGui::TextWrapped("not attached · sandbox runs locally, attach uses the game");
        }
        if (!attach_status_.empty()) ImGui::TextWrapped("%s", attach_status_.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- tools ------------------------------------------------------------
    if (shown({"tools", "hub", "updates", "shortcuts"}) ||
        (advanced && shown({"environment", "presets", "history", "stats", "export", "import"}))) {
        ui_section(theme, "Tools");
        float row_x = 0.0f;
        auto place = [&](float w) {
            if (row_x > 0.0f && row_x + 6.0f + w <= row_w) {
                ImGui::SameLine(0.0f, 6.0f);
                row_x += 6.0f + w;
            } else {
                row_x = w;
            }
        };
        auto tool = [&](const char* id, const char* label, float w, int style = 0) -> bool {
            place(w);
            return ui_button(theme, id, label, w, 30.0f, style, false, reduce_motion_);
        };
        if (shown({"script hub", "hub", "scripts"}) && tool("##tool-hub", "Script Hub", 96.0f)) open_hub();
        if (advanced && shown({"environment", "globals", "tools"}) && tool("##tool-env", "Environment", 104.0f)) env_open_ = true;
        if (advanced && shown({"diagnostics", "core", "engine", "uptime", "pipe"}) && tool("##tool-diag", "Diagnostics", 100.0f)) diag_open_ = true;
        if (advanced && shown({"activity", "log", "events"}) && tool("##tool-log", "Activity", 84.0f)) log_open_ = true;
        if (advanced && shown({"presets", "snapshot"}) && tool("##tool-presets", "Presets", 80.0f)) open_presets();
        if (advanced && shown({"history", "edits"}) && tool("##tool-history", "History", 80.0f)) open_history();
        if (advanced && shown({"stats", "statistics"}) && tool("##tool-stats", "Stats", 70.0f)) open_stats();
        if (shown({"updates", "version"}) && tool("##tool-updates", "Updates", 84.0f)) {
            updates_open_ = true;
            ImGui::CloseCurrentPopup();
        }
        if (shown({"shortcuts", "keys"}) && tool("##tool-shortcuts", "Shortcuts", 92.0f)) {
            shortcuts_open_ = true;
            ImGui::CloseCurrentPopup();
        }
        if (advanced && shown({"export settings", "export"}) && tool("##tool-export", "export settings", 124.0f)) export_settings();
        if (advanced && shown({"import settings", "import"}) && tool("##tool-import", "import settings", 124.0f)) import_settings();
        if (advanced && shown({"copy settings", "clipboard", "export"}) && tool("##tool-copy", "copy settings", 116.0f)) copy_settings_clipboard();
        if (advanced && shown({"paste settings", "clipboard", "import"}) && tool("##tool-paste", "paste settings", 116.0f)) paste_settings_clipboard();
        if (advanced && ImGui::IsItemHovered()) ImGui::SetTooltip("Validate and apply the JSON a copy put on the clipboard");
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- info -------------------------------------------------------------
    if (shown({"info", "version"}) || (advanced && shown({"shortcut", "keys"}))) {
        ui_section(theme, "Info");
        if (shown({"version", "info"})) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
            ImGui::Text("version %s · dark mode by default", version());
            ImGui::PopStyleColor();
        }
        static const char* const kShortcuts[][2] = {
            {"F5", "run the active tab"}, {"Ctrl+S", "save"}, {"Ctrl+N", "new tab"},
            {"Ctrl+W", "close tab"}, {"Ctrl+Shift+T", "reopen closed tab"}, {"Ctrl+Alt+O", "reopen closed file"}, {"Ctrl+Shift+D", "duplicate tab"}, {"Ctrl+P", "command palette"}, {"Ctrl+K", "command palette: commands, themes, tabs"}, {"Ctrl+F", "find"},
            {"Ctrl+G", "go to line"}, {"Ctrl+Shift+F", "find in all tabs or workspace files"}, {"Ctrl+Shift+H", "replace in all tabs"},
            {"Ctrl+Shift+S", "attach sandbox"}, {"Ctrl+Alt+R", "attach Roblox"},
            {"Ctrl+T", "cycle accent preset"}, {"Ctrl+Alt+T", "cycle theme"}, {"Ctrl+Shift+R", "toggle rgb cycling"},
            {"Ctrl+Alt+F", "toggle focus mode"}, {"Ctrl+Alt+W", "toggle word wrap"},
            {"Ctrl+=", "zoom in"}, {"Ctrl+-", "zoom out"},
            {"F1", "all keyboard shortcuts"}, {"Ctrl+H", "replace"}, {"F8", "next problem (Shift+F8 previous)"}, {"Ctrl+Shift+M", "problems view"},
            {"F12", "go to declaration (Ctrl+Click works too)"}, {"Shift+F12", "find references"}, {"Ctrl+F12", "rename symbol"},
            {"Ctrl+D", "duplicate line"}, {"Ctrl+/", "toggle comment"},
        };
        for (const auto& row : kShortcuts) {
            if (!advanced || !shown({"shortcut", "keys", "info"})) continue;
            const ImVec2 rp = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddText(rp, theme.color(ThemeField::TextDim), row[0]);
            const std::string desc = ellipsize_text(row[1], std::max(60.0f, row_w - 150.0f), false);
            dl->AddText(ImVec2(rp.x + 140.0f, rp.y), theme.color(ThemeField::Text), desc.c_str());
            ImGui::Dummy(ImVec2(row_w, 22.0f));
        }
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · every change saves right away");
    end_modal(true);
}

// ---------------------------------------------------------------------------
// Sidebar

void App::draw_workspace() {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(active_theme_, ThemeField::Background));
    ImGui::BeginChild("##editor-console", ImVec2(0, 0), false);
    draw_editor();
    draw_console();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// Muted one-time backup reminder: while the active buffer has been dirty for
// at least kBackupRemindMinutes with no durable snapshot of its current text
// — not saved, not autosaved, nothing in the edit-history store covering it —
// a quiet strip points at Ctrl+S. Dismissal holds for the rest of the session
// and is never persisted, so a fresh run may ask again.
void App::draw_backup_remind() {
    const Theme& theme = active_theme_;
    EditorTab* tab = active_tab();
    if (!tab || !tab->dirty) {
        backup_remind_active_ = false;
        return;
    }
    // A snapshot exists only when autosave has already copied this exact text
    // to disk; a manual save clears dirty and takes the early out above.
    const bool has_snapshot =
        !tab->path.empty() && autosave_enabled_ && autosave_snapshot_ == tab->text;
    const double dirty_min = fx::dirty_minutes(GetTickCount64(), tab->dirty_since_ms);
    if (!fx::should_remind(has_snapshot, dirty_min, backup_remind_dismissed_)) {
        backup_remind_active_ = false;
        return;
    }
    if (!backup_remind_active_) {
        backup_remind_active_ = true;
        push("warn", "backup reminder: edits unsaved for over 20 minutes");
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    if (ImGui::BeginChild("##backup-remind", ImVec2(0, 26), false,
                          ImGuiWindowFlags_NoScrollbar)) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        ImGui::SetCursorPosY(6);
        ImGui::TextUnformatted(fx::backup_remind_text());
        ImGui::PopStyleColor();
        ImGui::SameLine(ImGui::GetWindowWidth() - 92.0f);
        if (ImGui::SmallButton("dismiss")) {
            backup_remind_dismissed_ = true;
            backup_remind_active_ = false;
            push("app", "backup reminder dismissed for this session");
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

// The confirm strip behind the window X: asks when any buffer is dirty and
// the five-minute grace from the last confirmation has elapsed (or no
// confirmation yet this session).
bool App::should_confirm_close() {
    int dirty = 0;
    for (const EditorTab& tab : tabs_.items()) {
        if (tab.dirty) ++dirty;
    }
    return fx::should_confirm_close(dirty, GetTickCount64(), close_confirm_seen_ms_);
}

// The window X route: raise the strip and stamp the grace window from now,
// so a quick double-close (confirm, then click again) still closes.
void App::show_close_confirm() {
    close_confirm_active_ = true;
    close_confirm_seen_ms_ = GetTickCount64();
}

// The confirm strip behind the window X: counts dirty buffers straight off
// the tab model so the wording matches what would actually be lost.
void App::draw_close_confirm() {
    if (!close_confirm_active_) return;
    int dirty = 0;
    for (const EditorTab& tab : tabs_.items()) {
        if (tab.dirty) ++dirty;
    }
    if (dirty == 0) {
        close_confirm_active_ = false;
        return;
    }
    const Theme& theme = active_theme_;
    // The session line (0.91.0): "2 of 5 tabs have unsaved edits" under the
    // prompt, muted, only when it adds something the count line cannot say.
    const std::string summary =
        fx::close_guard_session_summary(static_cast<size_t>(dirty), tabs_.count());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    if (ImGui::BeginChild("##close-confirm", ImVec2(0, summary.empty() ? 26.0f : 44.0f),
                          false, ImGuiWindowFlags_NoScrollbar)) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        ImGui::SetCursorPosY(6);
        ImGui::TextUnformatted(fx::close_confirm_text(dirty).c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(ImGui::GetWindowWidth() - 176.0f);
        if (ImGui::SmallButton("stay")) {
            close_confirm_active_ = false;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("leave anyway")) {
            close_confirm_active_ = false;
            push("app", "closing with unsaved edits");
            quit_ = true;
        }
        if (!summary.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            ImGui::SetCursorPosY(26);
            ImGui::TextUnformatted(summary.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

namespace {
size_t editor_text_hash(const std::string& text) {
    size_t hash = static_cast<size_t>(1469598103934665603ull);
    for (unsigned char c : text) {
        hash ^= c;
        hash *= static_cast<size_t>(1099511628211ull);
    }
    return hash;
}
} // namespace

std::vector<sticky::Header> App::sticky_rows_for() const {
    std::vector<sticky::Header> rows;
    if (sticky_headers_.empty()) return rows;
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    float scroll_y = 0.0f;
    if (ctx) {
        for (ImGuiWindow* win : ctx->Windows) {
            if (win && win->ParentWindow == parent && win->Name && std::strstr(win->Name, "/##text_")) {
                scroll_y = win->Scroll.y;
                break;
            }
        }
    }
    const float row_h = ImGui::GetTextLineHeightWithSpacing();
    if (row_h <= 0.0f) return rows;
    const int first_visible = static_cast<int>(std::ceil(std::max(0.0f, scroll_y) / row_h));
    for (const sticky::Header& h : sticky_headers_) {
        if (!h.text.empty() && h.line > 0 && h.line - 1 < first_visible) rows.push_back(h);
    }
    if (rows.size() > 3) {
        std::vector<sticky::Header> kept;
        kept.push_back(rows.front());
        kept.push_back(rows[rows.size() - 2]);
        kept.push_back(rows.back());
        rows.swap(kept);
    }
    return rows;
}

void App::draw_editor() {
    const Theme& theme = active_theme_;
    sync_active_tab();
    maybe_autosave();
    maybe_auto_save();
    maybe_recovery_snapshots();
    draw_backup_remind();
    draw_close_confirm();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Background));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
    const float height =
        std::max(120.0f, ImGui::GetContentRegionAvail().y - console_height_ - 8.0f);
    ImGui::BeginChild("##editor", ImVec2(0, height), false);
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        apply_bookmark_markers(index);
        const std::string before_text = editor.GetText();
        const size_t before_offset =
            offset_for_coordinates(before_text, editor.GetCursorPosition());
        // 0.113.0: lint the active tab when its text changes so the underlines,
        // the status count and the problems view stay fresh while typing.
        const size_t text_hash = editor_text_hash(before_text);
        if (index != problems_hash_tab_ || text_hash != problems_active_hash_) {
            problems_hash_tab_ = index;
            problems_active_hash_ = text_hash;
            problems_sig_ = 0;
        }
        if (problems_sig_ == 0) rebuild_problems();
        // 0.116.0: keep the sticky header chain current; drawn after the
        // editor so it overlaps the top lines when the cursor is deep in a block.
        sticky_headers_ = sticky::headers_above(before_text, before_offset);
        // Welcome panel: a fresh scratch tab shows the brand, a short line and
        // four quick actions instead of an empty grid. The editor child gets a
        // clear background so the panel on the parent draw list shows through.
        const EditorTab* welcome_tab = tabs_.active();
        const bool show_welcome =
            welcome_tab && design::welcome_visible(true, !welcome_tab->path.empty(),
                                                   !normalize_text(before_text).empty(), welcome_tab->dirty);
        // Breadcrumbs: the block headers that hold the cursor, clickable to
        // jump back to the opener line. Drawn above the editor; the sticky
        // header below shifts down by the bar height.
        breadcrumbs_ = breadcrumb::path(before_text, before_offset);
        float crumb_h = 0.0f;
        if (!breadcrumbs_.empty()) {
            crumb_h = 24.0f;
            int jump_crumb = -1;
            const float max_x = ImGui::GetWindowWidth() - 16.0f;
            float cx = 10.0f;
            for (size_t c = 0; c < breadcrumbs_.size(); ++c) {
                const std::string label = ellipsize_text(breadcrumbs_[c].text, 190.0f, true);
                const float bw = ImGui::CalcTextSize(label.c_str()).x + 14.0f;
                const float sep_w = c > 0 ? ImGui::CalcTextSize(">").x + 8.0f : 0.0f;
                if (cx + sep_w + bw > max_x) break;
                if (c > 0) {
                    ImGui::SetCursorPos(ImVec2(cx + 4.0f, 5.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
                    ImGui::TextUnformatted(">");
                    ImGui::PopStyleColor();
                    cx += sep_w;
                }
                ImGui::SetCursorPos(ImVec2(cx, 2.0f));
                ImGui::PushID(static_cast<int>(c));
                if (ui_button(theme, "##crumb", label.c_str(), bw, 22.0f, 2, false, reduce_motion_)) {
                    jump_crumb = static_cast<int>(c);
                }
                ImGui::PopID();
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("line %d", breadcrumbs_[c].line);
                cx += bw;
            }
            if (jump_crumb >= 0) {
                const int target = std::clamp(breadcrumbs_[static_cast<size_t>(jump_crumb)].line - 1, 0,
                                              std::max(0, editor.GetTotalLines() - 1));
                editor.SetCursorPosition(TextEditor::Coordinates(target, 0));
                ImGui::SetWindowFocus("##text");
            }
            ImGui::SetCursorPos(ImVec2(0.0f, crumb_h));
        }
        if (show_welcome) ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (mono) ImGui::PushFont(mono, static_cast<float>(font_size_) * scale);
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float map_w = 68.0f * scale;
        const bool show_map = minimap_ && !simple_mode_ && !show_welcome && avail_w > 460.0f * scale;
        const float line_h = ImGui::GetTextLineHeightWithSpacing();
        const float editor_w = show_map ? std::max(160.0f, avail_w - map_w - 6.0f) : 0.0f;
        // 0.116.0: full sticky scroll. Headers that scrolled out of the view
        // stack in a band above the editor, so no code is covered.
        std::vector<sticky::Header> sticky_rows;
        float sticky_h = 0.0f;
        if (!show_welcome) {
            sticky_rows = sticky_rows_for();
            if (!sticky_rows.empty()) {
                sticky_h = static_cast<float>(sticky_rows.size()) * line_h + 2.0f;
                ImGui::SetCursorPos(ImVec2(0.0f, crumb_h + sticky_h));
            }
        }
        editor.Render("##text", ImVec2(editor_w, 0.0f));
        if (show_map) {
            ImGui::SameLine(0.0f, 6.0f);
            draw_minimap(editor, before_text, map_w, line_h);
        }
        if (!show_welcome && ImGui::GetIO().KeyCtrl &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            size_t click_offset = 0;
            if (editor_offset_at_mouse(editor, before_text, click_offset) &&
                !open_require_at(click_offset)) {
                goto_declaration_at(click_offset);
            }
        }
        if (!show_welcome) draw_editor_diags(editor, before_text);
        if (!show_welcome) draw_signature_help(editor, before_text);
        if (mono) ImGui::PopFont();
        if (show_welcome) ImGui::PopStyleColor();
        // Focus mode reads this: the editor child owning keyboard focus is the
        // "typing in the main editor" state that hides the chrome.
        editor_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
            apply_typing_helpers(editor, before_text, before_offset);
        }
        // 0.116.0: full sticky scroll. The band above the editor shows the
        // enclosing block headers that scrolled out of view, outermost first;
        // click a row to jump to its opener line.
        if (!sticky_rows.empty()) {
            if (mono) ImGui::PushFont(mono, static_cast<float>(font_size_) * scale);
            const float row_h = line_h;
            const float pad_x = 12.0f;
            const float top = crumb_h + 1.0f;
            const float width = std::max(120.0f, ImGui::GetWindowWidth() - pad_x * 2.0f -
                                                   (show_map ? map_w + 6.0f : 0.0f));
            const ImVec2 org = ImGui::GetWindowPos();
            const ImVec2 p0(org.x + pad_x, org.y + top);
            const ImVec2 p1(org.x + pad_x + width, org.y + top + row_h * static_cast<float>(sticky_rows.size()));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, p1, with_alpha(active_theme_.color(ThemeField::Surface), 0.97f), 4.0f);
            dl->AddRect(p0, p1, with_alpha(active_theme_.color(ThemeField::Border), 0.85f), 4.0f, 0, 1.0f);
            dl->AddRectFilled(ImVec2(p0.x, p0.y + 4.0f), ImVec2(p0.x + 2.5f, p1.y - 4.0f),
                              active_theme_.color(ThemeField::Accent), 1.2f);
            int jump_line = 0;
            for (size_t r = 0; r < sticky_rows.size(); ++r) {
                const ImVec2 rp(p0.x, p0.y + row_h * static_cast<float>(r));
                ImGui::PushID(static_cast<int>(r));
                ImGui::SetCursorScreenPos(rp);
                ImGui::InvisibleButton("##stickyrow", ImVec2(width, row_h));
                const bool hovered = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked()) jump_line = sticky_rows[r].line;
                if (hovered) {
                    dl->AddRectFilled(rp, ImVec2(rp.x + width, rp.y + row_h),
                                      with_alpha(active_theme_.color(ThemeField::SurfaceRaised), 0.55f), 3.0f);
                    ImGui::SetTooltip("jump to line %d", sticky_rows[r].line);
                }
                const std::string label = std::to_string(sticky_rows[r].line) + " " + sticky_rows[r].text;
                dl->PushClipRect(ImVec2(rp.x + 8.0f, rp.y), ImVec2(rp.x + width - 8.0f, rp.y + row_h), true);
                dl->AddText(ImVec2(rp.x + 10.0f, rp.y + 1.0f),
                            r + 1 == sticky_rows.size() ? active_theme_.color(ThemeField::TextDim)
                                                        : active_theme_.color(ThemeField::TextFaint),
                            label.c_str());
                dl->PopClipRect();
                ImGui::PopID();
            }
            if (jump_line > 0) {
                const int target = std::clamp(jump_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
                editor.SetCursorPosition(TextEditor::Coordinates(target, 0));
                ImGui::SetWindowFocus("##text");
            }
            ImGui::SetCursorPos(ImVec2(0, 0));
            if (mono) ImGui::PopFont();
        }
        if (show_welcome) {
            // A transparent child window created after the editor child paints
            // over the editor and receives the clicks for its buttons.
            ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            const bool welcome_open = ImGui::BeginChild("##welcome", ImVec2(ImGui::GetWindowWidth(), ImGui::GetWindowHeight()), false,
                                  ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);
            if (welcome_open) {
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const ImVec2 org = ImGui::GetWindowPos();
                    const float ww = ImGui::GetWindowWidth();
                    const float wh = ImGui::GetWindowHeight();
                    const float cx = org.x + ww * 0.5f;
                    const float top = org.y + std::max(24.0f, wh * 0.5f - 150.0f);
                    // Quick actions: measured first so the card wraps them.
                    struct WelcomeAction { const char* id; const char* label; float w; int style; };
                    const WelcomeAction actions[] = {
                        {"##welcome-new", "new script", 104.0f, 1},
                        {"##welcome-open", "open file", 100.0f, 0},
                        {"##welcome-hub", "script hub", 100.0f, 0},
                        {"##welcome-sandbox", "start sandbox", 124.0f, 0},
                    };
                    const float gap = 8.0f;
                    const float total = 104.0f + 100.0f + 100.0f + 124.0f + gap * 3.0f;
                    const bool narrow = ww < total + 32.0f;
                    const float size = 52.0f;
                    const float by = top + size + 96.0f + (narrow ? 40.0f : 0.0f);
                    // Faint dot grid over the empty editor, then a soft card so
                    // the welcome reads as one composed panel.
                    const ImU32 dot_ink = with_alpha(theme.color(ThemeField::Text), 0.05f);
                    for (float gy = org.y + 14.0f; gy < org.y + wh - 10.0f; gy += 26.0f) {
                        for (float gx = org.x + 14.0f; gx < org.x + ww - 10.0f; gx += 26.0f) {
                            dl->AddCircleFilled(ImVec2(gx, gy), 1.1f, dot_ink, 6);
                        }
                    }
                    const float card_w = std::min(560.0f, ww - 32.0f);
                    const int recent_count = std::min<int>(3, static_cast<int>(recent_.size()));
                    const bool has_recent = recent_count > 0;
                    const ImVec2 card_lo(cx - card_w * 0.5f, top - 26.0f);
                    const ImVec2 card_hi(cx + card_w * 0.5f, by + (has_recent ? 112.0f : 82.0f));
                    dl->AddRectFilled(card_lo, card_hi, with_alpha(theme.color(ThemeField::Surface), 0.62f), 18.0f);
                    dl->AddRect(card_lo, card_hi, with_alpha(theme.color(ThemeField::Border), 0.9f), 18.0f, 0, 1.0f);
                    dl->AddLine(ImVec2(card_lo.x + 28.0f, card_lo.y + 1.5f), ImVec2(card_hi.x - 28.0f, card_lo.y + 1.5f),
                                with_alpha(theme.color(ThemeField::Text), 0.08f), 1.0f);
                    // Brand mark: soft accent glow, dark tile, open ring, amber core.
                    const ImVec2 mc(cx, top + size * 0.5f);
                    dl->AddCircleFilled(mc, 76.0f, with_alpha(theme.color(ThemeField::Accent), 0.045f), 48);
                    dl->AddCircleFilled(mc, 48.0f, with_alpha(theme.color(ThemeField::Accent), 0.075f), 40);
                    dl->AddRectFilled(ImVec2(mc.x - size * 0.5f, mc.y - size * 0.5f),
                                      ImVec2(mc.x + size * 0.5f, mc.y + size * 0.5f),
                                      theme.color(ThemeField::SurfaceRaised), size * 0.28f);
                    dl->AddRect(ImVec2(mc.x - size * 0.5f, mc.y - size * 0.5f),
                                ImVec2(mc.x + size * 0.5f, mc.y + size * 0.5f),
                                with_alpha(theme.color(ThemeField::Accent), 0.55f), size * 0.28f, 0, 1.6f);
                    dl->AddLine(ImVec2(mc.x - size * 0.5f + 12.0f, mc.y - size * 0.5f + 1.5f),
                                ImVec2(mc.x + size * 0.5f - 12.0f, mc.y - size * 0.5f + 1.5f),
                                with_alpha(theme.color(ThemeField::Text), 0.14f), 1.0f);
                    dl->PathArcTo(mc, size * 0.24f, 0.62f, 5.66f, 20);
                    dl->PathStroke(theme.color(ThemeField::Accent), 0, std::max(2.0f, size * 0.085f));
                    dl->AddCircleFilled(mc, size * 0.075f, theme.color(ThemeField::Warning), 12);
                    // Title and tagline.
                    const char* title = "Caesium";
                    if (display) {
                        const float tw = display->CalcTextSizeA(30.0f * scale, 1e9f, 0.0f, title).x;
                        dl->AddText(display, 30.0f * scale, ImVec2(cx - tw * 0.5f, top + size + 14.0f),
                                    theme.color(ThemeField::Text), title);
                    } else {
                        const float tw = ImGui::CalcTextSize(title).x;
                        dl->AddText(ImVec2(cx - tw * 0.5f, top + size + 14.0f), theme.color(ThemeField::Text), title);
                    }
                    const char* tagline = "a fast Luau workspace for Roblox scripts";
                    const float gw = ImGui::CalcTextSize(tagline).x;
                    dl->AddText(ImVec2(cx - gw * 0.5f, top + size + 58.0f), theme.color(ThemeField::TextDim), tagline);
                    dl->AddRectFilled(ImVec2(cx - 14.0f, top + size + 82.0f), ImVec2(cx + 14.0f, top + size + 84.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.65f), 1.0f);
                    // Quick actions.
                    float bx = narrow ? cx - (104.0f + 100.0f + gap) * 0.5f : cx - total * 0.5f;
                    float row_y = top + size + 96.0f;
                    for (int a = 0; a < 4; ++a) {
                        if (narrow && a == 2) {
                            bx = cx - (100.0f + 124.0f + gap) * 0.5f;
                            row_y += 40.0f;
                        }
                        ImGui::SetCursorScreenPos(ImVec2(bx, row_y));
                        if (ui_button(theme, actions[a].id, actions[a].label, actions[a].w, 34.0f, actions[a].style,
                                      false, reduce_motion_)) {
                            if (a == 0) new_tab();
                            else if (a == 1) open_script();
                            else if (a == 2) open_hub();
                            else attach_sandbox();
                        }
                        bx += actions[a].w + gap;
                    }
                    // Recent files: up to three chips so the last script is one
                    // click away from the welcome screen.
                    if (has_recent) {
                        const char* recent_label = "recent";
                        const float label_w = ImGui::CalcTextSize(recent_label).x;
                        float chip_w[3] = {0.0f, 0.0f, 0.0f};
                        float chips_total = 0.0f;
                        for (int r = 0; r < recent_count; ++r) {
                            const std::string name = cae::recent::label(recent_[static_cast<size_t>(r)]);
                            chip_w[r] = std::min(150.0f, ImGui::CalcTextSize(name.c_str()).x + 24.0f);
                            chips_total += chip_w[r] + (r > 0 ? gap : 0.0f);
                        }
                        float rx = cx - (label_w + 10.0f + chips_total) * 0.5f;
                        const float ry = by + 50.0f;
                        dl->AddText(ImVec2(rx, ry + 7.0f), theme.color(ThemeField::TextFaint), recent_label);
                        rx += label_w + 10.0f;
                        for (int r = 0; r < recent_count; ++r) {
                            const std::string& path = recent_[static_cast<size_t>(r)];
                            const std::string name = cae::recent::label(path);
                            ImGui::SetCursorScreenPos(ImVec2(rx, ry));
                            ImGui::PushID(r);
                            if (ui_button(theme, "##welcome-recent", name.c_str(), chip_w[r], 28.0f, 0, false, reduce_motion_)) {
                                open_path(wide(path));
                            }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path.c_str());
                            ImGui::PopID();
                            rx += chip_w[r] + gap;
                        }
                    }
                    // Keyboard hints.
                    const char* hints = "Ctrl+P command palette · Ctrl+K commands · F1 shortcuts";
                    const float hw = ImGui::CalcTextSize(hints).x;
                    dl->AddText(ImVec2(cx - hw * 0.5f, by + (has_recent ? 88.0f : 54.0f)),
                                theme.color(ThemeField::TextFaint), hints);
                    ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::SetCursorPos(ImVec2(0.0f, 0.0f));
        }
        const bool over_editor = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        if (over_editor && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            ImGui::OpenPopup("##editor-menu");
        }
        if (ImGui::BeginPopup("##editor-menu")) {
            if (ImGui::MenuItem("cut", "Ctrl+X", false, editor.HasSelection())) editor.Cut();
            if (ImGui::MenuItem("copy", "Ctrl+C", false, editor.HasSelection())) editor.Copy();
            if (ImGui::MenuItem("paste", "Ctrl+V")) editor.Paste();
            if (ImGui::MenuItem("select all", "Ctrl+A")) editor.SelectAll();
            if (ImGui::MenuItem("undo", "Ctrl+Z", false, editor.CanUndo())) editor.Undo();
            if (ImGui::MenuItem("redo", "Ctrl+Y", false, editor.CanRedo())) editor.Redo();
            ImGui::Separator();
            if (ImGui::MenuItem("find...", "Ctrl+F")) {
                find_open_ = true;
                find_focus_ = true;
                replace_focus_ = false;
                find_status_.clear();
            }
            if (ImGui::MenuItem("replace...", "Ctrl+H")) {
                find_open_ = true;
                replace_focus_ = true;
                find_focus_ = false;
                find_status_.clear();
            }
            if (ImGui::MenuItem("go to line...", "Ctrl+G")) open_goto();
            if (ImGui::MenuItem("toggle bookmark", "Ctrl+F2")) toggle_bookmark();
            if (ImGui::MenuItem("next bookmark", "F2")) bookmark_step(1);
            if (ImGui::MenuItem("previous bookmark", "Shift+F2")) bookmark_step(-1);
            if (ImGui::MenuItem("clear bookmarks")) clear_bookmarks();
            if (ImGui::MenuItem("functions in file...", "Ctrl+Shift+O")) open_outline();
            if (ImGui::MenuItem("duplicate line", "Ctrl+D")) duplicate_current_line();
            if (ImGui::MenuItem("toggle comment", "Ctrl+/")) toggle_comment_current();
            if (ImGui::MenuItem("go to matching bracket", "Ctrl+B")) goto_matching_bracket();
            ImGui::Separator();
            if (ImGui::MenuItem("uppercase", "Ctrl+Shift+U")) caseops_current(caseops::Mode::Upper);
            if (ImGui::MenuItem("lowercase", "Ctrl+Shift+L")) caseops_current(caseops::Mode::Lower);
            if (ImGui::MenuItem("title case")) caseops_current(caseops::Mode::Title);
            if (ImGui::MenuItem("sentence case")) caseops_current(caseops::Mode::Sentence);
            if (ImGui::MenuItem("invert case", "Ctrl+Shift+I")) caseops_current(caseops::Mode::Invert);
            ImGui::Separator();
            if (ImGui::MenuItem("document statistics...")) open_stats();
            if (ImGui::MenuItem("encoding & bom...")) open_encoding();
            ImGui::Separator();
            if (ImGui::MenuItem("format luau", "Shift+Alt+F")) format_current(true);
            if (ImGui::MenuItem("format preview...")) open_format_preview();
            if (ImGui::MenuItem("fix deprecated calls")) fix_deprecated_current();
            if (ImGui::MenuItem("colors in file...")) open_colors();
            ImGui::Separator();
            if (ImGui::MenuItem("sort lines a-z")) sort_lines_current(false);
            if (ImGui::MenuItem("sort lines z-a")) sort_lines_current(true);
            if (ImGui::MenuItem("sort lines by length")) sort_lines_by_length_current();
            if (ImGui::MenuItem("remove duplicate lines")) dedupe_lines_current();
            if (ImGui::MenuItem("trim trailing whitespace")) trim_whitespace_current();
            if (ImGui::MenuItem("move lines up", "Alt+Up")) move_lines_current(-1);
            if (ImGui::MenuItem("move lines down", "Alt+Down")) move_lines_current(1);
            if (ImGui::MenuItem("indent lines", "Ctrl+]")) indent_current(false);
            if (ImGui::MenuItem("outdent lines", "Ctrl+[")) indent_current(true);
            ImGui::Separator();
            if (ImGui::MenuItem("line endings: lf")) line_endings_current(false);
            if (ImGui::MenuItem("line endings: crlf")) line_endings_current(true);
            if (ImGui::MenuItem("ensure final newline")) final_newline_current(true);
            if (ImGui::MenuItem("remove final newline")) final_newline_current(false);
            if (ImGui::MenuItem("run script", "F5")) execute();
            if (ImGui::MenuItem("whitespace glyphs", nullptr, editor.IsShowingWhitespaces())) {
                editor.SetShowWhitespaces(!editor.IsShowingWhitespaces());
            }
            ImGui::EndPopup();
        }
    } else {
        ImGui::TextUnformatted("no tab open · Ctrl+N makes one");
    }
    if (find_open_) draw_find_bar();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // Splitter between editor and console.
    const ImVec2 split_pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::InvisibleButton("##splitter", ImVec2(width, 7));
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    if (ImGui::IsItemActive()) {
        console_height_ -= ImGui::GetIO().MouseDelta.y;
        console_height_ = std::clamp(console_height_, 96.0f, 520.0f);
        touch_state();
    }
    const ImU32 grip = ImGui::IsItemHovered() ? theme.color(ThemeField::Accent)
                                             : theme.color(ThemeField::Border);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(split_pos.x + 10, split_pos.y + 3),
                                              ImVec2(split_pos.x + width - 10, split_pos.y + 5),
                                              grip, 1.0f);
}

void App::draw_updates_modal() {
    if (!updates_open_) return;
    const Theme& theme = active_theme_;
    const auto snapshot = updates_.snapshot();
    const std::string subtitle = std::string("installed ") + version() + " · latest " +
                                 (snapshot.latest.empty() ? "?" : snapshot.latest);
    const ModalSpec spec{"##updates", "Updates", subtitle.c_str(), 540.0f, 0.0f, &updates_open_, false, true};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;

    // Phase chip and the next automatic check.
    {
        const char* label = phase_label(snapshot.phase);
        const ImU32 ink = phase_color(theme, snapshot.phase);
        ui_badge(theme, label, ImGui::GetColorU32(v4(ink, 0.16f)), ink);
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted(update_schedule::next_check_line(static_cast<int64_t>(std::time(nullptr)),
                                                                last_update_check_at_).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    if (snapshot.phase == UpdateSnapshot::Phase::Downloading) {
        const float pulse = 0.35f + 0.15f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.0f);
        ImGui::ProgressBar(pulse, ImVec2(-1, 6), "");
    }
    {
        std::string reason;
        if (update_blocks_attach(reason)) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
            ImGui::TextWrapped("inject locked until the update is installed");
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
            ImGui::TextWrapped("%s", reason.c_str());
            ImGui::TextWrapped("Caesium checks at open and every 10 minutes, downloads, verifies the SHA-256, installs over the old exe and restarts by itself. Your settings and scripts are kept.");
            ImGui::PopStyleColor();
        }
    }
    const std::string plain_notes = update_feed::notes_plain(snapshot.notes);
    if (!snapshot.notes.empty()) {
        const std::string headline = update_feed::notes_headline(snapshot.notes);
        if (!headline.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
            ImGui::TextWrapped("%s", headline.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::Dummy(ImVec2(avail, 2.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Background));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::BeginChild("##notes", ImVec2(avail, 150.0f), true);
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
    ImGui::TextWrapped("%s", snapshot.notes.empty() ? "No release notes loaded yet." : plain_notes.c_str());
    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    if (snapshot.phase == UpdateSnapshot::Phase::Error && !snapshot.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::TextWrapped("%s", snapshot.error.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float gap = 6.0f;
    const float bw = fx::modal_button_width(avail, 3, 110.0f, gap);
    const float bw_wide = fx::modal_button_width(avail, 2, 160.0f, gap);
    if (ui_button(theme, "##upd-check", "check now", bw, 32.0f, 0, false, reduce_motion_)) updates_.check_now();
    ImGui::SameLine(0.0f, gap);
    if (snapshot.phase == UpdateSnapshot::Phase::Available) {
        if (ui_button(theme, "##upd-download", "download", bw, 32.0f, 1, false, reduce_motion_)) updates_.download();
    } else if (snapshot.phase == UpdateSnapshot::Phase::Ready) {
        if (ui_button(theme, "##upd-install", "install and restart", bw_wide, 32.0f, 1, false, reduce_motion_)) apply_update();
    } else {
        ui_button(theme, "##upd-download", "download", bw, 32.0f, 0, true, reduce_motion_);
    }
    ImGui::SameLine(0.0f, gap);
    if (ui_button(theme, "##upd-releases", "releases", bw, 32.0f, 2, false, reduce_motion_)) open_release_page();
    ImGui::Dummy(ImVec2(avail, 14.0f));
    end_modal();
}

void App::open_release_page() {
    const auto snapshot = updates_.snapshot();
    std::wstring url = wide(snapshot.release_url);
    if (url.empty()) url = L"https://github.com/ezurinho/caesium/releases";
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void App::apply_update() {
    const auto snapshot = updates_.snapshot();
    if (snapshot.phase != UpdateSnapshot::Phase::Ready || snapshot.staged_files.empty()) {
        push("warn", "no verified update is staged");
        return;
    }
    // The files were verified at download, but the staging folder can sit for
    // hours. Re-hash every file here and refuse to install on drift; the
    // update service re-stages on the next check.
    for (const auto& file : snapshot.staged_files) {
        if (file.sha256.size() != 64 || file.path.empty()) {
            push("warn", "the staged update has no recorded digest; re-checking");
            updates_.check_now();
            return;
        }
        const auto digest = sha256_file(wide(file.path));
        if (!digest || !update_schedule::staged_digest_ok(*digest, file.sha256)) {
            push("warn", "the staged update no longer matches its digest; re-staging");
            updates_.check_now();
            return;
        }
    }

    const std::wstring current = current_executable();
    const std::wstring install_dir = std::filesystem::path(current).parent_path().wstring();
    const std::wstring staged_dir =
        std::filesystem::path(wide(snapshot.staged_files.front().path)).parent_path().wstring();
    const std::wstring data_dir = paths::app_data_directory();
    const std::wstring pending_path = paths::join(data_dir, wide(std::string(update_apply::kPendingFile)));
    const std::wstring ok_path = paths::join(data_dir, wide(std::string(update_apply::kOkFile)));

    update_apply::InstallSpec spec;
    spec.pid = std::to_string(GetCurrentProcessId());
    spec.staged_dir = ansi(staged_dir);
    spec.install_dir = ansi(install_dir);
    spec.backup_dir = ansi(paths::join(install_dir, L"update-backup"));
    spec.ok_path = ansi(ok_path);
    for (const auto& file : snapshot.staged_files) {
        spec.files.push_back({file.name, {}, file.sha256});
    }
    const std::string body = update_apply::installer_script(spec);
    if (body.empty()) {
        push("error", "could not build the installer script");
        return;
    }

    // The new build reads this marker on start and writes the ok file; the
    // installer script rolls back when the ok file never shows up.
    json::Value marker = json::Value::object();
    marker["target"] = snapshot.latest;
    std::string marker_error;
    if (!paths::write_text(pending_path, json::dump(marker), marker_error)) {
        push("error", "could not write the update marker: " + marker_error);
        return;
    }
    DeleteFileW(ok_path.c_str());

    const std::wstring script = paths::join(
        paths::temp_directory(), L"caesium-install-" + std::to_wstring(GetCurrentProcessId()) + L".cmd");
    std::string error;
    if (!paths::write_text(script, body, error)) {
        DeleteFileW(pending_path.c_str());
        push("error", "could not write the installer: " + error);
        return;
    }

    std::wstring command = L"cmd.exe /c \"\"" + script + L"\"\"";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &info, &process)) {
        DeleteFileW(pending_path.c_str());
        push("error", "could not start the installer");
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    push("app", "installer started; Caesium will restart");
    quit_ = true;
}

void App::finish_update_marker() {
    if (render_mode_) return;
    const std::wstring data_dir = paths::app_data_directory();
    const std::wstring pending_path = paths::join(data_dir, wide(std::string(update_apply::kPendingFile)));
    const auto text = paths::read_text(pending_path);
    if (!text) return;
    std::string target;
    std::string parse_error;
    if (const auto parsed = json::parse(*text, parse_error); parsed && parsed->is_object()) {
        if (const auto* value = parsed->find("target"); value && value->is_string()) {
            target = value->as_string();
        }
    }
    const std::wstring ok_path = paths::join(data_dir, wide(std::string(update_apply::kOkFile)));
    if (!target.empty() && target == version()) {
        std::string write_error;
        paths::write_text(ok_path, std::string(version()) + "\n", write_error);
        push("app", "updated to v" + std::string(version()));
        log_action("update", "updated to v" + std::string(version()));
    } else {
        const std::string from = target.empty() ? std::string("the last update") : "v" + target;
        push("warn", "update to " + from + " did not finish; still on v" + std::string(version()));
        log_action("update", "update to " + from + " rolled back");
        DeleteFileW(ok_path.c_str());
        std::error_code code;
        std::filesystem::remove_all(
            paths::join(paths::module_directory(nullptr), L"update-backup"), code);
    }
    DeleteFileW(pending_path.c_str());
}


// ---------------------------------------------------------------------------
// Font zoom, autoexec, setting files and workspace scripts

void App::zoom_font(int delta) {
    const int next = settings_io::step_font_size(font_size_, delta);
    if (next == font_size_) {
        toast("font " + std::to_string(font_size_) + " px · limit");
        return;
    }
    font_size_ = next;
    zoom_badge_touch();
    touch_state();
    toast("font " + std::to_string(font_size_) + " px");
}

void App::zoom_font_ladder(int direction) {
    const int next = fx::font_size_step(font_size_, direction);
    if (next == font_size_) {
        toast("font " + std::to_string(font_size_) + " px · limit");
        return;
    }
    font_size_ = next;
    zoom_badge_touch();
    touch_state();
    // Muted and short: naming the new size is the whole message.
    toast("font " + std::to_string(font_size_) + " px", fx::ToastKind::Info, 2000);
}

void App::toggle_focus_mode() {
    focus_mode_ = !focus_mode_;
    log_action("app", focus_mode_ ? "focus mode on" : "focus mode off");
    toast(focus_mode_ ? "focus mode on · chrome hides while you type"
                      : "focus mode off",
          fx::ToastKind::Info, 2600);
}

void App::reset_font() {
    font_size_ = settings_io::kDefaultFontSize;
    zoom_badge_touch();
    touch_state();
    toast("font 16 px · default");
}

// Zoom badge (0.78.0): restart the two-second hold after a zoom change. At
// 100 % the chip never shows, so the stamp clears instead of counting down.
void App::zoom_badge_touch() {
    zoom_badge_born_ = fx::zoom_percent_label(font_size_).empty() ? 0 : GetTickCount64();
}

void App::refresh_workspace_scripts() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    workspace_scripts_ = autoexec::scan_workspace(paths::join(root, L"workspace"), 1024 * 1024, 64);
    last_scripts_scan_ = GetTickCount64();
}

void App::run_autoexec() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const auto scripts = autoexec::scan_folder(autoexec::autoexec_folder(root), 256 * 1024, 32);
    if (scripts.empty()) return;
    int ran = 0;
    for (const auto& script : scripts) {
        const auto text = paths::read_text(script.path);
        if (!text || text->empty()) {
            push("warn", "autoexec · " + script.name + " · empty or unreadable");
            continue;
        }
        if (text->size() > proto::kMaxScriptBytes) {
            push("warn", "autoexec · " + script.name + " · over the 1 MiB cap");
            continue;
        }
        push("app", "autoexec · " + script.name);
        if (!write_frame(proto::encode(proto::MessageType::Execute, *text))) {
            push("error", "autoexec · " + script.name + " · could not send");
            break;
        }
        executing_ = true;
        set_result("running autoexec...", 0.0);
        ++ran;
    }
    if (ran > 0) push("app", "autoexec ran " + std::to_string(ran) + " script(s)");
}

void App::export_settings() {
    settings_io::Snapshot snapshot;
    snapshot.theme = active_theme_.id;
    snapshot.follow = follow_;
    snapshot.console_height = static_cast<double>(console_height_);
    snapshot.font_size = font_size_;
    snapshot.autoexec = autoexec_enabled_;
    snapshot.auto_save = auto_save_enabled_;
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    if (!paths::write_text(paths::join(folder, L"caesium-settings.json"), settings_io::to_json(snapshot), error)) {
        push("error", "settings export failed: " + error);
        toast("settings export failed", fx::ToastKind::Error);
        return;
    }
    push("app", "settings exported · workspace/caesium-settings.json");
    toast("settings exported", fx::ToastKind::Success);
}

void App::import_settings() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring path = paths::join(paths::join(root, L"workspace"), L"caesium-settings.json");
    const auto text = paths::read_text(path);
    if (!text) {
        push("error", "settings import failed: workspace/caesium-settings.json not found");
        toast("settings import failed", fx::ToastKind::Error, 3000);
        return;
    }
    settings_io::Snapshot snapshot;
    std::string error;
    if (!settings_io::from_json(*text, snapshot, error)) {
        push("error", "settings import failed: " + error);
        toast("settings import failed: " + error, fx::ToastKind::Error, 3500);
        return;
    }
    theme_index_ = theme_index_for(snapshot.theme, theme_index_);
    follow_ = snapshot.follow;
    console_height_ = std::clamp(static_cast<float>(snapshot.console_height), 96.0f, 520.0f);
    font_size_ = snapshot.font_size;
    autoexec_enabled_ = snapshot.autoexec;
    auto_save_enabled_ = snapshot.auto_save;
    apply_current_theme();
    touch_state();
    save_state();
    push("app", "settings imported · workspace/caesium-settings.json");
    toast("settings imported", fx::ToastKind::Success);
}

void App::copy_settings_clipboard() {
    fx::EffectiveSettings settings;
    settings.theme = active_theme_.id;
    settings.mode = simple_mode_ ? "simple" : "advanced";
    settings.reduce_motion = reduce_motion_;
    settings.follow = follow_;
    settings.filter_print = filter_print_;
    settings.filter_warn = filter_warn_;
    settings.filter_error = filter_error_;
    settings.filter_app = filter_app_;
    settings.console_height = static_cast<double>(console_height_);
    settings.font_size = font_size_;
    settings.window_opacity = window_opacity_;
    settings.overlay_opacity = overlay_opacity_;
    settings.format_on_save = format_on_save_;
    settings.format_indent = format_indent_width_;
    settings.autosave = autosave_enabled_;
    settings.auto_save = auto_save_enabled_;
    settings.auto_attach = auto_attach_enabled_;
    settings.autoexec = autoexec_enabled_;
    ImGui::SetClipboardText(fx::settings_transfer_to_json(settings).c_str());
    log_action("info", "settings copied to the clipboard");
    toast("settings copied to clipboard", fx::ToastKind::Success);
}

// 0.69.0: one JSON line with the session's shape — version, uptime, the
// activity-log stats and the faded-toast counts — for a bug report or a
// pasted summary.
void App::copy_session_summary() {
    const int uptime = static_cast<int>((GetTickCount64() - process_start_tick_) / 1000ull);
    const fx::SessionStats stats = fx::session_stats(action_log_.snapshot());
    const fx::SessionToastCounts toasts = fx::toast_counts_by_kind(toast_history_.snapshot());
    ImGui::SetClipboardText(fx::session_export_json(CAESIUM_VERSION, uptime, stats, toasts).c_str());
    log_action("info", "session summary copied to the clipboard");
    toast("session summary copied to clipboard", fx::ToastKind::Success);
}

// 0.84.0: target card copy diag — version, preflight, elevation and target
// counts on the clipboard for a bug report.
void App::copy_diagnostics_clipboard() {
    ImGui::SetClipboardText(
        inject::diagnostics_text(CAESIUM_VERSION, targets_, inject::is_elevated()).c_str());
    log_action("info", "diagnostics copied to the clipboard");
    toast("diagnostics copied to clipboard", fx::ToastKind::Success);
}

void App::paste_settings_clipboard() {
    const char* clip = ImGui::GetClipboardText();
    if (!clip || *clip == '\0') {
        push("error", "settings paste failed: the clipboard is empty");
        toast("clipboard is empty", fx::ToastKind::Error, 3000);
        return;
    }
    fx::EffectiveSettings settings;
    std::string error;
    if (!fx::settings_transfer_from_json(clip, settings, error)) {
        // Refused payloads never touch a single field.
        push("error", "settings paste failed: " + error);
        toast("invalid settings json", fx::ToastKind::Error, 3500);
        return;
    }
    theme_index_ = theme_index_for(settings.theme, theme_index_);
    simple_mode_ = settings.mode != "advanced";
    reduce_motion_ = settings.reduce_motion;
    follow_ = settings.follow;
    filter_print_ = settings.filter_print;
    filter_warn_ = settings.filter_warn;
    filter_error_ = settings.filter_error;
    filter_app_ = settings.filter_app;
    console_height_ = std::clamp(static_cast<float>(settings.console_height), 96.0f, 520.0f);
    font_size_ = settings.font_size;
    window_opacity_ = std::clamp(static_cast<float>(settings.window_opacity), 0.55f, 1.0f);
    overlay_opacity_ = fx::clamp_overlay_opacity(static_cast<float>(settings.overlay_opacity));
    format_on_save_ = settings.format_on_save;
    format_indent_width_ = settings.format_indent == 2 ? 2 : 4;
    autosave_enabled_ = settings.autosave;
    auto_save_enabled_ = settings.auto_save;
    auto_attach_enabled_ = settings.auto_attach;
    autoexec_enabled_ = settings.autoexec;
    apply_current_theme();
    apply_window_opacity();
    touch_state();
    save_state();
    log_action("info", "settings imported from the clipboard");
    toast("settings pasted", fx::ToastKind::Success);
}

void App::dismiss_first_run_tips() {
    tips_open_ = false;
    tips_dismissed_ = true;
    // The marker is the durable half: once it lands the strip never opens
    // again. A failed write is still dismissed for this session (the flag).
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;
    paths::write_text(paths::join(root, wide(fx::kFirstRunMarkerName)), "seen\n", error);
}


void App::enqueue_script(const autoexec::ScriptEntry& script) {
    const std::string path = utf8(script.path);
    if (!cae::runqueue::enqueue(run_queue_, script.relative, path)) {
        push("warn", "queue: already listed · " + script.relative);
        return;
    }
    push("app", "queued · " + script.relative + " (" + std::to_string(run_queue_.jobs.size()) +
                    " jobs)");
    if (!run_queue_.active) {
        if (!cae::runqueue::start_next(run_queue_)) return;
        queue_start_next();
    }
}

void App::queue_workspace_scripts() {
    if (workspace_scripts_.empty()) refresh_workspace_scripts();
    if (workspace_scripts_.empty()) {
        push("warn", "queue: no workspace scripts found");
        toast("no workspace scripts", fx::ToastKind::Error);
        return;
    }
    int added = 0;
    for (const auto& script : workspace_scripts_) {
        if (cae::runqueue::enqueue(run_queue_, script.relative, utf8(script.path))) ++added;
    }
    if (added == 0) {
        push("warn", "queue: every workspace script is already listed");
        return;
    }
    push("app", "queued " + std::to_string(added) + " workspace script(s)");
    if (!run_queue_.active) {
        if (!cae::runqueue::start_next(run_queue_)) return;
        queue_start_next();
    }
}

void App::queue_start_next() {
    while (run_queue_.active && !executing_.load()) {
        const cae::runqueue::Job* job = cae::runqueue::current_job(run_queue_);
        if (!job) return;
        if (!connected_.load()) {
            push("warn", "attach a target before running the queue");
            cae::runqueue::cancel(run_queue_);
            return;
        }
        const auto text = paths::read_text(wide(job->path));
        if (!text || text->empty() || text->size() > proto::kMaxScriptBytes) {
            push("error", "queue: cannot read " + job->name + " (missing, empty or over 1 MiB)");
            record_queue_finish(job->name, job->path, false);
            cae::runqueue::finish_current(run_queue_, false);
            if (!cae::runqueue::start_next(run_queue_)) {
                queue_finish_notice();
                return;
            }
            continue;
        }
        open_path(wide(job->path));
        sync_active_tab();
        if (!write_frame(proto::encode(proto::MessageType::Execute, *text))) {
            push("error", "queue: could not send " + job->name);
            record_queue_finish(job->name, job->path, false);
            cae::runqueue::finish_current(run_queue_, false);
            if (!cae::runqueue::start_next(run_queue_)) {
                queue_finish_notice();
                return;
            }
            continue;
        }
        const LintResult lint = lint_luau(*text);
        for (const LintFinding& finding : lint.findings) {
            push("warn", "lint: " + lint_message(finding));
        }
        executing_ = true;
        last_exec_ok_ = true;
        queue_job_started_ms_ = now_ms();
        set_result("queue · " + job->name + "...", 0.0);
        return;
    }
}

void App::queue_finish_notice() {
    const size_t ok = cae::runqueue::done_count(run_queue_);
    const size_t failed = cae::runqueue::failed_count(run_queue_);
    const std::string text = "queue finished · " + std::to_string(ok) + " ok · " +
                             std::to_string(failed) + " failed";
    push("app", text);
    toast(text, failed > 0 ? fx::ToastKind::Error : fx::ToastKind::Success);
}

void App::queue_clear() {
    const bool had = !run_queue_.jobs.empty();
    cae::runqueue::cancel(run_queue_);
    if (had) {
        push("app", "run queue cleared");
        toast("run queue cleared");
    }
}

void App::save_history_file() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;
    paths::write_text(paths::join(root, L"history.json"), cae::txn::to_json(history_), error);
}

void App::record_transform(const std::string& op, const std::string& label,
                           const std::string& param, size_t bytes_before, double ms) {
    cae::txn::Entry entry;
    entry.op = op;
    entry.label = label;
    entry.param = param;
    entry.bytes_before = bytes_before;
    const int active = tabs_.active_index();
    if (active >= 0 && active < static_cast<int>(editors_.size())) {
        entry.bytes_after = editor_at(active).GetText().size();
    } else {
        entry.bytes_after = bytes_before;
    }
    entry.ms = ms;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char clock[16] = {};
    std::snprintf(clock, sizeof(clock), "%02u:%02u:%02u", now.wHour, now.wMinute, now.wSecond);
    entry.at = clock;
    if (!cae::txn::add(history_, std::move(entry))) return;
    save_history_file();
    history_status_ = "saved · " + label;
}

void App::open_history() {
    history_open_ = true;
    presets_open_ = false;
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    history_status_ = history_.empty()
                          ? "no conversions yet · run a line tool, line endings or replace all"
                          : std::to_string(history_.size()) + " conversions · repeat applies to the active tab";
}

void App::clear_history() {
    const bool had = !history_.empty();
    cae::txn::clear(history_);
    save_history_file();
    history_status_ = "history cleared";
    if (had) {
        push("app", "edit history cleared");
        toast("history cleared");
    } else {
        toast("history is empty");
    }
}

bool App::repeat_transform(const cae::txn::Entry& entry) {
    if (!cae::txn::repeatable(entry.op)) return false;
    if (tabs_.active_index() < 0 || tabs_.active_index() >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return false;
    }
    history_status_ = "repeated · " + entry.label;
    if (entry.op == "replace_all") {
        const size_t p1 = entry.param.find('\x1f');
        const size_t p2 = p1 == std::string::npos ? std::string::npos : entry.param.find('\x1f', p1 + 1);
        if (p1 == std::string::npos || p2 == std::string::npos) return false;
        find_buffer_ = entry.param.substr(0, p1);
        replace_buffer_ = entry.param.substr(p1 + 1, p2 - p1 - 1);
        find_match_case_ = entry.param.substr(p2 + 1) == "1";
        replace_all_matches();
        return true;
    }
    if (entry.op == "sort_az") sort_lines_current(false);
    else if (entry.op == "sort_za") sort_lines_current(true);
    else if (entry.op == "sort_length") sort_lines_by_length_current();
    else if (entry.op == "dedupe") dedupe_lines_current();
    else if (entry.op == "trim") trim_whitespace_current();
    else if (entry.op == "line_lf") line_endings_current(false);
    else if (entry.op == "line_crlf") line_endings_current(true);
    else if (entry.op == "final_newline") final_newline_current(true);
    else if (entry.op == "final_no_newline") final_newline_current(false);
    else if (entry.op == "comment") toggle_comment_current();
    else if (entry.op == "case_upper") caseops_current(caseops::Mode::Upper);
    else if (entry.op == "case_lower") caseops_current(caseops::Mode::Lower);
    else if (entry.op == "case_title") caseops_current(caseops::Mode::Title);
    else if (entry.op == "case_sentence") caseops_current(caseops::Mode::Sentence);
    else if (entry.op == "case_invert") caseops_current(caseops::Mode::Invert);
    else if (entry.op == "enc_strip_bom") encoding_current(encoding::Action::StripBom);
    else if (entry.op == "enc_add_bom") encoding_current(encoding::Action::AddBom);
    else if (entry.op == "enc_utf16_utf8") encoding_current(encoding::Action::DecodeUtf16);
    else if (entry.op == "format") format_current(false);
    else if (entry.op == "fix_deprecated") fix_deprecated_current();
    else return false;
    return true;
}

void App::draw_history_modal() {
    if (!history_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle = history_status_.empty()
                                     ? "conversions with size before and after, time and repeat"
                                     : history_status_;
    const ModalSpec spec{"##history", "Edit history", subtitle.c_str(), 580.0f, 460.0f, &history_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    int repeat_index = -1;
    ImGui::BeginChild("##history-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (history_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no conversions yet",
                 "run a line tool, line endings or replace all");
    }
    for (size_t i = 0; i < history_.size(); ++i) {
        const auto& entry = history_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 54.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        const std::string label = ellipsize_text(entry.label, row_w - 100.0f, false);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 8.0f), theme.color(ThemeField::Text), label.c_str());
        const std::string detail = cae::txn::size_text(entry.bytes_before) + " → " +
                                   cae::txn::size_text(entry.bytes_after) + " (" +
                                   cae::txn::delta_text(entry) + ") · " +
                                   cae::txn::duration_text(entry.ms) +
                                   (entry.at.empty() ? "" : " · " + entry.at);
        const std::string detail_shown = ellipsize_text(detail, row_w - 100.0f, false);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 29.0f), theme.color(ThemeField::TextFaint),
                    detail_shown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x + row_w - 76.0f, row_pos.y + 13.0f));
        if (ui_button(theme, "##repeat", "repeat", 64.0f, 28.0f, 0, false, reduce_motion_)) {
            repeat_index = static_cast<int>(i);
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    if (ui_button(theme, "##history-clear", "clear", 90.0f, 32.0f, 3, history_.empty(), reduce_motion_)) {
        clear_history();
    }
    modal_footer_hint(theme, "Esc closes · repeat runs the same conversion again");
    end_modal();
    if (repeat_index >= 0 && repeat_index < static_cast<int>(history_.size())) {
        const cae::txn::Entry chosen = history_[static_cast<size_t>(repeat_index)];
        repeat_transform(chosen);
    }
}


void App::open_stats() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    stats_ = docstats::analyze(editor_at(index).GetText());
    stats_open_ = true;
    encoding_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    goto_open_ = false;
    const EditorTab* tab = tabs_.active();
    stats_status_ = (tab ? tab->name : std::string("untitled")) + " · " + docstats::summary(stats_);
}

void App::draw_stats_modal() {
    if (!stats_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##stats", "Document statistics", stats_status_.c_str(), 460.0f, 460.0f, &stats_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##stats-rows", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const auto& row : docstats::rows(stats_)) {
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(rp.x + 4.0f, rp.y + 6.0f), theme.color(ThemeField::TextDim), row.first.c_str());
        const float vw = ImGui::CalcTextSize(row.second.c_str()).x;
        dl->AddText(ImVec2(rp.x + row_w - vw - 4.0f, rp.y + 6.0f), theme.color(ThemeField::Text),
                    row.second.c_str());
        dl->AddRectFilled(ImVec2(rp.x, rp.y + 31.0f), ImVec2(rp.x + row_w, rp.y + 32.0f),
                          theme.color(ThemeField::Border));
        ImGui::Dummy(ImVec2(row_w, 32.0f));
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · live counts for the active tab");
    end_modal();
}


void App::preview_colors() {
    presets_open_ = false;
    history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText(
        "-- demo.lua: color swatches\n"
        "local red = Color3.fromRGB(255, 64, 64)\n"
        "local teal = Color3.fromHex(\"#3BE8C8\")\n"
        "local sky = Color3.fromHSV(0.55, 0.6, 1)\n"
        "local dark = Color3.new(0.1, 0.1, 0.14)\n"
        "part.Color = red\n");
    sync_active_tab();
    open_colors();
    toasts_.clear();
}

void App::preview_crumbs() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText(
        "local function farm(place)\n"
        "    for _, item in ipairs(place:GetChildren()) do\n"
        "        if item:IsA(\"Part\") then\n"
        "            item.Color = Color3.fromRGB(255, 64, 64)\n"
        "        end\n"
        "    end\n"
        "end\n");
    editor.SetCursorPosition(TextEditor::Coordinates(3, 12));
    sync_active_tab();
    toasts_.clear();
}

void App::preview_stats() {
    presets_open_ = false;
    history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    open_stats();
    toasts_.clear();
}


void App::maybe_autosave() {
    const ULONGLONG now = GetTickCount64();
    EditorTab* tab = active_tab();
    if (!autosave_enabled_ || !tab || tab->path.empty() || !tab->dirty) {
        autosave_snapshot_.clear();
        last_autosave_try_ = now;
        return;
    }
    if (autosave_snapshot_ != tab->text) {
        autosave_snapshot_ = tab->text;
        last_autosave_try_ = now;
        return;
    }
    if (now - last_autosave_try_ < 1500) return;
    apply_format_on_save(tab);
    std::string error;
    if (!paths::write_text(wide(tab->path), tab->text, error)) {
        last_autosave_try_ = now;
        push("error", "autosave failed: " + error);
        toast("autosave failed", fx::ToastKind::Error);
        return;
    }
    tab->dirty = false;
    last_autosave_try_ = now;
    touch_state();
    push("app", "autosaved " + tab->path);
    toast("autosaved " + tab->name);
}

// Idle auto-save (0.90.0): the active tab with a path saves itself once the
// edit has sat unchanged for the interval and the user has been idle — the
// same frame path the backup reminder runs on. Only a confirmed write earns
// the toast: still dirty after save_script reads as a failed write. Scratch
// tabs never qualify (no path, nothing on disk to keep current).
void App::maybe_auto_save() {
    const unsigned long long now = GetTickCount64();
    EditorTab* tab = active_tab();
    if (!auto_save_enabled_ || !tab || tab->path.empty() || !tab->dirty) {
        last_autosave_tick_ = now;
        return;
    }
    if (fx::auto_save_should_fire(tab->dirty, tab->dirty_since_ms, now,
                                  fx::kAutoSaveIdleMs, fx::kAutoSaveIntervalMs) == 0) {
        return;
    }
    // The fire tick also spaces consecutive runs: one save per interval,
    // even if an edit lands and goes stale again inside the same window.
    if (last_autosave_tick_ != 0 && now - last_autosave_tick_ < fx::kAutoSaveIntervalMs) return;
    last_autosave_tick_ = now;
    save_script(false);
    // Only a confirmed write confirms the toast: still dirty (failed write)
    // or no path (dialog cancelled) reads as no save.
    if (tab->dirty || tab->path.empty()) return;
    push("app", "auto save: saved " + tab->path);
    toast("autosaved " + tab->name, fx::ToastKind::Success);
}

// Crash recovery snapshots (0.92.0): the same frame path the idle auto-save
// runs on, but for every dirty tab with content, not just the active one.
// One shared tick gates the pass: when the interval opens, every qualifying
// tab gets its recovery-*.lua in the temp directory in the same frame, so a
// crash between frames still leaves at most interval-old data behind. Two
// tabs sharing a name share one file — the last write wins.
void App::maybe_recovery_snapshots() {
    if (render_mode_) return;
    bool any_dirty = false;
    for (const EditorTab& tab : tabs_.items()) {
        if (tab.dirty && !tab.text.empty()) {
            any_dirty = true;
            break;
        }
    }
    const unsigned long long now = GetTickCount64();
    if (fx::recovery_should_snapshot(any_dirty, now, recovery_snap_tick_,
                                     fx::kRecoveryIntervalMs) == 0) {
        return;
    }
    int written = 0;
    for (const EditorTab& tab : tabs_.items()) {
        if (!tab.dirty || tab.text.empty()) continue;
        const std::string file_name = fx::recovery_file_name(tab.name);
        if (file_name.empty()) continue;
        std::string error;
        if (paths::write_text(paths::join(paths::temp_directory(), wide(file_name)), tab.text,
                              error)) {
            ++written;
        } else {
            push("error", "recovery snapshot failed: " + error);
        }
    }
    // Only a confirmed write stamps the tick, so a failed pass retries on the
    // next frame instead of waiting a whole interval for nothing.
    if (written > 0) recovery_snap_tick_ = now;
}

// Crash recovery (0.92.0): the newest recovery-*.lua opens as a regular tab
// through the same open_path any file takes — no explorer window, no shell.
void App::open_last_recovery_file() {
    const std::vector<std::wstring> files = recovery_files_in_temp();
    const std::wstring* newest = nullptr;
    std::filesystem::file_time_type newest_time{};
    for (const std::wstring& file : files) {
        std::error_code ec;
        const std::filesystem::file_time_type stamped = std::filesystem::last_write_time(file, ec);
        if (ec) continue;
        if (!newest || stamped > newest_time) {
            newest = &file;
            newest_time = stamped;
        }
    }
    if (!newest) {
        // Every stamp unreadable (or no files at all): the first name still
        // opens when one exists, and nothing is said when none do.
        if (files.empty()) {
            toast("no recovery files", fx::ToastKind::Info);
            return;
        }
        newest = &files.front();
    }
    open_path(*newest);
}

// Crash recovery (0.92.0): wipes every recovery-*.lua snapshot. The toast is
// the palette action's receipt; the console line names the count when there
// was one.
void App::clear_recovery_files() {
    const std::vector<std::wstring> files = recovery_files_in_temp();
    int removed = 0;
    for (const std::wstring& file : files) {
        std::error_code ec;
        if (std::filesystem::remove(file, ec) && !ec) ++removed;
    }
    if (removed > 0) {
        push("app", "cleared " + std::to_string(removed) + " recovery file(s)");
    }
    toast("recovery files cleared", fx::ToastKind::Success);
}


void App::open_replace_preview() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    if (find_buffer_.empty()) {
        find_status_ = "enter text to find";
        toast("enter text to find", fx::ToastKind::Error);
        return;
    }
    if (find_regex_) {
        std::string error;
        if (!rx::valid(find_buffer_, error)) {
            find_status_ = "bad pattern: " + error;
            toast("bad pattern: " + error, fx::ToastKind::Error);
            return;
        }
    }
    const std::string text = editor_at(index).GetText();
    replace_preview_ = replace::preview(text, find_buffer_, replace_buffer_, find_match_case_, 4,
                                        find_whole_word_, find_regex_);
    replace_preview_query_ = "\"" + find_buffer_ + "\" → \"" + replace_buffer_ + "\" · " +
                             (find_match_case_ ? "case on" : "case off") +
                             (find_whole_word_ ? " · whole word" : "") +
                             (find_regex_ ? " · regex" : "");
    replace_preview_open_ = true;
    queue_history_open_ = false;
    encoding_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
}

void App::draw_replace_preview_modal() {
    if (!replace_preview_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle = replace_preview_query_.empty() ? "find and replace in the active tab"
                                                                : replace_preview_query_;
    const ModalSpec spec{"##replace-preview", "Replace preview", subtitle.c_str(), 580.0f, 460.0f,
                         &replace_preview_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const std::string summary =
        replace_preview_.count == 0
            ? "no matches · nothing would change"
            : std::to_string(replace_preview_.count) +
                  (replace_preview_.count == 1 ? " match on " : " matches on ") +
                  std::to_string(replace_preview_.lines) +
                  (replace_preview_.lines == 1 ? " line" : " lines") +
                  " · apply all replaces every match";
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, replace_preview_.count == 0 ? ThemeField::TextFaint
                                                                                     : ThemeField::TextDim));
    ImGui::TextUnformatted(summary.c_str());
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    ImGui::BeginChild("##replace-preview-rows", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (replace_preview_.rows.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no rows to show",
                 "nothing would change");
    }
    for (const auto& row : replace_preview_.rows) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::Text("line %zu", row.line);
        ImGui::PopStyleColor();
        ImGui::SameLine(72.0f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::TextWrapped("- \"%s\"", row.before.c_str());
        ImGui::PopStyleColor();
        ImGui::SetCursorPosX(72.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Success));
        ImGui::TextWrapped("+ \"%s\"", row.after.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        ImGui::Separator();
    }
    if (replace_preview_.count > replace_preview_.rows.size()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextWrapped("showing first %zu of %zu", replace_preview_.rows.size(),
                           replace_preview_.count);
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    bool apply = false;
    if (ui_button(theme, "##replace-apply", "apply all", 100.0f, 32.0f, 1, replace_preview_.count == 0,
                  reduce_motion_)) {
        apply = true;
    }
    modal_footer_hint(theme, "Esc closes · apply all replaces every match");
    end_modal();
    if (apply) {
        replace_all_matches();
        replace_preview_open_ = false;
    }
}

void App::draw_tab_replace_preview_modal() {
    if (!tab_replace_preview_open_) return;
    const Theme& theme = active_theme_;
    const scope::SearchLabels& labels = scope::labels_for(tab_search_workspace_);
    const std::string subtitle = tab_replace_query_.empty() ? labels.replace_subtitle : tab_replace_query_;
    const ModalSpec spec{"##tab-replace-preview", labels.replace_title, subtitle.c_str(), 620.0f, 460.0f,
                         &tab_replace_preview_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const std::string summary =
        tab_replace_preview_.count == 0
            ? "no matches \xc2\xb7 nothing would change"
            : std::to_string(tab_replace_preview_.count) +
                  (tab_replace_preview_.count == 1 ? " match in " : " matches in ") +
                  std::to_string(tab_replace_preview_.sources) +
                  (tab_replace_preview_.sources == 1 ? std::string(" ") + labels.unit_single
                                                     : std::string(" ") + labels.unit_plural) +
                  " \xc2\xb7 " + labels.apply_note;
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, tab_replace_preview_.count == 0 ? ThemeField::TextFaint
                                                                                         : ThemeField::TextDim));
    ImGui::TextUnformatted(summary.c_str());
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    ImGui::BeginChild("##tab-replace-preview-rows", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (tab_replace_preview_.rows.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no rows to show",
                 "nothing would change");
    }
    for (const auto& row : tab_replace_preview_.rows) {
        const std::string name = row.source < tab_search_names_.size()
                                     ? tab_search_names_[row.source]
                                     : std::string(labels.unit_single);
        const std::string where = name + ":" + std::to_string(row.line);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted(where.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(150.0f);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::TextWrapped("- \"%s\"", row.before.c_str());
        ImGui::PopStyleColor();
        ImGui::SetCursorPosX(150.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Success));
        ImGui::TextWrapped("+ \"%s\"", row.after.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        ImGui::Separator();
    }
    if (tab_replace_preview_.count > tab_replace_preview_.rows.size()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextWrapped("showing first %zu of %zu", tab_replace_preview_.rows.size(),
                           tab_replace_preview_.count);
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    bool apply = false;
    if (ui_button(theme, "##tab-replace-apply", "apply all", 100.0f, 32.0f, 1,
                  tab_replace_preview_.count == 0, reduce_motion_)) {
        apply = true;
    }
    const std::string footer = std::string("Esc closes \xc2\xb7 ") + labels.apply_note;
    modal_footer_hint(theme, footer.c_str());
    end_modal();
    if (apply) apply_tab_replace();
}

void App::save_queue_history_file() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;
    paths::write_text(paths::join(root, L"queue_history.json"), cae::qh::to_json(queue_history_), error);
}

void App::record_queue_finish(const std::string& name, const std::string& path, bool ok) {
    if (name.empty() || path.empty()) return;
    cae::qh::Entry entry;
    entry.name = name;
    entry.path = path;
    entry.ok = ok;
    entry.ms = queue_job_started_ms_ > 0.0 ? std::max(0.0, now_ms() - queue_job_started_ms_) : 0.0;
    queue_job_started_ms_ = 0.0;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char clock[16] = {};
    std::snprintf(clock, sizeof(clock), "%02u:%02u:%02u", now.wHour, now.wMinute, now.wSecond);
    entry.at = clock;
    if (!cae::qh::add(queue_history_, std::move(entry))) return;
    save_queue_history_file();
    if (queue_history_open_) {
        queue_history_status_ = std::to_string(queue_history_.size()) + " finished jobs · retry re-queues one";
    }
}

void App::open_queue_history() {
    queue_history_open_ = true;
    replace_preview_open_ = false;
    encoding_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    queue_history_status_ = queue_history_.empty()
                                ? "no finished jobs yet · run a script from the workspace queue"
                                : std::to_string(queue_history_.size()) +
                                      " finished jobs · retry re-queues one";
}

void App::retry_queue_entry(const cae::qh::Entry& entry) {
    if (entry.path.empty()) return;
    if (!cae::runqueue::enqueue(run_queue_, entry.name, entry.path)) {
        push("warn", "queue: already listed · " + entry.name);
        toast("already in the run queue", fx::ToastKind::Error);
        return;
    }
    push("app", "queued · " + entry.name);
    toast("queued · " + entry.name);
    queue_history_open_ = false;
    if (!run_queue_.active) {
        if (!cae::runqueue::start_next(run_queue_)) return;
        queue_start_next();
    }
}

void App::draw_queue_history_modal() {
    if (!queue_history_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##queue-history", "Run queue history", queue_history_status_.c_str(), 580.0f,
                         460.0f, &queue_history_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    int retry_index = -1;
    ImGui::BeginChild("##queue-history-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (queue_history_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no finished jobs yet",
                 "run a script from the workspace queue");
    }
    for (size_t i = 0; i < queue_history_.size(); ++i) {
        const auto& entry = queue_history_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 54.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        dl->AddCircleFilled(ImVec2(row_pos.x + 16.0f, row_pos.y + 18.0f), 3.5f,
                            entry.ok ? theme.color(ThemeField::Success) : theme.color(ThemeField::Danger), 12);
        const std::string name = ellipsize_text(entry.name, row_w - 110.0f, false);
        dl->AddText(ImVec2(row_pos.x + 28.0f, row_pos.y + 8.0f), theme.color(ThemeField::Text), name.c_str());
        const std::string detail = std::string(entry.ok ? "ok" : "failed") + " · " +
                                   cae::qh::duration_text(entry.ms) +
                                   (entry.at.empty() ? "" : " · " + entry.at) + " · " + entry.path;
        const std::string detail_shown = ellipsize_text(detail, row_w - 100.0f, false);
        dl->AddText(ImVec2(row_pos.x + 28.0f, row_pos.y + 29.0f),
                    entry.ok ? theme.color(ThemeField::TextFaint) : theme.color(ThemeField::Danger),
                    detail_shown.c_str());
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x + row_w - 76.0f, row_pos.y + 13.0f));
        if (ui_button(theme, "##retry", "retry", 64.0f, 28.0f, 0, false, reduce_motion_)) {
            retry_index = static_cast<int>(i);
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    if (ui_button(theme, "##qh-clear", "clear", 90.0f, 32.0f, 3, queue_history_.empty(), reduce_motion_)) {
        cae::qh::clear(queue_history_);
        save_queue_history_file();
        queue_history_status_ = "queue history cleared";
        toast("queue history cleared");
    }
    modal_footer_hint(theme, "Esc closes · retry queues the same script again");
    end_modal();
    if (retry_index >= 0 && retry_index < static_cast<int>(queue_history_.size())) {
        const cae::qh::Entry entry = queue_history_[static_cast<size_t>(retry_index)];
        retry_queue_entry(entry);
    }
}

void App::preview_replace_preview() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    queue_history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText("local function greet(name)\n  print(\"hello\", name)\n  print(\"ready\")\nend\n");
    sync_active_tab();
    find_open_ = true;
    find_focus_ = false;
    replace_focus_ = false;
    find_buffer_ = "print";
    replace_buffer_ = "warn";
    find_match_case_ = true;
    open_replace_preview();
    toasts_.clear();
}

void App::preview_queue_history() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    replace_preview_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    queue_history_.clear();
    cae::qh::Entry a;
    a.name = "hello.lua";
    a.path = "workspace/hello.lua";
    a.ok = true;
    a.ms = 42.0;
    a.at = "12:04:10";
    cae::qh::add(queue_history_, a);
    cae::qh::Entry b;
    b.name = "tasks.lua";
    b.path = "workspace/tasks.lua";
    b.ok = false;
    b.ms = 310.0;
    b.at = "12:04:11";
    cae::qh::add(queue_history_, b);
    cae::qh::Entry c;
    c.name = "instance.lua";
    c.path = "workspace/instance.lua";
    c.ok = true;
    c.ms = 1200.0;
    c.at = "12:04:14";
    cae::qh::add(queue_history_, c);
    open_queue_history();
    toasts_.clear();
}


void App::preview_environment() {
    format_preview_open_ = false;
    clear_session_banner();
    // The same names the sandbox core probes, with the gaps the live probe
    // reports (HttpPost and the rconsole* family are not implemented yet).
    env_api_ = {
        "game:HttpGet", "game:HttpGetAsync", "game.HttpGet", "HttpGet", "HttpGetAsync", "request",
        "http_request", "http_get", "syn.request", "syn", "getgenv", "getrenv", "getgc", "getreg",
        "loadstring", "hookfunction", "hookmetamethod", "restorefunction", "clonefunction",
        "checkcaller", "isexecutorclosure", "newcclosure", "identifyexecutor", "getidentity",
        "setidentity", "getthreadidentity", "setthreadidentity", "getcustomasset", "setclipboard",
        "toclipboard", "writefile", "appendfile", "readfile", "isfile", "isfolder", "listfiles",
        "makefolder", "delfile", "delfolder", "loadfile", "dofile", "getinstances",
        "getnilinstances", "gethui", "cloneref", "compareinstances", "getcallingscript",
        "isreadonly", "setreadonly", "firetouchinterest", "fireclickdetector",
        "fireproximityprompt", "firesignal", "replicatesignal", "getconnections", "getscripts",
        "getloadedmodules", "getrunningscripts", "getrawmetatable", "setrawmetatable",
        "getnamecallmethod", "getscripthash", "getscriptbytecode", "decompile", "getsenv",
        "getcallbackvalue", "sethiddenproperty", "gethiddenproperty", "getrenderproperty",
        "setrenderproperty", "getscriptclosure", "getscriptfromthread", "isrenderobj",
        "isscriptable", "setscriptable", "filtergc", "cleardrawcache", "getfunctionhash",
        "base64encode", "base64decode", "lz4compress", "lz4decompress", "Drawing", "WebSocket",
        "task.wait", "task.spawn", "task.defer", "task.delay", "print", "warn", "tick",
        "rconsoleprint", "rconsoleinfo", "rconsolewarn", "rconsoleerr", "consoleprint"};
    env_missing_ = {"HttpPost", "rconsolecreate", "rconsoleshow", "rconsolehide",
                    "rconsoledestroy", "rconsolename", "rconsoleinput"};
    env_identity_ = "7";
    connected_.store(true);
    env_requested_ = true;
    hub_open_ = false;
    env_open_ = true;
    toasts_.clear();
}

void App::preview_diagnostics() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    connected_.store(true);
    {
        std::lock_guard lock(console_mutex_);
        diag_snapshot_.has_data = true;
        diag_snapshot_.pid = "7040";
        diag_snapshot_.version = CAESIUM_VERSION;
        diag_snapshot_.mode = "sandbox";
        diag_snapshot_.pipe = "\\\\.\\pipe\\caesium-workspace-7040";
        diag_snapshot_.init_error.clear();
        diag_snapshot_.uptime_ms = (1ULL * 3600 + 23 * 60 + 7) * 1000 + 400;
    }
    diag_refreshed_at_ = GetTickCount64() - 1400;
    diag_requested_at_ = GetTickCount64();
    // Session streak (0.76.0): a three-day run ending today so the capture
    // shows the "day 3" badge line.
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    const long long today = fx::epoch_day_from_systemtime(utc.wYear, utc.wMonth, utc.wDay);
    session_days_.clear();
    fx::session_days_record(session_days_, today - 2);
    fx::session_days_record(session_days_, today - 1);
    fx::session_days_record(session_days_, today);
    toasts_.clear();
    diag_open_ = true;
}

void App::preview_action_log() {
    format_preview_open_ = false;
    env_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    diag_open_ = false;
    settings_open_ = false;
    clear_session_banner();
    toasts_.clear();
    // A seeded session of recent events so the capture shows real rows.
    // Chronological order, oldest first: the ring keeps insertion order and
    // the viewer reverses it, so the stats span walks the same way the live
    // ring does.
    action_log_.clear();
    action_log_.push("12:02:31", "error", "run failed: attempt to index nil");
    action_log_.push("12:02:48", "warn", "core pipe timeout \xc2\xb7 retrying");
    action_log_.push("12:03:02", "success", "attached to pid 7040");
    action_log_.push("12:03:41", "info", "theme \xc2\xb7 carbon");
    action_log_.push("12:03:57", "success", "settings saved");
    action_log_.push("12:04:18", "update", "checked for updates");
    log_filter_[0] = '\0';
    // 0.71.0: the kind chips reset to all-on in a fresh viewer, but the
    // capture shows the filter at work — warn dimmed and its row hidden.
    log_chips_ = {};
    log_chips_.warn = false;
    // 0.68.0: the recent-toasts section under the rows shows what already
    // faded; seed it in capture order (oldest first) like the ring keeps it.
    toast_history_.clear();
    toast_history_.push("12:03:41", "success", "theme \xc2\xb7 carbon");
    toast_history_.push("12:04:02", "success", "attached to pid 7040");
    toast_history_.push("12:04:19", "error", "run failed: attempt to index nil");
    toast_history_.push("12:04:37", "info", "settings saved");
    log_open_ = true;
}

void App::preview_attach_wait(unsigned seconds) {
    format_preview_open_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    settings_open_ = false;
    clear_session_banner();
    toasts_.clear();
    attach_status_.clear();
    wait_started_ = 0;
    if (seconds < 45) {
        pending_core_pid_ = 7040;
        pending_core_at_ = GetTickCount64();
        preview_hold_pending_core_ = true;
        set_session_banner("waiting for core pipe · " + std::to_string(seconds) + " s of 45 s");
        toast("attached to pid 7040 · waiting for the core", fx::ToastKind::Info, 9000);
    } else {
        pending_core_pid_ = 0;
        preview_hold_pending_core_ = true;
        set_session_banner("core pipe timeout for pid 7040", true);
        toast("core did not open its pipe in 45 s; press attach again or use sandbox", fx::ToastKind::Error, 9000);
        attach_status_ = "core pipe timeout";
    }
}

void App::preview_preflight() {
    // 0.82.0: a Fishstrap copy in a loaded place, detected by its client log
    // while its window title still reads "Roblox". The target card and the
    // status bar print the loader, the signal and the pid.
    format_preview_open_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    settings_open_ = false;
    log_open_ = false;
    clear_session_banner();
    toasts_.clear();
    attach_status_.clear();
    wait_started_ = 0;
    pending_core_pid_ = 0;
    preview_saved_targets_ = targets_;
    preview_targets_frozen_ = true;
    targets_.clear();
    inject::Target target;
    target.pid = 4820;
    target.name = L"RobloxPlayerBeta.exe";
    target.path = L"C:\\Users\\Ezur\\AppData\\Local\\Fishstrap\\Versions\\version-abc\\RobloxPlayerBeta.exe";
    target.kind = inject::RobloxKind::Player;
    target.home = false;
    target.accessible = true;
    target.has_window = true;
    target.window_area = 1280LL * 720LL;
    target.window_title = L"Roblox";
    target.game_window = false;
    target.in_game_log = true;
    target.started_at = 133000000000000000ULL;
    target.bootstrapper = "fishstrap";
    targets_.push_back(target);
    selected_target_ = 0;
    // The compact layouts hide the sidebar, so the banner strip carries the
    // same preflight line the target card and the activity log print.
    set_session_banner(inject::preflight_line(targets_, false));
}

void App::preview_preflight_clear() {
    clear_session_banner();
    preview_targets_frozen_ = false;
    targets_ = preview_saved_targets_;
    preview_saved_targets_.clear();
    selected_target_ = 0;
    last_target_poll_ = 0;
}

void App::preview_update_gate() {
    // 0.80.0: the gate closed because a newer release is known. The chip in
    // the top bar turns amber (`update required`) and the updates panel opens
    // with the gate reason. The capture runs with the real version string, so
    // `latest` is picked above any 0.80.x build.
    format_preview_open_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    settings_open_ = false;
    log_open_ = false;
    clear_session_banner();
    toasts_.clear();
    UpdateSnapshot fake;
    fake.phase = UpdateSnapshot::Phase::Available;
    fake.installed = version();
    fake.latest = "0.80.1";
    fake.release_url = "https://github.com/ezurinho/caesium/releases/tag/v0.80.1";
    fake.notes = "0.80.1 \xe2\x80\x94 inject fix and editor polish\n- loads modules already in the target\n- faster attach on the home screen";
    fake.auto_check = true;
    fake.checked_at = "just now";
    updates_.preview(fake);
    last_update_check_at_ = static_cast<int64_t>(std::time(nullptr));
    updates_open_ = true;
}


void App::preview_wc_popover() {
    problems_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText("-- demo.lua: counted twice, once in the bar\nlocal runs = 0\nfor i = 1, 10 do\n    runs = runs + i\nend\nprint(runs)\n");
    sync_active_tab();
    wc_popover_open_ = true;  // the anchor is picked up from the segment on draw
    toasts_.clear();
}

void App::preview_encoding() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText(std::string("\xEF\xBB\xBF", 3) +
                   "-- demo.lua: bom + mixed line endings\r\nlocal count = 3\nprint(\"count\", count)\r\n");
    sync_active_tab();
    open_encoding();
    toasts_.clear();
}

bool App::preview_history() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    history_.clear();
    cae::txn::Entry a;
    a.op = "trim";
    a.label = "trim trailing whitespace";
    a.bytes_before = 4240;
    a.bytes_after = 4188;
    a.ms = 0.3;
    a.at = "12:04:02";
    cae::txn::add(history_, a);
    cae::txn::Entry b;
    b.op = "dedupe";
    b.label = "remove duplicate lines";
    b.bytes_before = 4188;
    b.bytes_after = 3901;
    b.ms = 0.6;
    b.at = "12:04:19";
    cae::txn::add(history_, b);
    cae::txn::Entry c;
    c.op = "sort_length";
    c.label = "sort lines by length";
    c.bytes_before = 3901;
    c.bytes_after = 3901;
    c.ms = 0.4;
    c.at = "12:04:27";
    cae::txn::add(history_, c);
    cae::txn::Entry d;
    d.op = "replace_all";
    d.label = "replace all";
    d.param = std::string("print") + '\x1f' + "warn" + '\x1f' + "0";
    d.bytes_before = 3901;
    d.bytes_after = 3928;
    d.ms = 1.1;
    d.at = "12:05:03";
    cae::txn::add(history_, d);
    cae::txn::Entry e;
    e.op = "line_crlf";
    e.label = "line endings: crlf";
    e.bytes_before = 3928;
    e.bytes_after = 3952;
    e.ms = 0.5;
    e.at = "12:05:20";
    cae::txn::add(history_, e);
    history_open_ = true;
    // Exercise the repeat action for real on the active tab: it must convert
    // the document and record a fresh entry with the measured size and time.
    const bool repeated = repeat_transform(history_.front());
    history_status_ = repeated && history_.size() == 6
                          ? "repeated · line endings: crlf · 6 conversions"
                          : "repeat failed";
    toasts_.clear();
    return repeated && history_.size() == 6;
}


void App::preview_queue() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    run_queue_ = cae::runqueue::Queue{};
    cae::runqueue::enqueue(run_queue_, "hello.lua", "hello.lua");
    cae::runqueue::enqueue(run_queue_, "tasks.lua", "tasks.lua");
    cae::runqueue::enqueue(run_queue_, "instance.lua", "instance.lua");
    cae::runqueue::start_next(run_queue_);
    cae::runqueue::finish_current(run_queue_, true);
    cae::runqueue::start_next(run_queue_);
}


// ---------------------------------------------------------------------------
// Frame

// Title-bar refresh: base title plus the compact uptime suffix from
// ui/title_uptime.hpp, at most every 30 s (the zero stamp means never run,
// so the first frame paints the suffix immediately).
void App::refresh_title_uptime() {
    if (!window_) return;
    const ULONGLONG now = GetTickCount64();
    if (title_uptime_at_ != 0 && now - title_uptime_at_ < 30000) return;
    title_uptime_at_ = now;
    // Session streak (0.76.0): " · day 3" rides after the uptime when the
    // streak is live. The day set already has today (recorded at load), so
    // the walk anchors on it.
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    const long long streak = fx::session_streak(
        session_days_, fx::epoch_day_from_systemtime(utc.wYear, utc.wMonth, utc.wDay));
    std::string title = "Caesium" + fx::title_uptime_suffix(now - process_start_tick_);
    const std::string badge = fx::session_streak_label(streak);
    if (!badge.empty()) title += " \xc2\xb7 " + badge;
    // Hub run counter (0.92.0): the "N runs" total rides after the day badge,
    // hidden on a fresh profile where nothing has run yet.
    const std::string runs = fx::hub_runs_label(hub_runs_total());
    if (!runs.empty()) title += " \xc2\xb7 " + runs;
    SetWindowTextW(window_, wide(title).c_str());
}

void App::frame() {
    if (!state_load_attempted_) load_state();
    // Overlay opacity: the alpha of everything the menu draws. ImGui multiplies
    // every colour by style.Alpha, so one write scales the whole overlay.
    ImGui::GetStyle().Alpha = fx::clamp_overlay_opacity(overlay_opacity_);
    // Keep the Roblox target list live: the player may be opened after the
    // workspace, so a one-time scan at startup would hide it forever.
    poll_targets();
    drain_actions();
    retry_pending_core();
    // Title-bar uptime: the window title gains "· up 1h 02m", refreshed every
    // 30 s so Alt-Tab and the taskbar read current without per-frame churn.
    refresh_title_uptime();
    // Keep the offsets line for the status bar fresh without opening the
    // Environment panel: ask the core for diagnostics every 5 s while
    // attached, every 2 s while the diagnostics panel is open.
    const ULONGLONG diag_period = diag_open_ ? 2000 : 5000;
    if (connected_.load() && GetTickCount64() - diag_requested_at_ > diag_period) {
        diag_requested_at_ = GetTickCount64();
        write_frame(proto::encode(proto::MessageType::Diagnose, ""));
    }
    // The explorer opened before the attach finished: ask for the tree as soon
    // as the core is connected.
    if (explorer_open_ && connected_.load() && explorer_requested_at_ == 0) request_explorer();
    if (queue_advance_pending_.exchange(false) && run_queue_.active) {
        const cae::runqueue::Job* done = cae::runqueue::current_job(run_queue_);
        const std::string done_name = done ? done->name : std::string();
        const std::string done_path = done ? done->path : std::string();
        const bool done_ok = last_exec_ok_.load();
        cae::runqueue::finish_current(run_queue_, done_ok);
        record_queue_finish(done_name, done_path, done_ok);
        if (cae::runqueue::start_next(run_queue_)) {
            queue_start_next();
        } else {
            queue_finish_notice();
        }
    }
    if (rgb_cycle_) {
        const float hue = rgb_hue_now(reduce_motion_);
        if (last_rgb_hue_ < 0.0f || std::fabs(hue - last_rgb_hue_) >= 0.5f) apply_current_theme();
    }
    if (!pending_drops_.empty()) {
        std::vector<std::wstring> drops;
        drops.swap(pending_drops_);
        for (const std::wstring& path : drops) {
            std::error_code code;
            if (std::filesystem::is_regular_file(std::filesystem::path(path), code)) open_path(path);
        }
    }
    if (palette_is_open_ && GetTickCount64() - palette_refreshed_at_ > 4000) palette_refresh();

    {
        const int64_t now = static_cast<int64_t>(std::time(nullptr));
        const bool focused = window_ && GetForegroundWindow() == window_;
        bool check = false;
        if (!update_started_) {
            update_started_ = true;
            check = true;
        } else if (!updates_.busy()) {
            // Periodic check every 10 minutes plus a throttled re-check when the
            // window regains focus; both go through the shared cache window.
            check = update_schedule::check_due(now, last_update_check_at_) ||
                    update_schedule::focus_due(update_focus_was_, focused, now, last_update_check_at_);
        }
        update_focus_was_ = focused;
        if (check) {
            last_update_check_at_ = now;
            updates_.check_background();
            log_action("update", "checked for updates");
        }
    }

    // Mandatory update, fully automatic: a newer release downloads and verifies
    // itself (SHA-256), installs over the running exe and relaunches Caesium.
    // Never in --render, never while attached to a live game.
    if (!render_mode_) {
        const UpdateSnapshot up = updates_.snapshot();
        if (up.phase == UpdateSnapshot::Phase::Available && !up.latest.empty() &&
            auto_update_latest_ != up.latest) {
            auto_update_latest_ = up.latest;
            push("app", "update v" + up.latest + " found: downloading and verifying automatically");
            toast("update v" + up.latest + " found \xc2\xb7 downloading now", fx::ToastKind::Info, 6000);
            updates_.download();
        }
        if (up.phase == UpdateSnapshot::Phase::Ready && !auto_update_applied_ && !connected_.load() &&
            !executing_.load()) {
            auto_update_applied_ = true;
            push("app", "update v" + up.latest + " verified (SHA-256): installing and restarting");
            apply_update();
            return;
        }
    }

    if (state_save_pending_ && GetTickCount64() - state_change_at_ > 800) save_state();

    // Script hub worker finished: take its results on the UI thread.
    if (hub_loading_ && hub_done_.load()) {
        if (hub_worker_.joinable()) hub_worker_.join();
        {
            std::lock_guard lock(hub_mutex_);
            hub_entries_ = std::move(hub_pending_);
            hub_status_ = std::move(hub_pending_status_);
        }
        hub_loading_ = false;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    draw_chrome();

    // Focus mode: while typing in the editor the banner strips stay but dim,
    // so a degraded-core warning is still faintly legible (ui/focus_mode.hpp).
    const float banner_alpha = fx::focus_chrome_alpha(focus_mode_, editor_focused_);

    // Degraded-core strip first so it pushes the whole body down instead of
    // covering the tab strip.
    if (banner_alpha < 1.0f) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, banner_alpha);
    draw_degraded_banner();
    if (banner_alpha < 1.0f) ImGui::PopStyleVar();

    if (!session_banner_.empty()) {
        const Theme& theme = active_theme_;
        const ImVec4 edge = color_of(theme, session_banner_error_ ? ThemeField::Danger : ThemeField::Warning);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::SurfaceRaised, 0.97f));
        ImGui::PushStyleColor(ImGuiCol_Border, edge);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 7));
        if (banner_alpha < 1.0f) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, banner_alpha);
        const float bw = std::min(620.0f, ImGui::GetWindowWidth() - 24.0f);
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - bw) * 0.5f);
        if (ImGui::BeginChild("##session-banner", ImVec2(bw, 34.0f), true,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
            ImGui::TextUnformatted(session_banner_.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        if (banner_alpha < 1.0f) ImGui::PopStyleVar();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }

    const ImVec2 content = ImGui::GetContentRegionAvail();
    const float bar = 30.0f;
    ImGui::BeginChild("##body", ImVec2(0, content.y - bar), false);
    if (!simple_mode_ && ImGui::GetWindowWidth() >= 760.0f) {
        draw_sidebar();
        ImGui::SameLine(0, 0);
    }
    ImGui::BeginChild("##workspace", ImVec2(0, 0), false);
    draw_tab_strip();
    draw_workspace();
    ImGui::EndChild();
    ImGui::EndChild();

    draw_status_bar();
    ImGui::End();

    // Dim the workspace behind any open modal or floating panel so the front
    // surface reads first. The settings popup brings its own dim. A separate
    // input-less window sits above the root and its child windows and below
    // every modal drawn after it.
    const bool any_modal = updates_open_ || env_open_ || diag_open_ || log_open_ || hub_open_ ||
                           explorer_open_ || problems_open_ || rename_open_ || palette_is_open_ ||
                           command_open_ || complete_open_ || goto_open_ || tab_search_open_ ||
                           tab_replace_preview_open_ ||
                           presets_open_ || history_open_ || stats_open_ || colors_open_ ||
                           references_open_ || symbol_rename_open_ || encoding_open_ ||
                           format_preview_open_ || replace_preview_open_ ||
                           queue_history_open_ || workspace_symbols_open_ || call_hierarchy_open_ ||
                           type_defs_open_ || require_links_open_ || todos_open_ || agent_open_ ||
                           shortcuts_open_ || tips_open_;
    if (any_modal) {
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.59f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("##modal-dim", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs |
                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
    }

    draw_settings_modal();
    draw_theme_panel();
    draw_updates_modal();
    draw_env_modal();
    draw_diag_modal();
    draw_log_modal();
    draw_hub_modal();  // 0.66.0: the hub window was defined but never called
    draw_explorer_modal();
    draw_problems_modal();
    draw_rename_modal();
    draw_palette();
    draw_command_palette();
    draw_complete();
    draw_goto();
    draw_tab_search();
    draw_tab_replace_preview_modal();
    draw_presets_modal();
    draw_history_modal();
    draw_stats_modal();
    draw_colors_modal();
    draw_references_modal();
    draw_symbol_rename_modal();
    draw_workspace_symbols_modal();
    draw_call_hierarchy_modal();
    draw_type_defs_modal();
    draw_require_links_modal();
    draw_todos_modal();
    draw_agent_modal();
    draw_encoding_modal();
    draw_format_modal();
    draw_replace_preview_modal();
    draw_queue_history_modal();
    draw_shortcuts_modal();
    draw_tips_modal();
    draw_toasts();
    apply_window_opacity();

    // Shortcuts are raw key state so the editor cannot swallow them. The
    // shifted chords are tested first so Ctrl+Shift+S never also saves.
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) shortcuts_open_ = !shortcuts_open_;
    if (shortcuts_open_) {
        // The shortcuts sheet owns the keyboard while it is visible.
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) shortcuts_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (command_open_) {
        // The Ctrl+K command palette owns the keyboard while it is visible.
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (palette_is_open_) {
        // The palette owns the keyboard while it is visible.
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (complete_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            complete_open_ = false;
            ImGui::SetWindowFocus("##text");
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (goto_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) goto_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (references_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) references_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (symbol_rename_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) symbol_rename_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (workspace_symbols_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) workspace_symbols_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (call_hierarchy_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) call_hierarchy_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (type_defs_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) type_defs_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (require_links_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) require_links_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (todos_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) todos_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (agent_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) agent_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (tab_search_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) tab_search_open_ = false;
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
        return;
    }
    if (presets_open_) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) presets_open_ = false;
        return;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space)) complete_open_at_cursor();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) attach_sandbox();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_R)) toggle_rgb_cycle();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_F)) toggle_focus_mode();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_R)) attach_roblox();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_T)) cycle_accent_preset();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_T)) cycle_theme();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_N)) new_tab();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_K)) command_open();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_P)) palette_open();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Tab)) cycle_tab(-1);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Tab)) cycle_tab(1);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_W)) close_tab(tabs_.active_index());
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_T)) reopen_closed_tab();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_O)) reopen_closed_file();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_D)) duplicate_tab();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_W)) toggle_word_wrap();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_M)) toggle_minimap();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_S)) save_script(true);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) save_script(false);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_F)) open_tab_search();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_H)) open_tab_replace();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)) {
        find_open_ = true;
        find_focus_ = true;
        replace_focus_ = false;
        find_status_.clear();
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_H)) {
        find_open_ = true;
        replace_focus_ = true;
        find_focus_ = false;
        find_status_.clear();
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_G)) open_goto();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F2)) toggle_bookmark();
    if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) bookmark_step(ImGui::GetIO().KeyShift ? -1 : 1);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_O)) open_outline();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P)) open_workspace_symbols();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiMod_Alt | ImGuiKey_H)) open_call_hierarchy();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_M)) toggle_problems();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_U)) caseops_current(caseops::Mode::Upper);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_L)) caseops_current(caseops::Mode::Lower);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_I)) caseops_current(caseops::Mode::Invert);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiMod_Alt | ImGuiKey_F)) open_format_preview();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicate_current_line();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Slash)) toggle_comment_current();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_B)) goto_matching_bracket();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_UpArrow)) move_lines_current(-1);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_DownArrow)) move_lines_current(1);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_RightBracket)) indent_current(false);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_LeftBracket)) indent_current(true);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Equal) ||
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_KeypadAdd)) {
        zoom_font_ladder(1);
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Minus) ||
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_KeypadSubtract)) {
        zoom_font_ladder(-1);
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_0)) reset_font();
    if (ImGui::IsKeyPressed(ImGuiKey_F3, false)) find_next(!ImGui::GetIO().KeyShift);
    if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) problem_step(!ImGui::GetIO().KeyShift);
    if (ImGui::IsKeyPressed(ImGuiKey_F12, false)) {
        if (ImGui::GetIO().KeyAlt) {
            goto_type_definition();
        } else if (ImGui::GetIO().KeyShift) {
            find_references();
        } else if (ImGui::GetIO().KeyCtrl) {
            open_symbol_rename();
        } else {
            goto_declaration();
        }
    }
    if (find_open_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) find_open_ = false;
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
}


// ---------------------------------------------------------------------------
// Environment panel, script hub and workspace rename

void App::draw_env_modal() {
    if (!env_open_) return;
    const Theme& theme = active_theme_;
    if (connected_.load() && !env_requested_) {
        env_requested_ = true;
        if (!write_frame(proto::encode(proto::MessageType::Diagnose, ""))) env_requested_ = false;
    }
    const ModalSpec spec{"##environment", "Environment", "executor functions the core reports", 540.0f, 520.0f,
                         &env_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (!connected_.load()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
        ImGui::TextWrapped("Attach a target first");
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        ImGui::TextWrapped("the environment lists what the core's executor table provides");
        ImGui::PopStyleColor();
        modal_footer_hint(theme, "Esc closes · attach Roblox or the sandbox to probe");
        end_modal();
        return;
    }
    std::vector<std::string> api;
    std::vector<std::string> missing;
    std::string identity;
    {
        std::lock_guard lock(console_mutex_);
        api = env_api_;
        missing = env_missing_;
        identity = env_identity_;
    }
    if (api.empty() && missing.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + avail * 0.5f, c.y + 120.0f), avail, "probing the executor table…",
                 "waiting for the core reply");
        modal_footer_hint(theme, "Esc closes");
        end_modal();
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
    ImGui::Text("%d of %d executor functions available%s%s", static_cast<int>(api.size()),
                static_cast<int>(api.size() + missing.size()),
                identity.empty() ? "" : " · identity ", identity.c_str());
    ImGui::PopStyleColor();
    {
        const sunc::Coverage coverage = sunc::coverage(api);
        ImGui::PushStyleColor(ImGuiCol_Text,
                              coverage.present == coverage.total ? color_of(theme, ThemeField::Success)
                                                                 : color_of(theme, ThemeField::TextDim));
        ImGui::TextWrapped("%s", sunc::line(coverage).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::TextWrapped("green = ready · red = missing (a script that calls it fails)");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##envlist", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto draw_row = [&](const std::string& name, bool ok) {
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        const ImU32 ink = ok ? theme.color(ThemeField::Success) : theme.color(ThemeField::Danger);
        dl->AddCircleFilled(ImVec2(rp.x + 8.0f, rp.y + 13.0f), 3.5f, ink, 12);
        const std::string shown = ellipsize_text(name, row_w - 110.0f, false);
        dl->AddText(ImVec2(rp.x + 20.0f, rp.y + 4.0f),
                    ok ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::Text), shown.c_str());
        const char* tag = ok ? "ok" : "missing";
        const float tw = ImGui::CalcTextSize(tag).x;
        dl->AddText(ImVec2(rp.x + row_w - tw - 6.0f, rp.y + 4.0f), ink, tag);
        dl->AddRectFilled(ImVec2(rp.x, rp.y + 26.0f), ImVec2(rp.x + row_w, rp.y + 27.0f),
                          theme.color(ThemeField::Border));
        ImGui::Dummy(ImVec2(row_w, 27.0f));
    };
    for (const auto& name : missing) draw_row(name, false);
    for (const auto& name : api) draw_row(name, true);
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · a missing function fails when called");
    end_modal();
}


// Live diagnostics panel: the attached core's diagnostics reply as key-value
// rows (pid, uptime, mode, version, init state, init error, pipe), refreshed
// every 2 s while the panel is open plus a manual refresh button and a muted
// "last refresh" line. Not attached, the panel says so instead of stale data.
void App::draw_diag_modal() {
    if (!diag_open_) return;
    const Theme& theme = active_theme_;
    if (connected_.load() && GetTickCount64() - diag_requested_at_ > 2000) {
        diag_requested_at_ = GetTickCount64();
        write_frame(proto::encode(proto::MessageType::Diagnose, ""));
    }
    const ModalSpec spec{"##diagnostics", "Diagnostics", "live state of the core", 500.0f, 440.0f, &diag_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (!connected_.load()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
        ImGui::TextWrapped("Attach a target first");
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        ImGui::TextWrapped("the panel shows the core's live diagnostics");
        ImGui::PopStyleColor();
        modal_footer_hint(theme, "Esc closes · attach Roblox or the sandbox to read diagnostics");
        end_modal();
        return;
    }
    fx::DiagSnapshot snapshot;
    {
        std::lock_guard lock(console_mutex_);
        snapshot = diag_snapshot_;
    }
    if (!snapshot.has_data) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + avail * 0.5f, c.y + 120.0f), avail,
                 "waiting for the first diagnostics reply...", "the core answers every couple of seconds");
        modal_footer_hint(theme, "Esc closes");
        end_modal();
        return;
    }
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    ImGui::BeginChild("##diagrows", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const auto& [key, value] : fx::diagnostics_rows(snapshot)) {
        const bool degraded = key == "init error";
        if (degraded) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
            ImGui::TextUnformatted(key.c_str());
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextWrapped("%s", value.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
        } else {
            const ImVec2 rp = ImGui::GetCursorScreenPos();
            dl->AddText(ImVec2(rp.x + 4.0f, rp.y + 5.0f), theme.color(ThemeField::TextDim), key.c_str());
            const std::string shown = ellipsize_text(value, row_w - 150.0f, false);
            dl->AddText(ImVec2(rp.x + 140.0f, rp.y + 5.0f), theme.color(ThemeField::Text), shown.c_str());
            dl->AddRectFilled(ImVec2(rp.x, rp.y + 28.0f), ImVec2(rp.x + row_w, rp.y + 29.0f),
                              theme.color(ThemeField::Border));
            ImGui::Dummy(ImVec2(row_w, 29.0f));
        }
    }
    // Session streak: the same "day N" badge the title bar carries, computed
    // from the recorded day set.
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    const long long streak = fx::session_streak(
        session_days_, fx::epoch_day_from_systemtime(utc.wYear, utc.wMonth, utc.wDay));
    const std::string badge = fx::session_streak_label(streak);
    const std::string runs = fx::hub_runs_label(hub_runs_total());
    if (!badge.empty() || !runs.empty()) {
        std::string line = "session streak";
        if (!badge.empty()) line += " · " + badge;
        if (!runs.empty()) line += " · " + runs;
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    {
        std::lock_guard lock(console_mutex_);
        const bool has = diag_snapshot_.has_data;
        const ULONGLONG age = has ? GetTickCount64() - diag_refreshed_at_ : 0;
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(fx::diagnostics_refresh_line(has, age).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::SameLine(avail - 96.0f);
    if (ui_button(theme, "##diag-refresh", "refresh now", 96.0f, 30.0f, 0, false, reduce_motion_)) {
        diag_requested_at_ = 0;
    }
    modal_footer_hint(theme, "Esc closes · refresh asks the core again");
    end_modal();
}

void App::draw_log_modal() {
    if (!log_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##activity", "Activity log", "events and toasts from this session", 620.0f, 560.0f,
                         &log_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    // Kind filter chips: a lit chip shows its kind, a dim one hides it.
    auto chip = [&](const char* id, const char* label, bool& on, ThemeField tint) {
        ImGui::PushID(id);
        const float w = ImGui::CalcTextSize(label).x + 26.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##chip", ImVec2(w, 28.0f));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) on = !on;
        const float e = ui_hover(hovered, reduce_motion_);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 28.0f),
                          on ? with_alpha(theme.color(tint), 0.14f + 0.08f * e)
                             : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f + 0.45f * e),
                          14.0f);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + 28.0f),
                    on ? with_alpha(theme.color(tint), 0.55f) : with_alpha(theme.color(ThemeField::Border), 0.9f),
                    14.0f);
        const float tw = ImGui::CalcTextSize(label).x;
        dl->AddText(ImVec2(pos.x + (w - tw) * 0.5f, pos.y + 5.0f),
                    on ? theme.color(tint) : theme.color(ThemeField::TextFaint), label);
        ImGui::PopID();
    };
    chip("info", "info", log_chips_.info, ThemeField::Accent);
    ImGui::SameLine(0.0f, 6.0f);
    chip("warn", "warn", log_chips_.warn, ThemeField::Warning);
    ImGui::SameLine(0.0f, 6.0f);
    chip("error", "error", log_chips_.error, ThemeField::Danger);
    ImGui::Dummy(ImVec2(avail, 2.0f));
    ImGui::SetNextItemWidth(avail);
    ImGui::InputTextWithHint("##logfilter", "filter events...", log_filter_, sizeof(log_filter_));
    draw_focus_ring(theme, ImGui::IsItemActive());
    ImGui::Dummy(ImVec2(avail, 2.0f));

    // Newest first, then filtered with the palette scoring over kind and text
    // (the time is the detail column), then the kind chips keep only the
    // groups whose chip is still lit.
    std::vector<fx::ActionLogEntry> rows = action_log_.snapshot();
    const std::string stats_line = fx::session_stats_line(rows);
    std::reverse(rows.begin(), rows.end());
    const std::vector<int> visible = fx::log_kind_filter(
        rows, fx::action_log_visible(rows, log_filter_, static_cast<int>(rows.size())), log_chips_);

    const float events_h = std::max(70.0f, ImGui::GetContentRegionAvail().y - 214.0f);
    ImGui::BeginChild("##logrows", ImVec2(avail, events_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (visible.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 60.0f), row_w, "nothing matches the filters",
                 "clear the search or turn a chip back on");
    }
    for (int index : visible) {
        const fx::ActionLogEntry& row = rows[static_cast<size_t>(index)];
        const ThemeField tint = row.kind == "success" ? ThemeField::Success
                                : row.kind == "error" ? ThemeField::Danger
                                : row.kind == "warn"  ? ThemeField::Warning
                                : row.kind == "update" ? ThemeField::Accent
                                                       : ThemeField::TextDim;
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(rp.x + 4.0f, rp.y + 3.0f), theme.color(ThemeField::TextFaint), row.time.c_str());
        dl->AddText(ImVec2(rp.x + 76.0f, rp.y + 3.0f), theme.color(tint), row.kind.c_str());
        const std::string shown = ellipsize_text(shown_text(row.text), row_w - 146.0f, false);
        dl->AddText(ImVec2(rp.x + 140.0f, rp.y + 3.0f), theme.color(ThemeField::Text), shown.c_str());
        ImGui::Dummy(ImVec2(row_w, 24.0f));
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));

    // Recent toasts: the last faded toasts, newest first, so a message that
    // scrolled off the corner can still be read.
    std::vector<fx::ToastHistoryEntry> faded = toast_history_.snapshot();
    std::reverse(faded.begin(), faded.end());
    {
        if (bold) ImGui::PushFont(bold, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::Text("Recent toasts (%d)", static_cast<int>(faded.size()));
        ImGui::PopStyleColor();
        if (bold) ImGui::PopFont();
        ImGui::SameLine(avail - 64.0f);
        if (ui_button(theme, "##toast-clear", "clear", 64.0f, 24.0f, 2, faded.empty(), reduce_motion_)) {
            toast_history_.clear();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("forget the shown toasts");
    }
    ImGui::BeginChild("##toasthistory", ImVec2(avail, 90.0f), false);
    for (const fx::ToastHistoryEntry& row : faded) {
        const ThemeField tint = row.kind == "success" ? ThemeField::Success
                                : row.kind == "error" ? ThemeField::Danger
                                                      : ThemeField::Accent;
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(rp.x + 4.0f, rp.y + 3.0f), theme.color(ThemeField::TextFaint), row.time.c_str());
        dl->AddText(ImVec2(rp.x + 76.0f, rp.y + 3.0f), theme.color(tint), row.kind.c_str());
        const std::string shown = ellipsize_text(row.text, row_w - 146.0f, false);
        dl->AddText(ImVec2(rp.x + 140.0f, rp.y + 3.0f), theme.color(ThemeField::TextDim), shown.c_str());
        ImGui::Dummy(ImVec2(row_w, 24.0f));
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));

    // Bottom row: stats on the left, actions on the right.
    const float buttons_w = 72.0f + 6.0f + 64.0f + 6.0f + 64.0f;
    std::string footer = stats_line;
    if (log_filter_[0] != '\0' || visible.size() != rows.size()) {
        footer += " · ";
        footer += visible.empty() ? "nothing matches the filter"
                                  : std::to_string(visible.size()) + " shown";
    }
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(ellipsize_text(footer, std::max(60.0f, avail - buttons_w - 12.0f), false).c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine(avail - buttons_w);
    if (ui_button(theme, "##log-summary", "summary", 72.0f, 30.0f, 0, false, reduce_motion_)) copy_session_summary();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("copy the session summary as json");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##log-copy", "copy", 64.0f, 30.0f, 0, false, reduce_motion_)) {
        std::vector<fx::ActionLogEntry> copy_rows = rows;
        if (streamer_mode_) {
            for (fx::ActionLogEntry& entry : copy_rows) entry.text = shown_text(entry.text);
        }
        ImGui::SetClipboardText(fx::action_log_copy_text(copy_rows, visible).c_str());
        toast("copied " + std::to_string(visible.size()) + " log lines", fx::ToastKind::Success);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("copy the shown events");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##log-clear", "clear", 64.0f, 30.0f, 3, false, reduce_motion_)) {
        action_log_.clear();
        log_action("info", "activity log cleared");
    }
    modal_footer_hint(theme, "Esc closes · chips and the search narrow the list");
    end_modal();
}


void App::open_explorer() {
    explorer_open_ = true;
    explorer_filter_[0] = '\0';
    explorer_selected_ = 0;
    explorer_status_ = connected_.load() ? "asking the core..." : "not attached \xc2\xb7 open Roblox and attach to browse";
    request_explorer();
    toasts_.clear();
}

void App::request_explorer() {
    if (!connected_.load()) {
        explorer_status_ = "not attached \xc2\xb7 open Roblox and attach to browse";
        return;
    }
    if (!write_frame(proto::encode(proto::MessageType::Explorer, ""))) {
        explorer_status_ = "could not ask the core";
        return;
    }
    explorer_requested_at_ = GetTickCount64();
}

void App::preview_explorer() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    problems_open_ = false;
    explorer_nodes_ = {
        {0, "DataModel", "game", "game", true},
        {1, "Workspace", "Workspace", "game:GetService(\"Workspace\")", true},
        {2, "Model", "Map", "game:GetService(\"Workspace\").Map", false},
        {2, "RemoteEvent", "Hit", "game:GetService(\"Workspace\").Hit", false},
        {1, "Players", "Players", "game:GetService(\"Players\")", true},
        {2, "Player", "Ezur", "game:GetService(\"Players\").Ezur", false},
        {3, "Part", "HumanoidRootPart", "game:GetService(\"Players\").Ezur.Character.HumanoidRootPart", false},
        {1, "ReplicatedStorage", "ReplicatedStorage", "game:GetService(\"ReplicatedStorage\")", true},
        {2, "RemoteFunction", "Fire", "game:GetService(\"ReplicatedStorage\").Fire", false},
        {2, "ModuleScript", "Config", "game:GetService(\"ReplicatedStorage\").Config", false},
        {1, "Lighting", "Lighting", "game:GetService(\"Lighting\")", true},
        {1, "StarterGui", "StarterGui", "game:GetService(\"StarterGui\")", true},
    };
    explorer_selected_ = 6;
    explorer_filter_[0] = '\0';
    explorer_status_ = "live \xc2\xb7 12 instances \xc2\xb7 5 services";
    explorer_requested_at_ = GetTickCount64();
    explorer_open_ = true;
    toasts_.clear();
}

void App::preview_explorer_filter() {
    preview_explorer();
    std::snprintf(explorer_filter_, sizeof(explorer_filter_), "remote");
    explorer_selected_ = 0;
}

void App::preview_problems() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local radius = 8\n"
            "local spare = 3\n"
            "local function scan(part)\n"
            "    local hits = 0\n"
            "    wait(0.5)\n"
            "    return hits\n"
            "    print(\"never runs\")\n"
            "end\n"
            "print(scan(nil), radius)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(4, 4));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        console_.push_back({"error", "script.lua:9: attempt to index nil with 'Character'", "12:04:12"});
        console_.push_back({"warn", "lint: line 5: wait() is deprecated; use task.wait()", "12:04:12"});
        console_.push_back({"error", "game.lua:12: HttpPost is not available in this core", "12:04:13"});
        warn_count_ = 1;
        error_count_ = 2;
    }
    problems_sig_ = 0;
    problems_open_ = true;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_problems_errors() {
    preview_problems();
    problems_filter_ = 1;
}

void App::preview_underlines() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local radius = 8\n"
            "local spare = 3\n"
            "local function scan(part)\n"
            "    local hits = 0\n"
            "    wait(0.5)\n"
            "    return hits\n"
            "    print(\"never runs\")\n"
            "end\n"
            "print(scan(nil), radius)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(4, 4));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_hash_tab_ = -2;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_lints() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local score = 1\n"
            "local score = 2\n"
            "local a, b, c = 1, 2\n"
            "if score == 1 then\n"
            "    print(\"one\")\n"
            "elseif score == 1 then\n"
            "    print(\"again\")\n"
            "end\n"
            "local pick = a and false or b\n"
            "for i = 10, 1 do\n"
            "    print(i)\n"
            "end\n"
            "if not a == b then\n"
            "    print(\"bad\")\n"
            "end\n"
            "print(score, c, pick)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(1, 6));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_open_ = true;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_hover() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        const std::string script =
            "--- Returns the distance between two points.\n"
            "--- Used by the scan loop.\n"
            "local function distance(a, b)\n"
            "    return math.abs(a - b)\n"
            "end\n"
            "\n"
            "--[[ The radius of the scan circle. ]]\n"
            "local radius = 8\n"
            "local hits = distance(radius, 2)\n"
            "print(hits)\n";
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(8, 13));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
        const size_t at = script.find("distance(radius");
        hover_force_offset_ = at == std::string::npos ? -1 : static_cast<int>(at + 2);
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_hash_tab_ = -2;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_api_hover() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        const std::string script =
            "local part = Instance.new(\"Part\")\n"
            "part.Anchored = true\n"
            "part.Mass = 10\n"
            "local mass = part.Mass\n"
            "local style = Enum.Technology.Legacy\n"
            "print(mass, style)\n";
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(3, 19));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
        const size_t at = script.find("part.Mass\n");
        hover_force_offset_ = at == std::string::npos ? -1 : static_cast<int>(at + 6);
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_hash_tab_ = -2;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_sticky() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    hover_force_offset_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        std::string script =
            "local function scan(parts)\n"
            "    local hits = 0\n"
            "    for _, part in ipairs(parts) do\n"
            "        if part:IsA(\"Part\") then\n";
        for (int i = 1; i <= 48; ++i) {
            script += "            hits = hits + " + std::to_string(i) + "\n";
        }
        script += "            print(part.Name, hits)\n"
                  "        end\n"
                  "    end\n"
                  "    return hits\n"
                  "end\n"
                  "print(scan({}))\n";
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(50, 12));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_hash_tab_ = -2;
    rebuild_problems();
    toasts_.clear();
}

void App::preview_references() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    symbol_rename_open_ = false;
    references_open_ = false;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local function greet(name)\n"
            "    local text = \"hello \" .. name\n"
            "    print(text)\n"
            "    return text\n"
            "end\n"
            "greet(\"world\")\n");
        editor.SetCursorPosition(TextEditor::Coordinates(1, 10));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "greet.lua";
        sync_active_tab();
    }
    toasts_.clear();
    find_references();
    toasts_.clear();
}

void App::preview_symbol_rename() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    colors_open_ = false;
    goto_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local function greet(name)\n"
            "    local text = \"hello \" .. name\n"
            "    print(text)\n"
            "    return text\n"
            "end\n"
            "greet(\"world\")\n");
        editor.SetCursorPosition(TextEditor::Coordinates(1, 10));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "greet.lua";
        sync_active_tab();
    }
    toasts_.clear();
    open_symbol_rename();
    symbol_rename_focus_ = false;
    symbol_rename_buffer_ = "label";
    toasts_.clear();
}

void App::preview_replace_tabs() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    tab_replace_preview_open_ = false;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local function warn_player(name)\n"
            "    warn(\"slow down, \" .. name)\n"
            "end\n"
            "warn_player(\"ana\")\n");
        editor.SetCursorPosition(TextEditor::Coordinates(1, 4));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "warn.lua";
        sync_active_tab();
    }
    if (tabs_.count() > 1 && editors_.size() > 1) {
        const int other = index == 0 ? 1 : 0;
        TextEditor& editor = editor_at(other);
        editor.SetText(
            "local ok, err = pcall(function()\n"
            "    warn(\"retry\")\n"
            "end)\n"
            "print(ok, err)\n");
        tabs_.items()[static_cast<size_t>(other)].name = "retry.lua";
        tabs_.items()[static_cast<size_t>(other)].text = normalize_text(editor.GetText());
        tabs_.items()[static_cast<size_t>(other)].dirty = true;
    }
    tab_search_open_ = true;
    tab_search_focus_ = false;
    tab_search_match_case_ = false;
    tab_search_whole_word_ = false;
    tab_search_regex_ = false;
    tab_search_query_ = "warn";
    tab_search_replace_ = "log";
    tab_search_selected_ = 0;
    refresh_tab_search();
    toasts_.clear();
}

void App::preview_replace_tabs_preview() {
    preview_replace_tabs();
    open_tab_replace_preview();
    toasts_.clear();
}

void App::preview_fixall() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    tab_replace_preview_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    // Keep only the active tab so the Problems view lists just this script.
    while (tabs_.count() > 1) {
        const int active = tabs_.active_index();
        close_tab(active == 0 ? 1 : 0);
    }
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local spare = 1\n"
            "local M = require(script.Parent.M)\n"
            "local _ = 1\n"
            "wait(0.5)\n"
            "local ok = not a == b\n"
            "local same = a == b == c\n"
            "print(ok, same, _)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(4, 4));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
    }
    problems_sig_ = 0;
    problems_open_ = true;
    rebuild_problems();
    toasts_.clear();
}

void App::open_problems() {
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    sync_active_tab();
    problems_sig_ = 0;
    problems_cursor_ = -1;
    problems_open_ = true;
    rebuild_problems();
    toasts_.clear();
}

void App::toggle_problems() {
    if (problems_open_) {
        problems_open_ = false;
        return;
    }
    open_problems();
}

void App::rebuild_problems() {
    std::vector<fx::ProblemTab> tab_rows;
    tab_rows.reserve(tabs_.count());
    size_t sig = tabs_.count() * 131 + 7;
    const int active = tabs_.active_index();
    for (const EditorTab& tab : tabs_.items()) {
        tab_rows.push_back({tab.name, tab.text});
        sig = sig * 131 + tab.text.size() + tab.name.size();
    }
    std::vector<fx::ProblemRow> editor_rows;
    live_diag_rows_.clear();
    for (size_t i = 0; i < tab_rows.size(); ++i) {
        std::vector<fx::ProblemRow> rows = fx::editor_problems({tab_rows[i]});
        if (static_cast<int>(i) == active) live_diag_rows_ = rows;
        editor_rows.insert(editor_rows.end(), rows.begin(), rows.end());
    }
    std::vector<fx::ProblemLogLine> log_rows;
    {
        std::lock_guard lock(console_mutex_);
        sig = sig * 131 + console_.size();
        log_rows.reserve(console_.size());
        for (const auto& line : console_) log_rows.push_back({line.level, line.text, line.time});
    }
    sig = sig * 131 + problems_active_hash_ + static_cast<size_t>(active + 1);
    problems_sig_ = sig;
    problems_rows_ = fx::merge_problems(std::move(editor_rows), fx::output_problems(log_rows));
    fx::sort_problems(problems_rows_);
    if (problems_cursor_ >= static_cast<int>(problems_rows_.size())) problems_cursor_ = -1;
}

void App::problem_step(bool forward) {
    sync_active_tab();
    rebuild_problems();
    const int count = static_cast<int>(problems_rows_.size());
    const int target = fx::step_problem_index(count, problems_cursor_, forward);
    if (target < 0) {
        toast("no problems to jump to");
        return;
    }
    problems_cursor_ = target;
    const fx::ProblemRow& row = problems_rows_[static_cast<size_t>(target)];
    std::vector<std::string> titles;
    titles.reserve(tabs_.count());
    for (const EditorTab& tab : tabs_.items()) titles.push_back(tab.name);
    const int tab_index = fx::tab_index_for_file(row.file, titles, tabs_.active_index());
    if (row.line > 0 && tab_index >= 0) jump_to_line_in_tab(tab_index, row.line - 1);
    const std::string where = fx::problem_location(row);
    toast("problem " + std::to_string(target + 1) + " of " + std::to_string(count) +
          (where.empty() ? std::string() : std::string(" \xc2\xb7 ") + where));
}


void App::draw_explorer_modal() {
    if (!explorer_open_) return;
    const Theme& theme = active_theme_;
    std::string filter = explorer_filter_;
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    int visible_count = 0;
    for (const auto& node : explorer_nodes_) {
        if (filter.empty()) {
            ++visible_count;
            continue;
        }
        std::string hay = node.cls + " " + node.name + " " + node.path;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (hay.find(filter) != std::string::npos) ++visible_count;
    }
    std::string subtitle = explorer_status_.empty() ? "browse the live instance tree" : explorer_status_;
    if (!filter.empty()) {
        subtitle += " \xc2\xb7 " + std::to_string(visible_count) +
                    (visible_count == 1 ? " match" : " matches");
    }
    const ModalSpec spec{"##explorer", "Instance explorer", subtitle.c_str(), 580.0f, 540.0f, &explorer_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const bool narrow = avail < 480.0f;
    auto do_insert = [&]() {
        if (explorer_selected_ < 0 || explorer_selected_ >= static_cast<int>(explorer_nodes_.size())) return;
        const std::string path = explorer_nodes_[static_cast<size_t>(explorer_selected_)].path;
        const int index = tabs_.active_index();
        if (index >= 0 && index < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(index);
            const std::string text = editor.GetText();
            const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
            editor.SetText(text.substr(0, cursor) + path + text.substr(cursor));
            editor.SetCursorPosition(coordinates_for_offset(editor.GetText(), cursor + path.size()));
            sync_active_tab();
            touch_state();
            push("app", "inserted " + path);
        } else {
            ImGui::SetClipboardText(path.c_str());
            push("app", "no open tab: path copied to clipboard");
        }
    };
    if (!narrow) {
        ImGui::SetNextItemWidth(avail - 170.0f);
        ImGui::InputTextWithHint("##ex-filter", "filter by class, name or path", explorer_filter_,
                                 sizeof(explorer_filter_));
        draw_focus_ring(theme, ImGui::IsItemActive());
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-refresh", "refresh", 78.0f, 30.0f, 0, false, reduce_motion_)) {
            request_explorer();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-insert", "insert", 78.0f, 30.0f, 1, false, reduce_motion_)) do_insert();
    } else {
        ImGui::SetNextItemWidth(avail);
        ImGui::InputTextWithHint("##ex-filter", "filter by class, name or path", explorer_filter_,
                                 sizeof(explorer_filter_));
        draw_focus_ring(theme, ImGui::IsItemActive());
        ImGui::Dummy(ImVec2(avail, 2.0f));
        if (ui_button(theme, "##ex-refresh", "refresh", 84.0f, 30.0f, 0, false, reduce_motion_)) {
            request_explorer();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-insert", "insert", 84.0f, 30.0f, 1, false, reduce_motion_)) do_insert();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##ex-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (explorer_nodes_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no instances yet",
                 "attach to Roblox to list services and their children");
    } else if (visible_count == 0) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no matches",
                 "try another class, name or path");
    }
    for (int i = 0; i < static_cast<int>(explorer_nodes_.size()); ++i) {
        const auto& node = explorer_nodes_[static_cast<size_t>(i)];
        if (!filter.empty()) {
            std::string hay = node.cls + " " + node.name + " " + node.path;
            for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (hay.find(filter) == std::string::npos) continue;
        }
        ImGui::PushID(9000 + i);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float row_h = 28.0f;
        ImGui::InvisibleButton("##row", ImVec2(row_w, row_h));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) explorer_selected_ = i;
        if (hovered) ImGui::SetTooltip("%s", node.path.c_str());
        const bool sel = explorer_selected_ == i;
        if (sel) {
            dl->AddRectFilled(pos, ImVec2(pos.x + row_w, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::Accent), 0.14f), 8.0f);
            dl->AddRectFilled(ImVec2(pos.x, pos.y + 6.0f), ImVec2(pos.x + 3.0f, pos.y + row_h - 6.0f),
                              theme.color(ThemeField::Accent), 1.5f);
        } else if (hovered) {
            dl->AddRectFilled(pos, ImVec2(pos.x + row_w, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
        }
        const float indent = 12.0f + static_cast<float>(node.depth) * 16.0f;
        const ImU32 ink = node.service ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextDim);
        if (node.service) {
            dl->AddRectFilled(ImVec2(pos.x + indent, pos.y + 9.0f),
                              ImVec2(pos.x + indent + 9.0f, pos.y + 18.0f), ink, 2.0f);
        } else {
            dl->AddCircle(ImVec2(pos.x + indent + 4.5f, pos.y + 13.5f), 4.0f, ink, 12, 1.4f);
        }
        dl->AddText(ImVec2(pos.x + indent + 16.0f, pos.y + 5.0f),
                    sel ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim), node.name.c_str());
        const float nw = ImGui::CalcTextSize(node.name.c_str()).x;
        dl->AddText(ImVec2(pos.x + indent + 24.0f + nw, pos.y + 5.0f), theme.color(ThemeField::TextFaint),
                    node.cls.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · click a row to select it · insert writes the path at the cursor");
    end_modal();
}

void App::draw_problems_modal() {
    if (!problems_open_) return;
    const Theme& theme = active_theme_;
    {
        size_t live_sig = tabs_.count() * 131 + 7;
        for (const EditorTab& tab : tabs_.items()) live_sig = live_sig * 131 + tab.text.size() + tab.name.size();
        {
            std::lock_guard lock(console_mutex_);
            live_sig = live_sig * 131 + console_.size();
        }
        live_sig = live_sig * 131 + problems_active_hash_ + static_cast<size_t>(tabs_.active_index() + 1);
        if (live_sig != problems_sig_) rebuild_problems();
    }
    const fx::ProblemCounts totals = fx::count_problems(problems_rows_);
    const std::string subtitle =
        std::to_string(totals.errors) + (totals.errors == 1 ? " error" : " errors") + " and " +
        std::to_string(totals.warnings) + (totals.warnings == 1 ? " warning" : " warnings") +
        " in open tabs and the output";
    const ModalSpec spec{"##problems", "Problems", subtitle.c_str(), 720.0f, 560.0f, &problems_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const bool narrow = avail < 460.0f;
    const int filter_value = problems_filter_ < 0 ? 0 : (problems_filter_ > 2 ? 2 : problems_filter_);
    const fx::ProblemFilter filter = static_cast<fx::ProblemFilter>(filter_value);
    const std::vector<fx::ProblemRow> rows = fx::filter_problems(problems_rows_, filter, problems_query_);
    bool has_any = !problems_rows_.empty();
    bool has_output = false;
    for (const fx::ProblemRow& row : problems_rows_) {
        if (row.source == fx::ProblemSource::Output) has_output = true;
    }
    auto do_copy = [&]() {
        const std::string text = fx::problem_copy_text(rows);
        ImGui::SetClipboardText(text.c_str());
        push("app", "problems copied");
    };
    auto do_clear = [&]() {
        {
            std::lock_guard lock(console_mutex_);
            std::deque<ConsoleLine> kept;
            for (const auto& line : console_)
                if (line.level != "error" && line.level != "warn") kept.push_back(line);
            console_.swap(kept);
        }
        warn_count_ = 0;
        error_count_ = 0;
        problems_sig_ = 0;
    };
    auto tab_titles = [&]() {
        std::vector<std::string> titles;
        titles.reserve(tabs_.count());
        for (const EditorTab& tab : tabs_.items()) titles.push_back(tab.name);
        return titles;
    };
    auto chip = [&](const char* id, const std::string& label, int value, ThemeField tint) {
        ImGui::PushID(id);
        const float w = ImGui::CalcTextSize(label.c_str()).x + 26.0f;
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##chip", ImVec2(w, 28.0f));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) problems_filter_ = value;
        const bool on = problems_filter_ == value;
        const float e = ui_hover(hovered, reduce_motion_);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + 28.0f),
                          on ? with_alpha(theme.color(tint), 0.14f + 0.08f * e)
                             : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f + 0.45f * e),
                          14.0f);
        dl->AddRect(pos, ImVec2(pos.x + w, pos.y + 28.0f),
                    on ? with_alpha(theme.color(tint), 0.55f) : with_alpha(theme.color(ThemeField::Border), 0.9f),
                    14.0f, 0, 1.0f);
        const float tw = ImGui::CalcTextSize(label.c_str()).x;
        dl->AddText(ImVec2(pos.x + (w - tw) * 0.5f, pos.y + 5.0f),
                    on ? theme.color(tint) : theme.color(ThemeField::TextFaint), label.c_str());
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
    };
    const std::string all_label = "all " + std::to_string(totals.errors + totals.warnings);
    const std::string err_label = "errors " + std::to_string(totals.errors);
    const std::string warn_label = "warnings " + std::to_string(totals.warnings);
    chip("all", all_label, 0, ThemeField::Accent);
    ImGui::SameLine(0.0f, 6.0f);
    chip("errors", err_label, 1, ThemeField::Danger);
    ImGui::SameLine(0.0f, 6.0f);
    chip("warnings", warn_label, 2, ThemeField::Warning);
    if (!narrow) {
        ImGui::SameLine(avail - 210.0f);
        if (ui_button(theme, "##problems-fixall", "fix all", 70.0f, 28.0f, 1, totals.fixable == 0, reduce_motion_)) {
            fix_all_problems();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("apply every safe fix in open tabs (%d)", totals.fixable);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##problems-copy", "copy", 64.0f, 28.0f, 0, rows.empty(), reduce_motion_)) do_copy();
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##problems-clear", "clear", 64.0f, 28.0f, 3, !has_output, reduce_motion_)) do_clear();
    }
    ImGui::Dummy(ImVec2(avail, narrow ? 2.0f : 4.0f));
    ImGui::SetNextItemWidth(avail);
    ImGui::InputTextWithHint("##problems-query", "filter by file, line or text", problems_query_,
                             sizeof(problems_query_));
    draw_focus_ring(theme, ImGui::IsItemActive());
    if (narrow) {
        ImGui::Dummy(ImVec2(avail, 2.0f));
        if (totals.fixable > 0) {
            if (ui_button(theme, "##problems-fixall", "fix all", avail, 28.0f, 1, false, reduce_motion_)) {
                fix_all_problems();
            }
            ImGui::Dummy(ImVec2(avail, 2.0f));
        }
        if (ui_button(theme, "##problems-copy", "copy", (avail - 6.0f) * 0.5f, 28.0f, 0, rows.empty(), reduce_motion_)) {
            do_copy();
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##problems-clear", "clear", (avail - 6.0f) * 0.5f, 28.0f, 3, !has_output, reduce_motion_)) {
            do_clear();
        }
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##problems-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (rows.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        if (has_any) {
            const std::string hint = problems_query_[0] != '\0'
                                         ? std::string("nothing matches \"") + problems_query_ +
                                               "\" · clear the filter or the search"
                                         : std::string("clear the filter or the search to see them all");
            ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no problems match",
                     hint.c_str());
        } else {
            ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no problems right now",
                     "open tabs and the output are clean");
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float loc_w = std::min(168.0f, row_w * 0.34f);
    for (size_t i = 0; i < rows.size(); ++i) {
        const fx::ProblemRow& row = rows[i];
        ImGui::PushID(9600 + static_cast<int>(i));
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float row_h = 34.0f;
        const float btn_area = row.fix != fx::ProblemFix::None ? 58.0f : 0.0f;
        ImGui::InvisibleButton("##prow", ImVec2(std::max(40.0f, row_w - btn_area), row_h));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        const ImU32 ink = row.severity == fx::ProblemSeverity::Error ? theme.color(ThemeField::Danger)
                                                                     : theme.color(ThemeField::Warning);
        if (hovered) {
            dl->AddRectFilled(pos, ImVec2(pos.x + row_w, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
        }
        dl->AddCircleFilled(ImVec2(pos.x + 10.0f, pos.y + 17.0f), 3.4f, ink, 12);
        const std::string where = fx::problem_location(row);
        const std::string shown_where = ellipsize_text(where.empty() ? std::string("-") : where, loc_w, false);
        dl->AddText(ImVec2(pos.x + 22.0f, pos.y + 9.0f),
                    row.source == fx::ProblemSource::Editor ? theme.color(ThemeField::TextDim)
                                                            : theme.color(ThemeField::TextFaint),
                    shown_where.c_str());
        const float msg_x = pos.x + 22.0f + loc_w + 10.0f;
        const float msg_w = std::max(40.0f, row_w - (msg_x - pos.x) - btn_area - 8.0f);
        const std::string shown = ellipsize_text(row.text, msg_w, false);
        dl->AddText(ImVec2(msg_x, pos.y + 9.0f), theme.color(ThemeField::Text), shown.c_str());
        if (row.fix != fx::ProblemFix::None) {
            ImGui::SetCursorScreenPos(ImVec2(pos.x + row_w - 54.0f, pos.y + 5.0f));
            if (ui_button(theme, "##pfix", "fix", 48.0f, 24.0f, 4, false, reduce_motion_)) {
                const std::vector<std::string> titles = tab_titles();
                const int tab_index = fx::tab_index_for_file(row.file, titles, tabs_.active_index());
                if (tab_index >= 0 && tab_index < static_cast<int>(tabs_.count())) {
                    if (row.fix == fx::ProblemFix::Underscore) {
                        fix_unused_name_tab(tab_index, row.line, row.token);
                    } else if (row.fix == fx::ProblemFix::Parens) {
                        fix_comparison_tab(tab_index, row.line, row.column);
                    } else if (row.fix == fx::ProblemFix::Chain) {
                        fix_chained_comparison_tab(tab_index, row.line, row.column);
                    } else if (row.fix == fx::ProblemFix::DeadAndOr) {
                        fix_misleading_and_or_tab(tab_index, row.line, row.column);
                    } else if (row.fix == fx::ProblemFix::DropBranch) {
                        fix_duplicate_condition_tab(tab_index, row.line, row.column);
                    } else if (row.fix == fx::ProblemFix::SameLine) {
                        fix_same_line_tab(tab_index, row.line, row.column);
                    } else if (row.fix == fx::ProblemFix::TableOp) {
                        fix_table_operation_tab(tab_index, row.line, row.column, row.token);
                    } else if (row.fix == fx::ProblemFix::ApiName) {
                        fix_api_name_tab(tab_index, row.line, row.column, row.length, row.suggestion);
                    } else if (row.fix == fx::ProblemFix::DotMethod) {
                        fix_dot_method_tab(tab_index, row.line, row.column);
                    } else {
                        fix_deprecated_tab(tab_index);
                    }
                    rebuild_problems();
                }
            }
            if (ImGui::IsItemHovered()) {
                if (row.fix == fx::ProblemFix::Underscore) {
                    ImGui::SetTooltip("prefix '%s' with _ in %s", row.token.c_str(), row.file.c_str());
                } else if (row.fix == fx::ProblemFix::Parens) {
                    ImGui::SetTooltip("wrap the comparison in parentheses in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::Chain) {
                    ImGui::SetTooltip("wrap the left comparison in parentheses in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::DeadAndOr) {
                    ImGui::SetTooltip("remove the dead 'and false or' part in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::DropBranch) {
                    ImGui::SetTooltip("remove the duplicate elseif branch in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::SameLine) {
                    ImGui::SetTooltip("move the statement to its own line in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::TableOp) {
                    ImGui::SetTooltip("fix the table operation in %s", row.file.c_str());
                } else if (row.fix == fx::ProblemFix::ApiName) {
                    ImGui::SetTooltip("rename to '%s' in %s", row.suggestion.c_str(), row.file.c_str());
                } else if (row.fix == fx::ProblemFix::DotMethod) {
                    ImGui::SetTooltip("call the method with ':' in %s", row.file.c_str());
                } else {
                    ImGui::SetTooltip("rewrite every wait, spawn and delay call in %s", row.file.c_str());
                }
            }
        }
        if (hovered) {
            if (row.line > 0) {
                ImGui::SetTooltip("jump to %s", where.c_str());
            } else if (!row.time.empty()) {
                ImGui::SetTooltip("shown at %s", row.time.c_str());
            }
        }
        if (clicked) {
            const std::vector<std::string> titles = tab_titles();
            const int tab_index = fx::tab_index_for_file(row.file, titles, tabs_.active_index());
            if (row.line > 0 && tab_index >= 0) {
                problems_cursor_ = static_cast<int>(i);
                jump_to_line_in_tab(tab_index, row.line - 1);
                problems_open_ = false;
            } else {
                toast("this message names no line");
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + row_h));
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xc2\xb7 click a row to jump \xc2\xb7 fix repairs one problem \xc2\xb7 fix all does every safe fix");
    end_modal();
}


void App::draw_rename_modal() {
    if (!rename_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##rename", "Rename script", "new name inside the same workspace folder", 460.0f,
                         0.0f, &rename_open_, false, true};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(avail);
    if (rename_focus_) {
        ImGui::SetKeyboardFocusHere();
        rename_focus_ = false;
    }
    const bool submitted = ImGui::InputTextWithHint("##rename-input", "new name", &rename_buffer_,
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
    draw_focus_ring(theme, ImGui::IsItemActive());
    bool apply = submitted;
    if (!rename_status_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::TextWrapped("%s", rename_status_.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    if (ui_button(theme, "##rename-apply", "rename", 96.0f, 32.0f, 1, false, reduce_motion_)) apply = true;
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##rename-cancel", "cancel", 96.0f, 32.0f, 2, false, reduce_motion_)) rename_open_ = false;
    ImGui::Dummy(ImVec2(avail, 14.0f));
    end_modal();
    if (apply) {
        std::string name = rename_buffer_;
        while (!name.empty() && (name.front() == ' ' || name.front() == '\t')) name.erase(name.begin());
        while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
        const bool bad = name.empty() || name.find('\\') != std::string::npos ||
                         name.find('/') != std::string::npos || name.find(':') != std::string::npos ||
                         name.find("..") != std::string::npos || name.find('*') != std::string::npos ||
                         name.find('?') != std::string::npos || name.find('"') != std::string::npos ||
                         name.find('<') != std::string::npos || name.find('>') != std::string::npos ||
                         name.find('|') != std::string::npos;
        if (bad) {
            rename_status_ = "invalid name: no folder, drive or special characters";
        } else {
            if (name.find('.') == std::string::npos) name += ".lua";
            const std::filesystem::path old_path(rename_path_);
            const std::filesystem::path new_path = old_path.parent_path() / wide(name);
            std::error_code code;
            if (std::filesystem::exists(new_path, code)) {
                rename_status_ = "that name already exists";
            } else {
                std::filesystem::rename(old_path, new_path, code);
                if (code) {
                    rename_status_ = "rename failed: " + code.message();
                } else {
                    const std::string old_utf8 = utf8(rename_path_);
                    const std::string new_utf8 = utf8(new_path.wstring());
                    for (auto& tab : tabs_.items()) {
                        if (tab.path == old_utf8) {
                            tab.path = new_utf8;
                            tab.name = utf8(paths::file_name(new_path.wstring()));
                        }
                    }
                    refresh_workspace_scripts();
                    push("app", "renamed to workspace/" + name);
                    rename_open_ = false;
                    rename_status_.clear();
                }
            }
        }
    }
}


} // namespace cae::ui
