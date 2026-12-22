#include "ui/app.hpp"
#include "ui/fonts.hpp"

#include "common/bookmarks.hpp"
#include "common/caseops.hpp"
#include "common/color.hpp"
#include "common/complete.hpp"
#include "common/docstats.hpp"
#include "common/editops.hpp"
#include "common/json.hpp"
#include "common/lint.hpp"
#include "common/luau_format.hpp"
#include "common/paths.hpp"
#include "common/sha256.hpp"
#include "common/nav.hpp"
#include "common/outline.hpp"
#include "common/outfmt.hpp"
#include "common/pipe.hpp"
#include "common/recent.hpp"
#include "common/replace.hpp"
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

std::string ellipsize_text(const std::string& text, float max_width, bool keep_tail);

// 0.80.0: attach retry ceiling shared by attach_roblox and finish_inject_worker.
constexpr int kAttachMaxTries = 5;

namespace {

TextEditor::Coordinates coordinates_for_offset(const std::string& text, size_t offset);
size_t offset_for_coordinates(const std::string& text, const TextEditor::Coordinates& coordinates);
// The RGB theme hue in degrees. CAESIUM_RGB_AT_MS pins the clock so the render
// harness can capture two frames with different hues; the reduce-motion setting
// freezes the hue at the base blue.
float rgb_hue_now(bool reduce_motion) {
    if (reduce_motion) return 205.0f;
    wchar_t pinned[32] = {};
    const DWORD pinned_len = GetEnvironmentVariableW(L"CAESIUM_RGB_AT_MS", pinned, 32);
    if (pinned_len > 0 && pinned_len < 32) {
        const double ms = _wtof(pinned);
        return cae::rgb_hue_at(ms, 9000.0);
    }
    return cae::rgb_hue_at(static_cast<double>(GetTickCount64()), 9000.0);
}

double now_ms() {
    LARGE_INTEGER frequency{};
    LARGE_INTEGER counter{};
    if (!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&counter) ||
        frequency.QuadPart <= 0) {
        return 0.0;
    }
    return static_cast<double>(counter.QuadPart) * 1000.0 /
           static_cast<double>(frequency.QuadPart);
}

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

// Crash recovery (0.92.0): the recovery-*.lua snapshots the previous session
// left behind, full paths, any order. A directory that will not read comes
// back empty — recovery is best-effort, never a startup failure.
std::vector<std::wstring> recovery_files_in_temp() {
    std::vector<std::wstring> out;
    std::error_code ec;
    const std::filesystem::directory_iterator end;
    for (std::filesystem::directory_iterator it(paths::temp_directory(), ec); !ec && it != end;
         it.increment(ec)) {
        const std::wstring name = it->path().filename().wstring();
        if (name.rfind(L"recovery-", 0) != 0) continue;
        if (name.size() < 4 || name.compare(name.size() - 4, 4, L".lua") != 0) continue;
        out.push_back(it->path().wstring());
    }
    return out;
}

std::wstring current_executable() {
    wchar_t buffer[MAX_PATH * 2] = {};
    const DWORD size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    return std::wstring(buffer, size);
}

ImVec4 v4(ImU32 value, float alpha = 1.0f) {
    return ImVec4(((value >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
                  ((value >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f, alpha);
}

ImVec4 color_of(const Theme& theme, ThemeField field, float alpha = 1.0f) {
    return v4(theme.color(field), alpha);
}

ImU32 with_alpha(ImU32 value, float alpha) { return ImGui::GetColorU32(v4(value, alpha)); }

ImU32 level_color(const Theme& theme, const std::string& level) {
    if (level == "error") return theme.color(ThemeField::Danger);
    if (level == "warn") return theme.color(ThemeField::Warning);
    if (level == "print") return theme.color(ThemeField::Text);
    return theme.color(ThemeField::Accent);
}

const char* phase_label(UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Idle: return "updates";
    case UpdateSnapshot::Phase::Checking: return "checking";
    case UpdateSnapshot::Phase::Current: return "up to date";
    case UpdateSnapshot::Phase::Available: return "update";
    case UpdateSnapshot::Phase::Downloading: return "downloading";
    case UpdateSnapshot::Phase::Ready: return "install";
    case UpdateSnapshot::Phase::Error: return "update error";
    }
    return "updates";
}

ImU32 phase_color(const Theme& theme, UpdateSnapshot::Phase phase) {
    switch (phase) {
    case UpdateSnapshot::Phase::Current:
    case UpdateSnapshot::Phase::Ready: return theme.color(ThemeField::Success);
    case UpdateSnapshot::Phase::Available: return theme.color(ThemeField::Accent);
    case UpdateSnapshot::Phase::Error: return theme.color(ThemeField::Danger);
    case UpdateSnapshot::Phase::Downloading: return theme.color(ThemeField::Warning);
    default: return theme.color(ThemeField::TextFaint);
    }
}

std::string now_text() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02u:%02u:%02u", time.wHour, time.wMinute,
                  time.wSecond);
    return buffer;
}

std::string file_name_utf8(const std::wstring& path) { return utf8(paths::file_name(path)); }

// The editor represents a trailing newline as an extra empty line, so a naive
// GetText round trip grows one blank line per launch. Normalise to a single
// trailing newline so saved files stay stable; whitespace-only documents stay
// empty so a fresh tab is not marked dirty.
std::string normalize_text(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    if (text.empty()) return text;
    text.push_back('\n');
    return text;
}

void draw_section_label(const Theme& theme, const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.0f);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

} // namespace

bool App::initialize(HWND window, std::string& error) {
    window_ = window;
    updates_.start();

    // A named profile gets its own settings and tabs, so a second window with
    // another profile runs side by side without sharing state.
    profile_name_ = paths::profile_slug(paths::arg_value(GetCommandLineW(), L"--profile"));
    if (data_root_.empty()) data_root_ = paths::app_data_directory(profile_name_);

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
    refresh_workspace_scripts();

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
    settings.set("mode", json::Value(simple_mode_ ? "simple" : "advanced"));
    settings.set("console_height", json::Value(static_cast<double>(console_height_)));
    json::Value recent = json::Value::array();
    for (const std::string& path : recent_) recent.push_back(path);
    settings.set("recent", std::move(recent));
    settings.set("font_size", json::Value(static_cast<double>(font_size_)));
    settings.set("autoexec", json::Value(autoexec_enabled_));
    settings.set("auto_attach", json::Value(auto_attach_enabled_));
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

void App::connect_pipe(uint32_t pid, int timeout_ms, bool quiet) {
    stop_reader();
    DWORD error = 0;
    const std::wstring name = pipe::name_for(L"workspace", pid);
    pipe_ = pipe::connect(name, timeout_ms, &error);
    if (!pipe::valid(pipe_)) {
        pending_core_error_ = pipe_error_hint(error);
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

#if 0 // 0.36.0 look: replaced by src/ui/look.cpp
void App::draw_chrome() {
    const Theme& theme = active_theme_;
    const UpdateSnapshot update = updates_.snapshot();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##chrome", ImVec2(0, 56), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();

    const float width = ImGui::GetWindowWidth();
    const bool compact = width < 760.0f;

    // The same mark as the application icon: a dark rounded tile, an open ring
    // in the accent colour and an amber core.
    const ImVec2 mark(origin.x + 18, origin.y + 16);
    draw->AddRectFilled(mark, ImVec2(mark.x + 24, mark.y + 24),
                        theme.color(ThemeField::SurfaceRaised), 6.0f);
    draw->AddCircle(ImVec2(mark.x + 12, mark.y + 12), 7.0f, theme.color(ThemeField::Accent), 20, 2.6f);
    draw->AddRectFilled(ImVec2(mark.x + 18, mark.y + 7), ImVec2(mark.x + 25, mark.y + 17),
                        theme.color(ThemeField::Surface), 0.0f);
    draw->AddCircleFilled(ImVec2(mark.x + 12, mark.y + 12), 2.4f, theme.color(ThemeField::Warning));
    // A thin rule under the header with a short accent segment: the chrome gets
    // an edge instead of floating on the body.
    draw->AddRectFilled(ImVec2(origin.x, origin.y + 55), ImVec2(origin.x + width, origin.y + 56),
                        theme.color(ThemeField::Border), 0.0f);
    draw->AddRectFilled(ImVec2(origin.x + 18, origin.y + 54), ImVec2(origin.x + 86, origin.y + 56),
                        theme.color(ThemeField::Accent), 1.0f);

    ImGui::SetCursorPos(ImVec2(50, 19));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
    ImGui::TextUnformatted("CAESIUM");
    ImGui::PopStyleColor();
    if (!compact) {
        // Version as a small pill: reads as a build tag instead of loose text.
        const std::string tag = std::string("v") + version();
        const float pill_w = ImGui::CalcTextSize(tag.c_str()).x + 16.0f;
        draw->AddRectFilled(ImVec2(origin.x + 112, origin.y + 17),
                            ImVec2(origin.x + 112 + pill_w, origin.y + 35),
                            theme.color(ThemeField::SurfaceRaised), 9.0f);
        draw->AddText(ImVec2(origin.x + 120, origin.y + 19), theme.color(ThemeField::Accent),
                      tag.c_str());
    }

    // Everything right of the wordmark is laid out from the right edge in, so
    // the cluster never overlaps when the session pill grows or shrinks.
    const float top = 14.0f;
    float right = width - 16.0f;

    ImGui::SetCursorPos(ImVec2(right - 28.0f, top));
    if (ImGui::Button("-", ImVec2(28, 28))) ShowWindow(window_, SW_MINIMIZE);
    right -= 28.0f + 8.0f;

    // Settings gear: one entry point to every setting, in Simple and Advanced.
    const float theme_width = compact ? 40.0f : 104.0f;
    ImGui::SetCursorPos(ImVec2(right - theme_width, top));
    {
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##settings-open", ImVec2(theme_width, 28))) settings_open_ = true;
        const bool hovered = ImGui::IsItemHovered();
        const ImU32 ink = hovered ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim);
        ImDrawList* gear = ImGui::GetWindowDrawList();
        gear->AddRectFilled(pos, ImVec2(pos.x + theme_width, pos.y + 28),
                            theme.color(hovered ? ThemeField::SurfaceHover : ThemeField::SurfaceRaised),
                            8.0f);
        // Eight teeth around a ring: reads as a gear at 16 px without a font glyph.
        const ImVec2 c(pos.x + 16, pos.y + 14);
        for (int tooth = 0; tooth < 8; ++tooth) {
            const float angle = static_cast<float>(tooth) * 3.14159265f / 4.0f;
            const ImVec2 a(c.x + std::cos(angle) * 4.2f, c.y + std::sin(angle) * 4.2f);
            const ImVec2 b(c.x + std::cos(angle) * 6.6f, c.y + std::sin(angle) * 6.6f);
            gear->AddLine(a, b, ink, 2.2f);
        }
        gear->AddCircle(c, 4.0f, ink, 20, 1.9f);
        gear->AddCircleFilled(c, 1.5f, ink);
        if (!compact) {
            gear->AddText(ImVec2(pos.x + 30, pos.y + 6), ink, "settings");
        }
        if (hovered) ImGui::SetTooltip("settings: theme, RGB, editor, output, session, tools, shortcuts, updates");
    }
    right -= theme_width + 8.0f;

    // The update chip appears when a newer release is there, and a stronger
    // amber `update required` chip when the build sits below the minimum
    // supported version (blocked even offline). Checking, up to date and
    // failed checks stay invisible; the version in the status bar opens the
    // updates panel for a manual check.
    const bool has_update = update.phase == UpdateSnapshot::Phase::Available ||
                            update.phase == UpdateSnapshot::Phase::Downloading ||
                            update.phase == UpdateSnapshot::Phase::Ready;
    const fx::AttachGate gate = fx::attach_gate(version(), update.latest, has_update);
    if (has_update || gate.below_minimum) {
        const std::string update_label = gate.below_minimum
            ? std::string(fx::gate_chip_label(gate))
            : compact ? std::string(phase_label(update.phase))
                      : std::string(phase_label(update.phase)) + " " + update.latest;
        const float update_width = gate.below_minimum ? (compact ? 112.0f : 132.0f)
                                   : compact         ? 92.0f
                                                     : 150.0f;
        ImGui::SetCursorPos(ImVec2(right - update_width, top));
        if (gate.below_minimum) {
            ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Warning));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::Warning));
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::AccentText));
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Accent));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::AccentHover));
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::AccentText));
        }
        if (ImGui::Button(update_label.c_str(), ImVec2(update_width, 28))) updates_open_ = true;
        ImGui::PopStyleColor(3);
        if (ImGui::IsItemHovered()) {
            if (gate.below_minimum) {
                ImGui::SetTooltip("%s", gate.reason.c_str());
            } else {
                // Short changelog on the chip: first plain line of the notes, markdown dropped.
                const std::string headline = update_feed::notes_headline(update.notes);
                if (!headline.empty()) ImGui::SetTooltip("%s", headline.c_str());
            }
        }
        if (!gate.below_minimum) {
            draw->AddCircleFilled(ImVec2(ImGui::GetItemRectMin().x + 11,
                                         ImGui::GetItemRectMin().y + 14),
                                  3.0f, phase_color(theme, update.phase));
        }
        right -= update_width + 8.0f;
    }

    // Simple / Advanced segmented switch; the choice is saved in settings.json.
    {
        const float mode_width = compact ? 58.0f : 164.0f;
        ImGui::SetCursorPos(ImVec2(right - mode_width, top));
        if (compact) {
            if (ImGui::Button(simple_mode_ ? "simple" : "adv", ImVec2(mode_width, 28))) {
                simple_mode_ = !simple_mode_;
                touch_state();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(simple_mode_ ? "simple mode: click for the full workspace"
                                               : "advanced mode: click for the clean view");
        } else {
            const float half = (mode_width - 4.0f) * 0.5f;
            const ImVec2 seg = ImGui::GetCursorScreenPos();
            draw->AddRectFilled(seg, ImVec2(seg.x + mode_width, seg.y + 28),
                                theme.color(ThemeField::SurfaceRaised), 14.0f);
            if (simple_mode_)
                draw->AddRectFilled(ImVec2(seg.x + 2, seg.y + 2),
                                    ImVec2(seg.x + 2 + half, seg.y + 26),
                                    theme.color(ThemeField::Accent), 12.0f);
            else
                draw->AddRectFilled(ImVec2(seg.x + mode_width - 2 - half, seg.y + 2),
                                    ImVec2(seg.x + mode_width - 2, seg.y + 26),
                                    theme.color(ThemeField::Accent), 12.0f);
            const ImU32 simple_ink =
                simple_mode_ ? theme.color(ThemeField::AccentText) : theme.color(ThemeField::TextDim);
            const ImU32 adv_ink =
                simple_mode_ ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::AccentText);
            const float sw = ImGui::CalcTextSize("simple").x;
            const float aw = ImGui::CalcTextSize("advanced").x;
            draw->AddText(ImVec2(seg.x + (half - sw) * 0.5f + 2, seg.y + 6), simple_ink, "simple");
            draw->AddText(ImVec2(seg.x + mode_width - half + (half - aw) * 0.5f - 2, seg.y + 6),
                          adv_ink, "advanced");
            ImGui::InvisibleButton("##mode", ImVec2(mode_width, 28));
            if (ImGui::IsItemClicked()) {
                const bool want_simple = ImGui::GetIO().MousePos.x < seg.x + mode_width * 0.5f;
                if (want_simple != simple_mode_) {
                    simple_mode_ = want_simple;
                    touch_state();
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("simple: editor, run, console. advanced: every panel and statistic.");
        }
        right -= mode_width + 8.0f;
    }

    Session copy;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
    }

    if (!compact) {
    if (connected_.load()) {
        char pill[96];
        std::snprintf(pill, sizeof(pill), "pid %u · %s", copy.pid,
                      copy.mode.empty() ? "core" : copy.mode.c_str());
        const float pill_width = ImGui::CalcTextSize(pill).x + 34.0f;
        right -= pill_width;
        ImGui::SetCursorPos(ImVec2(right, top + 1));
        ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::SurfaceRaised));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::SurfaceHover));
        if (ImGui::Button(pill, ImVec2(pill_width, 28))) disconnect();
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Detach from pid %u", copy.pid);
        draw->AddCircleFilled(ImVec2(ImGui::GetItemRectMin().x + 12,
                                     ImGui::GetItemRectMin().y + 14),
                              4.0f, theme.color(ThemeField::Success));
        right -= 12.0f;
    }

    const float attach_width = 206.0f + 8.0f + 74.0f + 8.0f + 86.0f;
    float left = right - attach_width;
    left = std::max(left, 330.0f);
    ImGui::SetCursorPos(ImVec2(left, top + 1.0f));
    ImGui::SetNextItemWidth(206);
    if (targets_.empty() || home_only_targets()) {
        ImGui::BeginDisabled();
        int none = 0;
        const char* placeholder =
            targets_.empty() ? "Roblox Player is not running" : "Roblox is open at the home screen";
        ImGui::Combo("##target", &none, &placeholder, 1);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", targets_.empty() ? inject::kNoRobloxHint : inject::kHomeScreenHint);
    } else {
        std::vector<std::string> labels;
        labels.reserve(targets_.size());
        for (const auto& target : targets_) {
            const bool home = (target.kind == inject::RobloxKind::Store || target.home) &&
                              !target.game_window;
            // The window caption names the loaded place ("Blox Fruits"); show
            // it, cut to 22 bytes on a UTF-8 boundary so the picker stays one line.
            std::string title = inject::wide_to_utf8(target.window_title);
            if (title.size() > 22) {
                size_t cut = 22;
                while (cut > 0 && (static_cast<unsigned char>(title[cut]) & 0xC0) == 0x80) --cut;
                title.resize(cut);
                title += "\u2026";
            }
            labels.push_back("pid " + std::to_string(target.pid) + " · " +
                             inject::wide_to_utf8(target.name) +
                             (title.empty() ? "" : " · " + title) +
                             (home ? " · home screen" : "") +
                             (target.tray ? " · tray" : "") +
                             (target.secondary ? " · secondary" : "") +
                             (target.kind == inject::RobloxKind::Player && !target.has_window && !target.tray
                                  ? " · no window"
                                  : "") +
                             (target.accessible ? "" : " · access denied"));
        }
        std::vector<const char*> pointers;
        pointers.reserve(labels.size());
        for (const auto& label : labels) pointers.push_back(label.c_str());
        ImGui::Combo("##target", &selected_target_, pointers.data(),
                     static_cast<int>(pointers.size()));
    }
    ImGui::SameLine(0, 8);
    ImGui::BeginDisabled(connected_.load());
    if (ImGui::Button("attach", ImVec2(74, 28))) attach_roblox();
    ImGui::EndDisabled();
    ImGui::SameLine(0, 8);
    ImGui::BeginDisabled(connected_.load());
    if (ImGui::Button("sandbox", ImVec2(86, 28))) attach_sandbox();
    ImGui::EndDisabled();
    }

    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#endif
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
        if (ui_toggle_row(theme, "##panel-rgb", "rgb cycle", "move the accent through the whole window",
                          &rgb_cycle_, reduce_motion_)) {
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
    ImGui::SetNextItemWidth(avail);
    ImGui::InputTextWithHint("##settings-search", "search settings", settings_search_, sizeof(settings_search_));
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
    const float scroll_h = std::max(120.0f, content_h - 29.0f - 6.0f - 42.0f);
    ImGui::BeginChild("##settings-scroll", ImVec2(avail, scroll_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    const float label_x = std::min(220.0f, row_w * 0.45f);

    // ---- appearance -------------------------------------------------------
    if (shown({"appearance", "theme", "motion", "simple", "opacity", "accent"})) {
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
                          "hide the sidebar; advanced shows every panel", &simple_mode_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"focus mode", "focus", "distraction", "chrome"})) {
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
    if (shown({"window opacity", "opacity", "transparent", "fade", "window"})) {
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
    if (shown({"overlay opacity", "opacity", "alpha", "menu", "overlay"})) {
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
    if (shown({"editor", "font", "size", "format", "autosave", "attach", "execute"})) {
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
    if (shown({"format on save", "format", "save"})) {
        if (ui_toggle_row(theme, "##set-format-save", "format on save",
                          "format the tab before save and autosave", &format_on_save_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"autosave", "save"})) {
        if (ui_toggle_row(theme, "##set-autosave", "autosave",
                          "save tabs that have a file path", &autosave_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"auto save", "autosave", "save"})) {
        if (ui_toggle_row(theme, "##set-auto-save", "auto save",
                          "save the active tab on its own once the edit is old enough",
                          &auto_save_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"auto-attach", "attach"})) {
        if (ui_toggle_row(theme, "##set-auto-attach", "auto-attach",
                          "attach on its own when Roblox loads a place", &auto_attach_enabled_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"auto-execute", "autoexec", "execute"})) {
        if (ui_toggle_row(theme, "##set-autoexec", "auto-execute",
                          "run autoexec scripts when a session attaches", &autoexec_enabled_, reduce_motion_)) {
            saved();
        }
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- output -----------------------------------------------------------
    if (shown({"output", "console", "follow", "print", "warn", "error", "filter"})) {
        ui_section(theme, "Output");
    }
    if (shown({"follow", "output"})) {
        if (ui_toggle_row(theme, "##set-follow", "follow", "keep the newest output line in view",
                          &follow_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"print", "output"})) {
        if (ui_toggle_row(theme, "##set-print", "print", "show print lines in the output",
                          &filter_print_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"warn", "output"})) {
        if (ui_toggle_row(theme, "##set-warn", "warn", "show warnings in the output",
                          &filter_warn_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"error", "output"})) {
        if (ui_toggle_row(theme, "##set-error", "error", "show errors in the output",
                          &filter_error_, reduce_motion_)) {
            saved();
        }
    }
    if (shown({"app", "output"})) {
        if (ui_toggle_row(theme, "##set-app", "app", "show workspace messages in the output",
                          &filter_app_, reduce_motion_)) {
            saved();
        }
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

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
    if (shown({"tools", "hub", "environment", "presets", "history", "stats", "updates", "shortcuts",
               "export", "import"})) {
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
        if (shown({"environment", "globals", "tools"}) && tool("##tool-env", "Environment", 104.0f)) env_open_ = true;
        if (shown({"diagnostics", "core", "engine", "uptime", "pipe"}) && tool("##tool-diag", "Diagnostics", 100.0f)) diag_open_ = true;
        if (shown({"activity", "log", "events"}) && tool("##tool-log", "Activity", 84.0f)) log_open_ = true;
        if (shown({"presets", "snapshot"}) && tool("##tool-presets", "Presets", 80.0f)) open_presets();
        if (shown({"history", "edits"}) && tool("##tool-history", "History", 80.0f)) open_history();
        if (shown({"stats", "statistics"}) && tool("##tool-stats", "Stats", 70.0f)) open_stats();
        if (shown({"updates", "version"}) && tool("##tool-updates", "Updates", 84.0f)) {
            updates_open_ = true;
            ImGui::CloseCurrentPopup();
        }
        if (shown({"shortcuts", "keys"}) && tool("##tool-shortcuts", "Shortcuts", 92.0f)) {
            shortcuts_open_ = true;
            ImGui::CloseCurrentPopup();
        }
        if (shown({"export settings", "export"}) && tool("##tool-export", "export settings", 124.0f)) export_settings();
        if (shown({"import settings", "import"}) && tool("##tool-import", "import settings", 124.0f)) import_settings();
        if (shown({"copy settings", "clipboard", "export"}) && tool("##tool-copy", "copy settings", 116.0f)) copy_settings_clipboard();
        if (shown({"paste settings", "clipboard", "import"}) && tool("##tool-paste", "paste settings", 116.0f)) paste_settings_clipboard();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Validate and apply the JSON a copy put on the clipboard");
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));

    // ---- info -------------------------------------------------------------
    if (shown({"info", "version", "shortcut", "keys"})) {
        ui_section(theme, "Info");
        if (shown({"version", "info"})) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
            ImGui::Text("version %s · dark mode by default", version());
            ImGui::PopStyleColor();
        }
        static const char* const kShortcuts[][2] = {
            {"F5", "run the active tab"}, {"Ctrl+S", "save"}, {"Ctrl+N", "new tab"},
            {"Ctrl+W", "close tab"}, {"Ctrl+Shift+T", "reopen closed tab"}, {"Ctrl+Alt+O", "reopen closed file"}, {"Ctrl+Shift+D", "duplicate tab"}, {"Ctrl+P", "command palette"}, {"Ctrl+K", "command palette: commands, themes, tabs"}, {"Ctrl+F", "find"},
            {"Ctrl+G", "go to line"}, {"Ctrl+Shift+F", "find in all tabs"},
            {"Ctrl+Shift+S", "attach sandbox"}, {"Ctrl+Alt+R", "attach Roblox"},
            {"Ctrl+T", "cycle accent preset"}, {"Ctrl+Alt+T", "cycle theme"}, {"Ctrl+Shift+R", "toggle rgb cycling"},
            {"Ctrl+Alt+F", "toggle focus mode"}, {"Ctrl+Alt+W", "toggle word wrap"},
            {"Ctrl+=", "zoom in"}, {"Ctrl+-", "zoom out"},
            {"F1", "all keyboard shortcuts"}, {"Ctrl+H", "replace"},
            {"Ctrl+D", "duplicate line"}, {"Ctrl+/", "toggle comment"},
        };
        for (const auto& row : kShortcuts) {
            if (!shown({"shortcut", "keys", "info"})) continue;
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

#if 0 // 0.36.0 look: replaced by src/ui/look.cpp
void App::draw_sidebar() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##sidebar", ImVec2(252, 0), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(ImGui::GetWindowPos().x + 251, ImGui::GetWindowPos().y),
        ImVec2(ImGui::GetWindowPos().x + 251, ImGui::GetWindowPos().y + ImGui::GetWindowHeight()),
        theme.color(ThemeField::Border), 1.0f);

    ImGui::Dummy(ImVec2(0, 10));
    ImGui::Indent(14);

    draw_section_label(theme, "session");

    Session copy;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
    }

    const ImVec2 card = ImGui::GetCursorScreenPos();
    const float card_width = ImGui::GetContentRegionAvail().x - 20.0f;
    ImGui::GetWindowDrawList()->AddRectFilled(
        card, ImVec2(card.x + card_width, card.y + 96), theme.color(ThemeField::SurfaceRaised), 8.0f);
    ImGui::SetCursorScreenPos(ImVec2(card.x + 12, card.y + 10));
    ImGui::GetWindowDrawList()->AddCircleFilled(
        ImVec2(card.x + 16, card.y + 16), 4.0f,
        connected_.load() ? theme.color(ThemeField::Success) : theme.color(ThemeField::TextFaint));
    ImGui::SetCursorScreenPos(ImVec2(card.x + 28, card.y + 8));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
    ImGui::TextUnformatted(connected_.load() ? "attached" : "no target");
    ImGui::PopStyleColor();

    const bool waiting = wait_started_ != 0 && !connected_.load();
    const std::string wait_text = waiting
        ? inject::wait_line(inject::wait_remaining_ms(static_cast<int>(GetTickCount64() - wait_started_)))
        : std::string();
    const bool pending_core = pending_core_pid_ != 0 && !connected_.load();
    const std::string core_wait_text = pending_core
        ? "waiting for core · " +
              std::to_string(std::max<int>(0, 45 - static_cast<int>((GetTickCount64() - pending_core_at_) / 1000))) +
              "s"
        : std::string();
    ImGui::SetCursorScreenPos(ImVec2(card.x + 12, card.y + 30));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    if (connected_.load()) {
        ImGui::Text("pid %u · %s", copy.pid, copy.mode.empty() ? "core" : copy.mode.c_str());
    } else if (waiting && !wait_text.empty()) {
        ImGui::TextUnformatted(wait_text.c_str());
    } else if (pending_core) {
        ImGui::TextUnformatted(core_wait_text.c_str());
    } else if (targets_.empty()) {
        ImGui::TextUnformatted("Roblox Player is not running");
    } else if (home_only_targets()) {
        ImGui::TextUnformatted("Roblox is open at the home screen");
    } else if (!attach_status_.empty()) {
        ImGui::TextUnformatted(attach_status_.c_str());
    } else {
        const std::string preflight = inject::preflight_line(targets_, inject::is_elevated());
        ImGui::TextWrapped("%s", preflight.c_str());
    }
    ImGui::PopStyleColor();

    ImGui::SetCursorScreenPos(ImVec2(card.x + 12, card.y + 47));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    if (connected_.load()) {
        ImGui::Text("core %s · luau 0.750",
                    copy.core_version.empty() ? "?" : copy.core_version.c_str());
    } else if (waiting) {
        ImGui::TextUnformatted("attaches when a place loads");
    } else if (pending_core) {
        ImGui::Text("injected into pid %u", pending_core_pid_);
    } else if (targets_.empty()) {
        ImGui::TextUnformatted("open RobloxPlayerBeta.exe first");
    } else if (home_only_targets()) {
        ImGui::TextUnformatted("join a game to attach");
    } else {
        ImGui::TextUnformatted("attach to start a session.");
    }
    ImGui::PopStyleColor();

    ImGui::SetCursorScreenPos(ImVec2(card.x + card_width - 78, card.y + 5));
    if (ImGui::Button("copy diag", ImVec2(70, 20))) copy_diagnostics_clipboard();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Copy version, preflight and target counts for a bug report");
    ImGui::SetCursorScreenPos(ImVec2(card.x + 8, card.y + 68));
    if (connected_.load()) {
        if (ImGui::Button("disconnect", ImVec2(card_width - 16, 22))) disconnect();
    } else {
        const float half = (card_width - 16.0f - 6.0f) * 0.5f;
        if (ImGui::Button("sandbox", ImVec2(half, 22))) attach_sandbox();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Run scripts in the local sandbox, no game needed");
        ImGui::SameLine(0, 6);
        if (waiting) {
            if (ImGui::Button("stop wait", ImVec2(half, 22))) {
                wait_started_ = 0;
                push("app", "stopped waiting for the game");
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Cancel the wait for a loaded game");
        } else if (ImGui::Button("wait game", ImVec2(half, 22))) {
            wait_started_ = GetTickCount64();
            attach_status_.clear();
            push("app", "waiting for the game to load (60 s)");
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Attach on its own when a place finishes loading (60 s)");
    }
    ImGui::SetCursorScreenPos(ImVec2(card.x, card.y + 106));

    draw_section_label(theme, "scripts");
    if (ImGui::Button("new tab", ImVec2(ImGui::GetContentRegionAvail().x - 20.0f, 28))) {
        new_tab();
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 20.0f);
    ImGui::InputTextWithHint("##script-filter", "search scripts", script_filter_, sizeof(script_filter_));
    ImGui::Dummy(ImVec2(0, 2));
    for (int i = 0; i < static_cast<int>(tabs_.count()); ++i) {
        EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(
                                                 theme, i == tabs_.active_index()
                                                            ? ThemeField::Text
                                                            : ThemeField::TextDim));
        const bool selected = i == tabs_.active_index();
        if (ImGui::Selectable((tab.name + (tab.dirty ? " *" : "")).c_str(), selected,
                              ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(ImGui::GetContentRegionAvail().x - 20.0f, 22))) {
            select_tab(i);
        }
        if (ImGui::BeginPopupContextItem("##tab-menu")) {
            if (ImGui::MenuItem(tab.pinned ? "unpin" : "pin")) pin_tab(i, !tab.pinned);
            if (ImGui::MenuItem("duplicate tab", "Ctrl+Shift+D")) duplicate_tab();
            if (ImGui::MenuItem("reopen closed tab")) reopen_closed_tab();
            if (ImGui::MenuItem("close other tabs")) close_other_tabs(i);
            if (ImGui::MenuItem("close")) close_tab(i);
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor();
        ImGui::PopID();
    }

    if (GetTickCount64() - last_scripts_scan_ > 2500) refresh_workspace_scripts();
    ImGui::Dummy(ImVec2(0, 4));
    draw_section_label(theme, ("workspace · " + std::to_string(workspace_scripts_.size())).c_str());
    ImGui::BeginChild("##ws-scripts", ImVec2(0, 112), false);
    if (workspace_scripts_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted("no .lua scripts yet");
        ImGui::PopStyleColor();
    }
    std::string filter = fx::palette_lower(script_filter_);
    for (size_t i = 0; i < workspace_scripts_.size(); ++i) {
        const auto& script = workspace_scripts_[i];
        if (!fx::script_filter_match(script.relative, filter)) continue;
        ImGui::PushID(static_cast<int>(1000 + i));
        if (ImGui::Selectable(script.relative.c_str(), false,
                              ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(ImGui::GetContentRegionAvail().x - 20.0f, 20))) {
            open_path(script.path);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("open %s · right click to queue", script.relative.c_str());
        if (ImGui::BeginPopupContextItem("##ws-script-menu")) {
            if (ImGui::MenuItem("open")) open_path(script.path);
            const std::wstring copy_path = script.path;
            const std::string copy_name = script.name;
            if (ImGui::MenuItem("run now")) {
                open_path(copy_path);
                execute();
            }
            if (ImGui::MenuItem("queue for run")) enqueue_script(script);
            if (ImGui::MenuItem("save")) {
                open_path(copy_path);
                save_script(false);
            }
            if (ImGui::MenuItem("duplicate")) {
                std::filesystem::path source(copy_path);
                std::filesystem::path target = source.parent_path() /
                    (source.stem().wstring() + L"-copy" + source.extension().wstring());
                for (int n = 2; n < 100 && std::filesystem::exists(target); ++n) {
                    target = source.parent_path() /
                        (source.stem().wstring() + L"-copy" + std::to_wstring(n) +
                         source.extension().wstring());
                }
                std::error_code copy_error;
                if (std::filesystem::copy_file(source, target, copy_error)) {
                    push("app", "duplicated to " + inject::wide_to_utf8(target.filename().wstring()));
                    last_scripts_scan_ = 0;
                } else {
                    push("error", "could not duplicate the script");
                }
            }
            if (ImGui::MenuItem(pending_delete_path_ == copy_path ? "delete (click again to confirm)"
                                                                    : "delete")) {
                // Two-step: the first click arms the entry, the second removes it.
                if (pending_delete_path_ == copy_path) {
                    std::error_code remove_error;
                    if (std::filesystem::remove(copy_path, remove_error)) {
                        push("app", "deleted " + script.relative);
                        last_scripts_scan_ = 0;
                    } else {
                        push("error", "could not delete " + script.relative);
                    }
                    pending_delete_path_.clear();
                } else {
                    pending_delete_path_ = copy_path;
                    toast("right click > delete again to confirm", fx::ToastKind::Info, 3200);
                }
            }
            if (ImGui::MenuItem("rename...")) {
                rename_path_ = copy_path;
                rename_buffer_ = copy_name;
                rename_status_.clear();
                rename_open_ = true;
                rename_focus_ = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::AlignTextToFramePadding();
    ImGui::Text("autoexec %s · autosave %s", autoexec_enabled_ ? "on" : "off",
                autosave_enabled_ ? "on" : "off");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (ImGui::SmallButton(("presets · " + std::to_string(presets_.size())).c_str())) open_presets();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("save or apply workspace presets");
    if (ImGui::SmallButton(("history · " + std::to_string(history_.size())).c_str())) open_history();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("edit history · size before and after · repeat");
    ImGui::SameLine();
    if (ImGui::SmallButton(("runs · " + std::to_string(queue_history_.size())).c_str())) open_queue_history();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("run queue history · duration and retry");
    ImGui::SameLine();
    if (ImGui::SmallButton("updates")) updates_open_ = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("check for a newer release and read the notes");
    ImGui::SameLine();
    if (ImGui::SmallButton("hub")) open_hub();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("script hub: RoScripts and ScriptBlox, trending and search");
    ImGui::SameLine();
    if (ImGui::SmallButton("env")) env_open_ = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("environment: which executor functions the core provides");
    if (ImGui::SmallButton(format_on_save_ ? "fmt on save · on" : "fmt on save · off")) {
        format_on_save_ = !format_on_save_;
        touch_state();
        push("app", std::string("format on save ") + (format_on_save_ ? "on" : "off"));
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("format the tab before save and autosave");

    ImGui::Dummy(ImVec2(0, 6));
    draw_section_label(theme, "output");

    auto toggle = [&](const char* label, bool& value, ImU32 color) {
        ImGui::PushStyleColor(ImGuiCol_Text, v4(color));
        ImGui::Checkbox(label, &value);
        ImGui::PopStyleColor();
    };
    toggle("print", filter_print_, theme.color(ThemeField::Text));
    ImGui::SameLine();
    toggle("warn", filter_warn_, theme.color(ThemeField::Warning));
    ImGui::SameLine();
    toggle("error", filter_error_, theme.color(ThemeField::Danger));
    toggle("app", filter_app_, theme.color(ThemeField::Accent));

    const float available = ImGui::GetContentRegionAvail().y - 54.0f;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, available - 30.0f));

    if (ImGui::Button("copy output", ImVec2((ImGui::GetContentRegionAvail().x - 28.0f) / 2, 26))) {
        std::string text;
        {
            std::lock_guard lock(console_mutex_);
            for (const auto& line : console_) {
                text += "[" + line.level + "] " + line.text + "\n";
            }
        }
        ImGui::SetClipboardText(text.c_str());
        push("app", "output copied");
    }
    ImGui::SameLine(0, 8);
    if (ImGui::Button("clear", ImVec2(ImGui::GetContentRegionAvail().x - 14.0f, 26))) {
        std::lock_guard lock(console_mutex_);
        console_.clear();
    }

    ImGui::Unindent(14);
    ImGui::Dummy(ImVec2(0, 8));
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Workspace

#endif
void App::draw_workspace() {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(active_theme_, ThemeField::Background));
    ImGui::BeginChild("##editor-console", ImVec2(0, 0), false);
    draw_editor();
    draw_console();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#if 0 // 0.36.0 look: replaced by src/ui/look.cpp
void App::draw_tab_strip() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##tabs", ImVec2(0, 42), false, ImGuiWindowFlags_NoScrollbar);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float tab_bar_width = ImGui::GetWindowWidth();
    const bool compact = tab_bar_width < 760.0f;
    const float controls_width = compact ? 178.0f : 236.0f;

    ImGui::SetCursorPos(ImVec2(8, 8));
    for (int i = 0; i < static_cast<int>(tabs_.count()); ++i) {
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        const bool active = i == tabs_.active_index();
        const float tab_width = compact
            ? std::clamp(ImGui::CalcTextSize(tab.name.c_str()).x + 46.0f, 84.0f, 132.0f)
            : std::clamp(ImGui::CalcTextSize(tab.name.c_str()).x + 62.0f, 120.0f, 230.0f);
        if (compact && ImGui::GetCursorPosX() + tab_width > tab_bar_width - controls_width - 36.0f) {
            break;
        }
        ImGui::PushID(i);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##tab", ImVec2(tab_width, 30));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            const float mouse = ImGui::GetIO().MousePos.x;
            if (mouse > pos.x + tab_width - 24.0f) {
                close_tab(i);
                ImGui::PopID();
                break;
            }
            select_tab(i);
        }
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) close_tab(i);
        if (ImGui::BeginPopupContextItem("##tab-menu")) {
            if (ImGui::MenuItem(tab.pinned ? "unpin" : "pin")) pin_tab(i, !tab.pinned);
            if (ImGui::MenuItem("duplicate tab", "Ctrl+Shift+D")) duplicate_tab();
            if (ImGui::MenuItem("reopen closed tab")) reopen_closed_tab();
            if (ImGui::MenuItem("close")) close_tab(i);
            ImGui::EndPopup();
        }

        const ImU32 bg = active ? theme.color(ThemeField::SurfaceRaised)
                                : hovered ? theme.color(ThemeField::SurfaceHover)
                                          : theme.color(ThemeField::Background);
        draw->AddRectFilled(pos, ImVec2(pos.x + tab_width, pos.y + 30), bg, 6.0f);
        if (tab.pinned) {
            // Pinned marker: an accent bar on the left edge, the strip-order
            // anchor the right-click menu put there.
            draw->AddRectFilled(pos, ImVec2(pos.x + 3, pos.y + 30),
                                theme.color(ThemeField::Accent), 2.0f);
        }
        if (active) {
            draw->AddRectFilled(ImVec2(pos.x + 10, pos.y + 27),
                                ImVec2(pos.x + tab_width - 10, pos.y + 30),
                                theme.color(ThemeField::Accent), 2.0f);
        }
        draw->PushClipRect(pos, ImVec2(pos.x + tab_width - 34.0f, pos.y + 30), true);
        draw->AddText(ImVec2(pos.x + 12, pos.y + 7),
                      active ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim),
                      tab.name.c_str());
        draw->PopClipRect();
        if (tab.dirty) {
            draw->AddCircleFilled(ImVec2(pos.x + tab_width - 32, pos.y + 15), 3.0f,
                                  theme.color(ThemeField::Accent));
        }
        if (hovered || active) {
            draw->AddText(ImVec2(pos.x + tab_width - 16, pos.y + 6),
                          hovered ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextFaint),
                          "x");
        }
        ImGui::PopID();
        ImGui::SameLine(0, 4);
    }

    if (ImGui::Button("+", ImVec2(compact ? 26.0f : 30.0f, 30))) new_tab();
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::SetCursorPosY(15);
    if (!compact && ImGui::GetWindowWidth() > 900)
        ImGui::TextUnformatted("ctrl+n new · ctrl+w close · ctrl+p files");
    ImGui::PopStyleColor();

    ImGui::SetCursorPos(ImVec2(tab_bar_width - controls_width, 8));
    const float run_width = compact ? 58.0f : 86.0f;
    const float file_width = compact ? 50.0f : 66.0f;
    ImGui::PushStyleColor(ImGuiCol_Button, color_of(theme, ThemeField::Accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::AccentHover));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::AccentText));
    ImGui::BeginDisabled(executing_.load());
    if (ImGui::Button(executing_.load() ? "run..." : (compact ? "run" : "run  F5"),
                      ImVec2(run_width, 26)))
        execute();
    ImGui::EndDisabled();
    ImGui::PopStyleColor(3);
    ImGui::SameLine(0, 6);
    if (ImGui::Button("open", ImVec2(file_width, 26))) open_script();
    ImGui::SameLine(0, 6);
    if (ImGui::Button("save", ImVec2(file_width, 26))) save_script(false);


    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#endif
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
        // 0.99.0: keep the sticky header current; drawn after the editor so
        // it overlaps the top line when the cursor is deep in a block.
        sticky_header_ = sticky::header_above(before_text, before_offset);
        // Welcome panel: a fresh scratch tab shows the brand, a short line and
        // four quick actions instead of an empty grid. The editor child gets a
        // clear background so the panel on the parent draw list shows through.
        const EditorTab* welcome_tab = tabs_.active();
        const bool show_welcome =
            welcome_tab && design::welcome_visible(true, !welcome_tab->path.empty(),
                                                   !normalize_text(before_text).empty(), welcome_tab->dirty);
        if (show_welcome) ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (mono) ImGui::PushFont(mono, static_cast<float>(font_size_) * scale);
        editor.Render("##text");
        if (mono) ImGui::PopFont();
        if (show_welcome) ImGui::PopStyleColor();
        // Focus mode reads this: the editor child owning keyboard focus is the
        // "typing in the main editor" state that hides the chrome.
        editor_focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)) {
            apply_typing_helpers(editor, before_text, before_offset);
        }
        // 0.99.0: sticky header over the editor's first line, only when the
        // cursor sits at least 6 lines below the header (near the top it
        // would just duplicate what is already visible).
        if (!sticky_header_.text.empty() && sticky_header_.line > 0) {
            const int cursor_line = 1 + static_cast<int>(std::count(before_text.begin(),
                before_text.begin() + static_cast<std::ptrdiff_t>(std::min(before_offset, before_text.size())), '\n'));
            if (cursor_line - sticky_header_.line >= 6) {
                const float row_h = static_cast<float>(font_size_) * scale + 2.0f;
                const float pad_x = 12.0f;
                ImGui::SetCursorPos(ImVec2(pad_x, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, color_of(active_theme_, ThemeField::TextFaint));
                ImGui::PushClipRect(ImVec2(ImGui::GetWindowPos().x, ImGui::GetWindowPos().y),
                                    ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowWidth(),
                                           ImGui::GetWindowPos().y + row_h), true);
                ImGui::Text("%d %s", sticky_header_.line, sticky_header_.text.c_str());
                ImGui::PopClipRect();
                ImGui::PopStyleColor();
                ImGui::SetCursorPos(ImVec2(0, 0));
            }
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
                    // Brand mark: dark tile, open accent ring, amber core.
                    const float size = 52.0f;
                    const ImVec2 mc(cx, top + size * 0.5f);
                    dl->AddRectFilled(ImVec2(mc.x - size * 0.5f, mc.y - size * 0.5f),
                                      ImVec2(mc.x + size * 0.5f, mc.y + size * 0.5f),
                                      theme.color(ThemeField::SurfaceRaised), size * 0.28f);
                    dl->AddRect(ImVec2(mc.x - size * 0.5f, mc.y - size * 0.5f),
                                ImVec2(mc.x + size * 0.5f, mc.y + size * 0.5f),
                                with_alpha(theme.color(ThemeField::Accent), 0.55f), size * 0.28f, 0, 1.6f);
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
                    // Quick actions.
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
                    float bx = narrow ? cx - (104.0f + 100.0f + gap) * 0.5f : cx - total * 0.5f;
                    float by = top + size + 96.0f;
                    for (int a = 0; a < 4; ++a) {
                        if (narrow && a == 2) {
                            bx = cx - (100.0f + 124.0f + gap) * 0.5f;
                            by += 40.0f;
                        }
                        ImGui::SetCursorScreenPos(ImVec2(bx, by));
                        if (ui_button(theme, actions[a].id, actions[a].label, actions[a].w, 34.0f, actions[a].style,
                                      false, reduce_motion_)) {
                            if (a == 0) new_tab();
                            else if (a == 1) open_script();
                            else if (a == 2) open_hub();
                            else attach_sandbox();
                        }
                        bx += actions[a].w + gap;
                    }
                    // Keyboard hints.
                    const char* hints = "Ctrl+P command palette · Ctrl+K commands · F1 shortcuts";
                    const float hw = ImGui::CalcTextSize(hints).x;
                    dl->AddText(ImVec2(cx - hw * 0.5f, by + 54.0f), theme.color(ThemeField::TextFaint), hints);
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
        ImGui::TextUnformatted("no tab open.");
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

#if 0 // 0.36.0 look: replaced by src/ui/look.cpp
void App::draw_console() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##console", ImVec2(0, console_height_), false, ImGuiWindowFlags_NoScrollbar);

    ImGui::Indent(12);
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::TextUnformatted("output");
    ImGui::PopStyleColor();

    size_t warn_count = 0;
    size_t error_count = 0;
    {
        std::lock_guard lock(console_mutex_);
        for (const auto& line : console_) {
            if (line.level == "warn") ++warn_count;
            if (line.level == "error") ++error_count;
        }
    }
    if (warn_count) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
        ImGui::Text("%zu warn", warn_count);
        ImGui::PopStyleColor();
    }
    if (error_count) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::Text("%zu error", error_count);
        ImGui::PopStyleColor();
    }

    ImGui::SameLine(ImGui::GetWindowWidth() - 220);
    ImGui::Checkbox("follow", &follow_);
    ImGui::SameLine();
    if (ImGui::SmallButton("save")) save_console_output();
    ImGui::SameLine();
    if (ImGui::SmallButton("clear")) {
        std::lock_guard lock(console_mutex_);
        console_.clear();
    }

    ImGui::Unindent(12);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Background));
    ImGui::BeginChild("##log", ImVec2(0, 0), false);
    if (mono) ImGui::PushFont(mono, 0.0f);
    {
        std::lock_guard lock(console_mutex_);
        for (const auto& line : console_) {
            const bool visible = (line.level == "print" && filter_print_) ||
                                 (line.level == "warn" && filter_warn_) ||
                                 (line.level == "error" && filter_error_) ||
                                 (line.level != "print" && line.level != "warn" &&
                                  line.level != "error" && filter_app_);
            if (!visible) continue;
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            ImGui::TextUnformatted(line.time.c_str());
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, v4(level_color(theme, line.level)));
            ImGui::TextUnformatted(line.text.c_str());
            ImGui::PopStyleColor();
        }
    }
    if (follow_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::Dummy(ImVec2(0, 4));
    if (mono) ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void App::draw_status_bar() {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface));
    ImGui::BeginChild("##status", ImVec2(0, 30), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos(ImVec2(14, 7));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    float left_end = 14.0f;
    auto mark_left_end = [&]() {
        left_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 16.0f;
    };

    Session copy;
    std::string result;
    {
        std::lock_guard lock(session_mutex_);
        copy = session_;
        result = last_result_;
    }
    // Session totals (0.90.0): words and chars summed across every open tab
    // (the same counters as the word-count segment), computed each frame.
    std::vector<std::pair<size_t, size_t>> session_per_tab;
    for (const EditorTab& tab : tabs_.items())
        session_per_tab.emplace_back(fx::count_words(tab.text), fx::count_chars(tab.text));
    const std::string session_line = fx::session_word_line(session_per_tab);
    const float bar_width = ImGui::GetWindowWidth();
    const bool compact_status = bar_width < 760.0f;
    if (compact_status) {
        if (connected_.load()) {
            ImGui::Text("pid %u · %s", copy.pid,
                        copy.mode.empty() ? "core" : copy.mode.c_str());
        } else {
            ImGui::TextUnformatted("disconnected");
        }
        const int active_tab = tabs_.active_index();
        if (active_tab >= 0 && active_tab < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(active_tab);
            const TextEditor::Coordinates cursor = editor.GetCursorPosition();
            const std::string document = editor.GetText();
            const bool uses_crlf = document.find("\r\n") != std::string::npos;
            ImGui::SameLine();
            ImGui::Text(" · ln %d, col %d · %s", cursor.mLine + 1, cursor.mColumn + 1,
                        uses_crlf ? "crlf" : "lf");
        }
        if (!session_line.empty()) {
            ImGui::SameLine();
            ImGui::Text(" · %s", session_line.c_str());
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::SurfaceRaised));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Accent));
        ImGui::SetCursorPos(ImVec2(std::max(14.0f, bar_width - 64.0f), 4));
        if (ImGui::Button(("v" + std::string(version())).c_str())) updates_open_ = true;
        if (ImGui::IsItemHovered()) {
            const std::string schedule = update_schedule::next_check_line(
                static_cast<int64_t>(std::time(nullptr)), last_update_check_at_);
            ImGui::SetTooltip("check for updates\n%s", schedule.c_str());
        }
        ImGui::PopStyleColor(3);
        ImGui::PopStyleColor();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        return;
    }
    if (connected_.load()) {
        ImGui::Text("attached · pid %u · %s", copy.pid, copy.mode.empty() ? "core" : copy.mode.c_str());
    } else if (inject::game_loaded(targets_)) {
        ImGui::TextUnformatted(("disconnected · " + inject::game_detected_label(targets_)).c_str());
    } else {
        ImGui::TextUnformatted("disconnected · F5 runs in the sandbox");
    }
    mark_left_end();
    if (!result.empty()) {
        ImGui::SameLine();
        ImGui::Text(" · %s", result.c_str());
        mark_left_end();
    }
    const int active = tabs_.active_index();
    if (active >= 0 && active < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(active);
        const TextEditor::Coordinates cursor = editor.GetCursorPosition();
        ImGui::SameLine();
        ImGui::Text(" · ln %d, col %d", cursor.mLine + 1, cursor.mColumn + 1);
        mark_left_end();
        // Session totals (0.90.0): muted, only when more than one tab is open
        // — a lone tab's own tally already sits in the word-count segment.
        if (!session_line.empty()) {
            ImGui::SameLine();
            ImGui::Text(" · %s", session_line.c_str());
            mark_left_end();
        }
        if (editor.HasSelection()) {
            ImGui::SameLine();
            ImGui::Text(" · sel %zu", editor.GetSelectedText().size());
            mark_left_end();
        }
        const std::string document = editor.GetText();
        const bool uses_crlf = document.find("\r\n") != std::string::npos;
        ImGui::SameLine();
        ImGui::Text(" · %s", uses_crlf ? "crlf" : "lf");
        mark_left_end();
        const std::string encoding_badge = encoding::status_badge(document);
        if (!encoding_badge.empty()) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Accent));
            ImGui::Text(" · %s", encoding_badge.c_str());
            ImGui::PopStyleColor();
            mark_left_end();
        }
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(active)];
        const size_t marks = cae::bookmarks::inside(tab.bookmarks, editor.GetTotalLines()).size();
        if (marks > 0) {
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Accent));
            ImGui::Text(" · bm %zu", marks);
            ImGui::PopStyleColor();
            mark_left_end();
        }
    }
    const std::string queue_text = cae::runqueue::progress_text(run_queue_);
    if (!queue_text.empty()) {
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Accent));
        ImGui::Text(" · %s", queue_text.c_str());
        ImGui::PopStyleColor();
        mark_left_end();
    }
    // Tab history hint: the tab restored at launch and updated on every switch.
    // Deliberately toast-free: it is ambient state, not an event.
    if (!last_tab_hint_.empty()) {
        ImGui::SameLine();
        ImGui::Text(" · last tab: %s", last_tab_hint_.c_str());
        mark_left_end();
    }

    const char* hint =
        bar_width >= 1340.0f
            ? "F5 run · Ctrl+S save · Ctrl+G line · Ctrl+P files · Ctrl+Space complete · Ctrl+= zoom"
            : bar_width >= 1160.0f ? "F5 run · Ctrl+P files · Ctrl+Space complete"
                                   : "F5 run · Ctrl+P files";
    const float hint_width = ImGui::CalcTextSize(hint).x;
    const float version_width = ImGui::CalcTextSize("v0.0.0").x;
    const float x =
        std::max(left_end, bar_width - hint_width - version_width - 46.0f);

    ImGui::SetCursorPos(ImVec2(x, 7));
    ImGui::TextUnformatted(hint);
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, color_of(theme, ThemeField::SurfaceRaised));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Accent));
    if (ImGui::Button(("v" + std::string(version())).c_str())) updates_open_ = true;
    if (ImGui::IsItemHovered()) {
        const std::string schedule = update_schedule::next_check_line(
            static_cast<int64_t>(std::time(nullptr)), last_update_check_at_);
        ImGui::SetTooltip("check for updates\n%s", schedule.c_str());
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleColor();

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

// ---------------------------------------------------------------------------
// Updates

#endif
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

#if 0 // 0.36.0 look: replaced by src/ui/look.cpp
void App::draw_toasts() {
    if (toasts_.empty()) return;
    const Theme& theme = active_theme_;
    const ULONGLONG now = GetTickCount64();
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                 [now](const Toast& toast) { return toast.until <= now; }),
                  toasts_.end());
    if (toasts_.empty()) return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 base(viewport->WorkPos.x + viewport->WorkSize.x - 24.0f,
                      viewport->WorkPos.y + viewport->WorkSize.y - 24.0f);
    for (size_t i = 0; i < toasts_.size(); ++i) {
        const Toast& toast = toasts_[toasts_.size() - 1 - i];
        ImGui::SetNextWindowPos(
            ImVec2(base.x, base.y - static_cast<float>(i) * 44.0f), ImGuiCond_Always,
            ImVec2(1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::SurfaceRaised, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border,
                              toast.error ? color_of(theme, ThemeField::Danger)
                                          : color_of(theme, ThemeField::BorderStrong));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 8));
        ImGui::Begin("##toast", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoInputs |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::TextUnformatted(toast.text.c_str());
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
#endif
// Find bar

namespace {

std::string lower_ascii(std::string text) {
    for (char& item : text) {
        if (item >= 'A' && item <= 'Z') item = static_cast<char>(item - 'A' + 'a');
    }
    return text;
}

TextEditor::Coordinates coordinates_for_offset(const std::string& text, size_t offset) {
    TextEditor::Coordinates result;
    offset = std::min(offset, text.size());
    for (size_t i = 0; i < offset; ++i) {
        if (text[i] == '\n') {
            ++result.mLine;
            result.mColumn = 0;
        } else {
            ++result.mColumn;
        }
    }
    return result;
}

size_t offset_for_coordinates(const std::string& text,
                              const TextEditor::Coordinates& coordinates) {
    int line = 0;
    size_t offset = 0;
    while (offset < text.size() && line < coordinates.mLine) {
        if (text[offset] == '\n') ++line;
        ++offset;
    }
    if (offset + static_cast<size_t>(std::max(0, coordinates.mColumn)) > text.size()) {
        return text.size();
    }
    return offset + static_cast<size_t>(std::max(0, coordinates.mColumn));
}

} // namespace

void App::find_next(bool backwards) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size()) || find_buffer_.empty()) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const std::string haystack = find_match_case_ ? text : lower_ascii(text);
    const std::string needle = find_match_case_ ? find_buffer_ : lower_ascii(find_buffer_);
    const size_t length = needle.size();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    constexpr size_t kNone = std::string::npos;

    size_t position = kNone;
    const bool at_match_end = cursor >= length && cursor <= text.size() &&
                              haystack.compare(cursor - length, length, needle) == 0;
    if (backwards) {
        const size_t limit = at_match_end ? cursor - length : cursor;
        if (limit > 0) position = haystack.rfind(needle, limit - 1);
        if (position == kNone) position = haystack.rfind(needle);
    } else {
        if (cursor < haystack.size()) position = haystack.find(needle, cursor);
        if (position == kNone) position = haystack.find(needle, 0);
    }
    if (position == kNone) {
        find_status_ = "no matches";
        return;
    }

    const TextEditor::Coordinates start = coordinates_for_offset(text, position);
    const TextEditor::Coordinates end = coordinates_for_offset(text, position + length);
    editor.SetSelection(start, end);
    editor.SetCursorPosition(end);
    find_status_ = "line " + std::to_string(start.mLine + 1);
}

void App::draw_find_bar() {
    const Theme& theme = active_theme_;
    const float width = std::min(460.0f, ImGui::GetWindowWidth() - 24.0f);
    const float x = std::max(10.0f, ImGui::GetWindowWidth() - width - 14.0f);
    ImGui::SetCursorPos(ImVec2(x, 10.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, color_of(theme, ThemeField::Surface, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
    ImGui::BeginChild("##find-bar", ImVec2(width, 108), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    auto refresh_count = [&]() {
        const int idx = tabs_.active_index();
        if (find_buffer_.empty() || idx < 0 || idx >= static_cast<int>(editors_.size())) {
            find_status_.clear();
            return;
        }
        const size_t count = replace::count_matches(editor_at(idx).GetText(), find_buffer_,
                                                    find_match_case_);
        find_status_ = count == 0 ? "no matches"
                                  : std::to_string(count) + (count == 1 ? " match" : " matches");
    };

    ImGui::SetNextItemWidth(width - 200.0f);
    if (find_focus_) {
        ImGui::SetKeyboardFocusHere();
        find_focus_ = false;
    }
    const bool submitted =
        ImGui::InputTextWithHint("##find-input", "find in file", &find_buffer_,
                                 ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemEdited()) refresh_count();
    if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        find_open_ = false;
        ImGui::SetWindowFocus("##text");
    }
    if (submitted) {
        find_next(!ImGui::GetIO().KeyShift);
        find_focus_ = true;
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##find-case", "Aa", 34.0f, 28.0f, find_match_case_ ? 4 : 0, false, reduce_motion_)) {
        find_match_case_ = !find_match_case_;
        refresh_count();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match case");
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-up", "up", 36.0f, 28.0f, 0, false, reduce_motion_)) {
        find_next(true);
        find_focus_ = true;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-down", "down", 46.0f, 28.0f, 0, false, reduce_motion_)) {
        find_next(false);
        find_focus_ = true;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-close", "x", 28.0f, 28.0f, 2, false, reduce_motion_)) find_open_ = false;

    ImGui::SetNextItemWidth(width - 240.0f);
    if (replace_focus_) {
        ImGui::SetKeyboardFocusHere();
        replace_focus_ = false;
    }
    const bool replace_submitted =
        ImGui::InputTextWithHint("##replace-input", "replace with", &replace_buffer_,
                                 ImGuiInputTextFlags_EnterReturnsTrue);
    if (replace_submitted) replace_one();
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##find-replace", "replace", 64.0f, 28.0f, 0, false, reduce_motion_)) replace_one();
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-all", "all", 36.0f, 28.0f, 0, false, reduce_motion_)) replace_all_matches();
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-preview", "preview", 66.0f, 28.0f, 2, false, reduce_motion_)) open_replace_preview();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("replace preview · matches, lines and rows");

    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    if (find_status_.empty()) {
        ImGui::TextUnformatted("enter next · F3 next · Shift+F3 back · Ctrl+H replace");
    } else {
        ImGui::TextUnformatted(find_status_.c_str());
    }
    ImGui::PopStyleColor();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void App::replace_one() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size()) || find_buffer_.empty()) {
        find_status_ = "enter text to find";
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    size_t search_from = cursor;
    if (editor.HasSelection()) {
        const std::string selected = editor.GetSelectedText();
        const bool same = find_match_case_ ? selected == find_buffer_
                                           : lower_ascii(selected) == lower_ascii(find_buffer_);
        if (same && cursor >= selected.size()) search_from = cursor - selected.size();
    }
    const replace::Result result =
        replace::replace_next(text, search_from, find_buffer_, replace_buffer_, find_match_case_);
    if (!result.ok) {
        find_status_ = "no matches";
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start = coordinates_for_offset(result.text, result.offset);
    const TextEditor::Coordinates end =
        coordinates_for_offset(result.text, result.offset + result.length);
    editor.SetSelection(start, end);
    editor.SetCursorPosition(end);
    sync_active_tab();
    touch_state();
    find_status_ = "replaced · line " + std::to_string(start.mLine + 1);
}

void App::replace_all_matches() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size()) || find_buffer_.empty()) {
        find_status_ = "enter text to find";
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const replace::Result result =
        replace::replace_all(text, find_buffer_, replace_buffer_, find_match_case_);
    if (!result.ok || result.count == 0) {
        find_status_ = "no matches";
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start = coordinates_for_offset(result.text, result.offset);
    const TextEditor::Coordinates end =
        coordinates_for_offset(result.text, result.offset + result.length);
    editor.SetSelection(start, end);
    editor.SetCursorPosition(end);
    sync_active_tab();
    touch_state();
    find_status_ = std::to_string(result.count) + " replaced";
    toast(find_status_, fx::ToastKind::Success);
    while (toasts_.size() > 4) toasts_.erase(toasts_.begin());
    const std::string param = find_buffer_ + '\x1f' + replace_buffer_ + '\x1f' +
                              (find_match_case_ ? "1" : "0");
    record_transform("replace_all", "replace all", param, before, now_ms() - t0);
}

void App::duplicate_current_line() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    const editops::DupResult result = editops::duplicate_line(text, cursor);
    if (!result.ok) return;
    editor.SetText(result.text);
    editor.SetCursorPosition(coordinates_for_offset(result.text, result.cursor));
    sync_active_tab();
    touch_state();
}

void App::apply_bookmark_markers(int tab_index) {
    if (tab_index < 0 || tab_index >= static_cast<int>(editors_.size())) return;
    if (tab_index >= static_cast<int>(tabs_.count())) return;
    TextEditor& editor = editor_at(tab_index);
    const EditorTab& tab = tabs_.items()[static_cast<size_t>(tab_index)];
    TextEditor::Breakpoints marks;
    for (int line : cae::bookmarks::inside(tab.bookmarks, editor.GetTotalLines())) {
        marks.insert(line + 1); // the widget keys its markers by 1-based line
    }
    editor.SetBreakpoints(marks);
}

void App::toggle_bookmark() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    const int line = editor_at(index).GetCursorPosition().mLine;
    const bool was_marked = std::find(tab.bookmarks.begin(), tab.bookmarks.end(), line) != tab.bookmarks.end();
    const bool marked = cae::bookmarks::toggle(tab.bookmarks, line);
    if (!marked && !was_marked) {
        toast("bookmark list full (64)");
        return;
    }
    apply_bookmark_markers(index);
    touch_state();
    const std::string what = "line " + std::to_string(line + 1);
    toast(marked ? "bookmark " + what : "bookmark removed " + what);
}

void App::bookmark_step(int direction) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    const EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    const int line_count = editor_at(index).GetTotalLines();
    const std::vector<int> lines = cae::bookmarks::inside(tab.bookmarks, line_count);
    if (lines.empty()) {
        toast("no bookmarks");
        return;
    }
    const int from = editor_at(index).GetCursorPosition().mLine;
    const int target = direction < 0 ? cae::bookmarks::previous(lines, from)
                                     : cae::bookmarks::next(lines, from);
    if (target < 0) return;
    editor_at(index).SetCursorPosition(TextEditor::Coordinates(target, 0));
    toast("bookmark line " + std::to_string(target + 1));
}

void App::clear_bookmarks() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    if (tab.bookmarks.empty()) {
        toast("no bookmarks");
        return;
    }
    cae::bookmarks::clear(tab.bookmarks);
    apply_bookmark_markers(index);
    touch_state();
    toast("bookmarks cleared");
}

void App::jump_to_line_in_tab(int tab_index, int line) {
    if (tab_index < 0 || tab_index >= static_cast<int>(tabs_.count())) return;
    select_tab(tab_index);
    if (tab_index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(tab_index);
    const int target = std::clamp(line, 0, std::max(0, editor.GetTotalLines() - 1));
    editor.SetCursorPosition(TextEditor::Coordinates(target, 0));
}

void App::open_outline() {
    palette_open();
    palette_query_ = "fn ";
    palette_focus_ = true;
}

void App::selection_range(TextEditor& editor, const std::string& text, size_t& start, size_t& end) {
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    start = cursor;
    end = cursor;
    if (!editor.HasSelection()) return;
    const std::string selected = editor.GetSelectedText();
    if (cursor + selected.size() <= text.size() &&
        text.compare(cursor, selected.size(), selected) == 0) {
        start = cursor;
        end = cursor + selected.size();
    } else if (cursor >= selected.size() &&
               text.compare(cursor - selected.size(), selected.size(), selected) == 0) {
        start = cursor - selected.size();
        end = cursor;
    }
}

void App::toggle_comment_current() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::CommentResult result = editops::toggle_comment(text, start, end);
    if (!result.ok) return;
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    if (result.sel_start != result.sel_end) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(end_pos);
    sync_active_tab();
    touch_state();
    toast(result.commented ? "commented" : "uncommented", fx::ToastKind::Success, 1600);
    record_transform("comment", "toggle comment", {}, before, now_ms() - t0);
}

void App::goto_matching_bracket() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    const brackets::Match found = brackets::match(text, cursor);
    if (!found.ok) {
        toast(found.error.empty() ? "no matching bracket" : found.error);
        return;
    }
    editor.SetCursorPosition(coordinates_for_offset(text, found.to));
    toast(std::string("matched ") + found.open + " ... " + found.close);
}

void App::sort_lines_current(bool descending) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::sort_lines(text, start, end, descending);
    if (!result.ok) return;
    if (!result.changed) {
        toast("already in order");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(start_pos);
    sync_active_tab();
    touch_state();
    toast(descending ? "sorted z-a" : "sorted a-z");
    record_transform(descending ? "sort_za" : "sort_az",
                     descending ? "sort lines z-a" : "sort lines a-z", {}, before,
                     now_ms() - t0);
}

void App::sort_lines_by_length_current() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::sort_lines_by_length(text, start, end, false);
    if (!result.ok) return;
    if (!result.changed) {
        toast("already sorted by length");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(start_pos);
    sync_active_tab();
    touch_state();
    toast("sorted by length");
    record_transform("sort_length", "sort lines by length", {}, before, now_ms() - t0);
}

void App::dedupe_lines_current() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::dedupe_lines(text, start, end);
    if (!result.ok) return;
    if (!result.changed) {
        toast("no duplicate lines");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(start_pos);
    sync_active_tab();
    touch_state();
    toast("removed " + std::to_string(result.removed) +
          (result.removed == 1 ? " duplicate line" : " duplicate lines"));
    record_transform("dedupe", "remove duplicate lines", {}, before, now_ms() - t0);
}

void App::trim_whitespace_current() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::trim_trailing_whitespace(text, start, end);
    if (!result.ok) return;
    if (!result.changed) {
        toast("no trailing whitespace");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    if (result.sel_start != result.sel_end) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(end_pos);
    sync_active_tab();
    touch_state();
    toast("trimmed trailing whitespace");
    record_transform("trim", "trim trailing whitespace", {}, before, now_ms() - t0);
}

void App::move_lines_current(int direction) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::move_lines(text, start, end, direction);
    if (!result.ok) return;
    if (!result.changed) {
        toast(direction < 0 ? "already at the top" : "already at the bottom");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    const bool has_range = result.sel_start != result.sel_end;
    if (has_range) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(has_range ? end_pos : start_pos);
    sync_active_tab();
    touch_state();
    toast(direction < 0 ? "moved lines up" : "moved lines down");
}

void App::indent_current(bool outdent) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result =
        outdent ? editops::outdent_lines(text, start, end) : editops::indent_lines(text, start, end);
    if (!result.ok) return;
    if (!result.changed) {
        toast(outdent ? "no indent to remove" : "nothing to indent");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    const bool has_range = result.sel_start != result.sel_end;
    if (has_range) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(has_range ? end_pos : start_pos);
    sync_active_tab();
    touch_state();
    toast(outdent ? "outdented" : "indented");
}

void App::line_endings_current(bool crlf) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::normalize_line_endings(text, start, end, crlf);
    if (!result.ok) return;
    if (!result.changed) {
        toast(crlf ? "already crlf" : "already lf");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    if (result.sel_start != result.sel_end) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(end_pos);
    sync_active_tab();
    touch_state();
    toast(crlf ? "line endings: crlf" : "line endings: lf");
    record_transform(crlf ? "line_crlf" : "line_lf",
                     crlf ? "line endings: crlf" : "line endings: lf", {}, before,
                     now_ms() - t0);
}

void App::final_newline_current(bool present) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    const editops::LinesResult result = editops::final_newline(text, start, end, present);
    if (!result.ok) return;
    if (!result.changed) {
        toast(present ? "final newline is already there" : "no final newline to remove");
        return;
    }
    editor.SetText(result.text);
    const TextEditor::Coordinates start_pos = coordinates_for_offset(result.text, result.sel_start);
    const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
    if (result.sel_start != result.sel_end) editor.SetSelection(start_pos, end_pos);
    editor.SetCursorPosition(end_pos);
    sync_active_tab();
    touch_state();
    toast(present ? "final newline added" : "final newline removed");
    record_transform(present ? "final_newline" : "final_no_newline",
                     present ? "ensure final newline" : "remove final newline", {}, before,
                     now_ms() - t0);
}

void App::preview_duplicate_line() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetCursorPosition(TextEditor::Coordinates(1, 4));
    duplicate_current_line();
}

void App::preview_comment_toggle() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetSelection(TextEditor::Coordinates(0, 0), TextEditor::Coordinates(2, 0));
    toggle_comment_current();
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

void App::apply_typing_helpers(TextEditor& editor, const std::string& before_text,
                                size_t before_offset) {
    const std::string after_text = editor.GetText();
    const size_t after_offset = offset_for_coordinates(after_text, editor.GetCursorPosition());
    editops::TypingResult result;
    char typed = 0;
    if (after_text.size() == before_text.size() + 1) {
        // One character was typed (or replaced a selection): only auto-pair a
        // pure single-character insertion at the cursor.
        size_t at = 0;
        while (at < before_text.size() && before_text[at] == after_text[at]) ++at;
        if (at == before_offset && after_offset == at + 1 &&
            after_text.compare(0, at, before_text, 0, at) == 0 &&
            after_text.compare(at + 1, std::string::npos, before_text, at, std::string::npos) == 0) {
            typed = after_text[at];
            result = editops::auto_pair(after_text, after_offset, typed);
        }
    } else if (before_text.size() == after_text.size() + 1) {
        size_t at = 0;
        while (at < after_text.size() && before_text[at] == after_text[at]) ++at;
        if (before_offset == at + 1 && after_offset == at &&
            before_text.compare(0, at, after_text, 0, at) == 0 &&
            before_text.compare(at + 1, std::string::npos, after_text, at, std::string::npos) == 0) {
            result = editops::pair_backspace(after_text, after_offset, before_text[at]);
        }
    }
    if (!result.changed && ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        result = editops::auto_indent(after_text, after_offset);
    }
    if (result.ok && result.changed) {
        editor.SetText(result.text);
        editor.SetCursorPosition(coordinates_for_offset(result.text, result.cursor));
        sync_active_tab();
        touch_state();
    }
    // Typing a dot, a colon or a quote opens the suggestion list when there
    // is something to suggest (members, services, classes).
    if (typed == '.' || typed == ':' || typed == '"' || typed == '\'') {
        complete_open_at_cursor(true);
    }
}

void App::open_goto() {
    goto_open_ = true;
    goto_focus_ = true;
    goto_query_.clear();
    goto_status_.clear();
}

void App::draw_goto() {
    if (!goto_open_) return;
    const Theme& theme = active_theme_;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(420.0f, viewport->WorkSize.x - 40.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + 96.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, 400.0f));
    ImGui::SetNextWindowSize(ImVec2(width, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
    if (ImGui::Begin("##goto", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(-1.0f);
        if (goto_focus_) {
            ImGui::SetKeyboardFocusHere();
            goto_focus_ = false;
        }
        const bool submitted = ImGui::InputTextWithHint(
            "##goto-input", "go to line · enter jumps · esc closes", &goto_query_,
            ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) goto_open_ = false;
        if (submitted && goto_open_) {
            const int idx = tabs_.active_index();
            if (idx < 0 || idx >= static_cast<int>(editors_.size())) {
                goto_status_ = "no tab open";
            } else {
                TextEditor& editor = editor_at(idx);
                const int line = nav::goto_line(goto_query_, editor.GetTotalLines());
                if (line < 0) {
                    goto_status_ =
                        "enter a line from 1 to " + std::to_string(std::max(1, editor.GetTotalLines()));
                } else {
                    editor.SetCursorPosition(TextEditor::Coordinates(line, 0));
                    goto_open_ = false;
                    toast("line " + std::to_string(line + 1), fx::ToastKind::Info, 1800);
                }
            }
        }
        if (goto_open_) {
            ImGui::Dummy(ImVec2(0, 2));
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            if (goto_status_.empty()) {
                ImGui::TextUnformatted("the cursor moves to the first column");
            } else {
                ImGui::TextUnformatted(goto_status_.c_str());
            }
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

// ---------------------------------------------------------------------------
// Find in all tabs (Ctrl+Shift+F)

std::vector<cae::search::Source> App::tab_search_sources() {
    std::vector<cae::search::Source> sources;
    const int count = std::min<int>(static_cast<int>(tabs_.items().size()),
                                    static_cast<int>(editors_.size()));
    tab_search_names_.clear();
    sources.reserve(static_cast<size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        tab_search_names_.push_back(tab.name + (tab.dirty ? " *" : ""));
        sources.push_back({tab.name, editor_at(i).GetText()});
    }
    return sources;
}

void App::refresh_tab_search() {
    tab_search_result_ = search::find_all(tab_search_sources(), tab_search_query_,
                                          tab_search_match_case_);
    tab_search_status_ = tab_search_query_.empty() ? "type to search every open tab"
                                                   : search::summarize(tab_search_result_);
    const int shown = static_cast<int>(tab_search_result_.matches.size());
    if (tab_search_selected_ >= shown) tab_search_selected_ = std::max(0, shown - 1);
}

void App::open_tab_search() {
    tab_search_open_ = true;
    tab_search_focus_ = true;
    refresh_tab_search();
}

void App::jump_to_tab_match(int match_index) {
    if (match_index < 0 || match_index >= static_cast<int>(tab_search_result_.matches.size())) return;
    const search::Match match = tab_search_result_.matches[static_cast<size_t>(match_index)];
    if (match.source >= tabs_.count() || match.source >= editors_.size()) return;
    select_tab(static_cast<int>(match.source));
    TextEditor& editor = editor_at(static_cast<int>(match.source));
    editor.SetCursorPosition(TextEditor::Coordinates(match.line, match.column));
    tab_search_open_ = false;
    const std::string where =
        (match.source < tab_search_names_.size() ? tab_search_names_[match.source]
                                                 : std::string("tab")) +
        ":" + std::to_string(match.line + 1);
    toast(where);
}

void App::draw_tab_search() {
    if (!tab_search_open_) return;
    const Theme& theme = active_theme_;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(660.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(440.0f, viewport->WorkSize.y - 140.0f);
    const ModalSpec spec{"##tab-search", "Find in all tabs", "Enter jumps · Esc closes", width, height,
                         &tab_search_open_, false, false, 96.0f};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (tab_search_focus_) {
        ImGui::SetKeyboardFocusHere();
        tab_search_focus_ = false;
    }
    ImGui::SetNextItemWidth(avail - 56.0f);
    const bool edited = ImGui::InputTextWithHint("##tab-search-input", "type a word to find in every open tab",
                                                 &tab_search_query_);
    if (edited) refresh_tab_search();
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-case", "Aa", 46.0f, 28.0f, tab_search_match_case_ ? 4 : 0, false, reduce_motion_)) {
        tab_search_match_case_ = !tab_search_match_case_;
        refresh_tab_search();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match case");
    ImGui::Dummy(ImVec2(avail, 2.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
    ImGui::TextUnformatted(tab_search_status_.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && !tab_search_result_.matches.empty()) {
        tab_search_selected_ =
            (tab_search_selected_ + 1) % static_cast<int>(tab_search_result_.matches.size());
    } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && !tab_search_result_.matches.empty()) {
        tab_search_selected_ =
            (tab_search_selected_ + static_cast<int>(tab_search_result_.matches.size()) - 1) %
            static_cast<int>(tab_search_result_.matches.size());
    } else if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) &&
               !tab_search_result_.matches.empty()) {
        jump_to_tab_match(tab_search_selected_);
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 40.0f);
    ImGui::BeginChild("##tab-search-list", ImVec2(avail, list_h), false);
    const int total = static_cast<int>(tab_search_result_.matches.size());
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (total == 0) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 70.0f), row_w,
                 tab_search_query_.empty() ? "search every open tab" : "no matches",
                 tab_search_query_.empty() ? "the active tab and every other open tab are scanned"
                                           : "try a shorter word or turn off match case");
    }
    for (int row = 0; row < total; ++row) {
        const search::Match& match = tab_search_result_.matches[static_cast<size_t>(row)];
        const std::string name = match.source < tab_search_names_.size()
                                     ? tab_search_names_[match.source]
                                     : std::string("tab");
        const std::string where = name + ":" + std::to_string(match.line + 1) + ":" +
                                  std::to_string(match.column + 1);
        const bool selected = row == tab_search_selected_;
        ImGui::PushID(row);
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##tab-search-row", ImVec2(row_w, 30.0f));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) {
            tab_search_selected_ = row;
            if (ImGui::IsMouseDoubleClicked(0)) jump_to_tab_match(row);
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (selected) {
            draw->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + 30.0f),
                                with_alpha(theme.color(ThemeField::Accent), 0.14f), 8.0f);
            draw->AddRectFilled(ImVec2(row_pos.x, row_pos.y + 6.0f), ImVec2(row_pos.x + 3.0f, row_pos.y + 24.0f),
                                theme.color(ThemeField::Accent), 1.5f);
        } else if (hovered) {
            draw->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + 30.0f),
                                with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
        }
        const std::string where_shown = ellipsize_text(where, row_w * 0.42f, true);
        const float where_width = ImGui::CalcTextSize(where_shown.c_str()).x;
        const std::string preview = ellipsize_text(
            match.preview, std::max(40.0f, row_w - where_width - 28.0f), false);
        const ImVec2 text_pos(row_pos.x + 12.0f, row_pos.y + 6.0f);
        draw->AddText(text_pos, selected ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::TextFaint),
                      where_shown.c_str());
        draw->AddText(ImVec2(text_pos.x + where_width + 16.0f, text_pos.y), theme.color(ThemeField::Text),
                      preview.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "↑↓ move · Enter jump · Esc close");
    end_modal();
}

void App::preview_search() {
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    goto_open_ = false;
    tab_search_open_ = true;
    tab_search_focus_ = false;
    tab_search_match_case_ = false;
    // The earlier previews have already run replace-all on the demo, so the
    // query is a word the demo still holds after that pass.
    tab_search_query_ = "warn";
    tab_search_selected_ = 0;
    refresh_tab_search();
}

// ---------------------------------------------------------------------------
// Quick open palette

void App::palette_refresh() {
    palette_entries_.clear();
    palette_entries_.push_back({"new tab", "Ctrl+N", {}, "new"});
    palette_entries_.push_back({"open file...", "Ctrl+O", {}, "open"});
    palette_entries_.push_back({"save", "Ctrl+S", {}, "save"});
    palette_entries_.push_back({"save as...", "Ctrl+Alt+S", {}, "save_as"});
    palette_entries_.push_back({"run script", "F5", {}, "run"});
    palette_entries_.push_back({"attach sandbox", "Ctrl+Shift+S", {}, "sandbox"});
    palette_entries_.push_back({"attach to roblox", "Ctrl+Alt+R", {}, "roblox"});
    palette_entries_.push_back({"cycle accent preset", "Ctrl+T", {}, "cycle_accent"});
    palette_entries_.push_back({"cycle theme", "Ctrl+Alt+T", {}, "cycle_theme"});
    palette_entries_.push_back({"toggle rgb cycling", "Ctrl+Shift+R", {}, "toggle_rgb"});
    palette_entries_.push_back({"toggle focus mode", "Ctrl+Alt+F", {}, "toggle_focus"});
    palette_entries_.push_back({"disconnect", "", {}, "disconnect"});
    palette_entries_.push_back({"find in file", "Ctrl+F", {}, "find"});
    palette_entries_.push_back({"find in all tabs", "Ctrl+Shift+F", {}, "find_tabs"});
    palette_entries_.push_back({"replace in file", "Ctrl+H", {}, "replace"});
    palette_entries_.push_back({"go to line", "Ctrl+G", {}, "goto"});
    palette_entries_.push_back({"toggle bookmark", "Ctrl+F2", {}, "toggle_bookmark"});
    palette_entries_.push_back({"next bookmark", "F2", {}, "next_bookmark"});
    palette_entries_.push_back({"previous bookmark", "Shift+F2", {}, "prev_bookmark"});
    palette_entries_.push_back({"clear bookmarks", "active tab", {}, "clear_bookmarks"});
    palette_entries_.push_back({"functions in file", "Ctrl+Shift+O", {}, "outline"});
    palette_entries_.push_back({"duplicate line", "Ctrl+D", {}, "duplicate_line"});
    palette_entries_.push_back({"toggle comment", "Ctrl+/", {}, "toggle_comment"});
    palette_entries_.push_back({"go to matching bracket", "Ctrl+B · skips strings and comments", {}, "match_bracket"});
    palette_entries_.push_back({"sort lines a-z", "selection or whole file", {}, "sort_lines_asc"});
    palette_entries_.push_back({"sort lines z-a", "selection or whole file", {}, "sort_lines_desc"});
    palette_entries_.push_back({"sort lines by length", "selection or whole file", {}, "sort_lines_len"});
    palette_entries_.push_back({"remove duplicate lines", "selection or whole file", {}, "dedupe_lines"});
    palette_entries_.push_back({"trim trailing whitespace", "selection or whole file", {}, "trim_whitespace"});
    palette_entries_.push_back({"uppercase", "Ctrl+Shift+U · selection or whole file", {}, "case_upper"});
    palette_entries_.push_back({"lowercase", "Ctrl+Shift+L · selection or whole file", {}, "case_lower"});
    palette_entries_.push_back({"title case", "selection or whole file", {}, "case_title"});
    palette_entries_.push_back({"sentence case", "selection or whole file", {}, "case_sentence"});
    palette_entries_.push_back({"invert case", "Ctrl+Shift+I · selection or whole file", {}, "case_invert"});
    palette_entries_.push_back({"document statistics...", "lines, words, chars, bytes, longest line", {}, "stats"});
    palette_entries_.push_back({"encoding & bom...", "utf-8/utf-16, bom, nul bytes, line endings", {}, "encoding"});
    palette_entries_.push_back({"format preview...", "Shift+Alt+F · before/after rows for the active tab", {}, "format_preview"});
    palette_entries_.push_back({"format luau document", "reindent blocks, trim trailing spaces", {}, "format_document"});
    palette_entries_.push_back({"format luau lines", "selection or whole file", {}, "format_selection"});
    palette_entries_.push_back({"format on save " + std::string(format_on_save_ ? "on" : "off"),
                                format_on_save_ ? "formats the active tab before save and autosave"
                                                : "off; format the tab before save and autosave",
                                {}, "toggle_format_on_save"});
    palette_entries_.push_back({"strip utf-8 bom", "whole file", {}, "enc_strip_bom"});
    palette_entries_.push_back({"add utf-8 bom", "whole file", {}, "enc_add_bom"});
    palette_entries_.push_back({"decode utf-16 to utf-8", "utf-16 le/be with bom", {}, "enc_utf16_utf8"});
    palette_entries_.push_back({"move lines up", "Alt+Up", {}, "move_lines_up"});
    palette_entries_.push_back({"move lines down", "Alt+Down", {}, "move_lines_down"});
    palette_entries_.push_back({"indent lines", "Ctrl+]", {}, "indent_lines"});
    palette_entries_.push_back({"outdent lines", "Ctrl+[", {}, "outdent_lines"});
    palette_entries_.push_back({"line endings: lf", "whole file", {}, "endings_lf"});
    palette_entries_.push_back({"line endings: crlf", "whole file", {}, "endings_crlf"});
    palette_entries_.push_back({"ensure final newline", "whole file", {}, "newline_add"});
    palette_entries_.push_back({"remove final newline", "whole file", {}, "newline_remove"});
    palette_entries_.push_back({"toggle whitespace glyphs", "", {}, "whitespace"});
    palette_entries_.push_back({"clear console", "", {}, "clear_console"});
    palette_entries_.push_back({"copy console output", "", {}, "copy_output"});
    palette_entries_.push_back({"save console output", "workspace/output-*.txt", {}, "save_output"});
    palette_entries_.push_back({"zoom in", "Ctrl+=", {}, "zoom_in"});
    palette_entries_.push_back({"zoom out", "Ctrl+-", {}, "zoom_out"});
    palette_entries_.push_back({"reset zoom", "Ctrl+0", {}, "zoom_reset"});
    palette_entries_.push_back({"autosave " + std::string(autosave_enabled_ ? "on" : "off"),
                                autosave_enabled_ ? "saves changed files after 1.5 s idle"
                                                  : "saves changed files with a path after 1.5 s idle",
                                {}, "toggle_autosave"});
    palette_entries_.push_back({"autoexec " + std::string(autoexec_enabled_ ? "on" : "off"),
                                autoexec_enabled_ ? "runs workspace scripts on sandbox attach"
                                                  : "off; runs autoexec/*.lua on sandbox attach",
                                {}, "toggle_autoexec"});
    palette_entries_.push_back({"open settings...", "theme, opacity, attach, editor, tools", {}, "open_settings"});
    palette_entries_.push_back({"keyboard shortcuts", "F1 · every shortcut in the workspace", {}, "open_shortcuts"});
    palette_entries_.push_back({"toggle rgb accent " + std::string(active_theme_.id == "rgb" ? "off" : "on"),
                                "cycle the accent colour through the whole window", {}, "toggle_rgb"});
    palette_entries_.push_back({"toggle simple mode " + std::string(simple_mode_ ? "off" : "on"),
                                "simple hides the sidebar, advanced shows the full workspace", {}, "toggle_simple"});
    palette_entries_.push_back({"script hub...", "RoScripts and ScriptBlox", {}, "open_hub"});
    palette_entries_.push_back({"environment...", "executor functions the core provides", {}, "open_env"});
    palette_entries_.push_back({"diagnostics...", "core pid, uptime, init state, pipe", {}, "open_diag"});
    palette_entries_.push_back({"check updates...", "current version and the newest release", {}, "open_updates"});
    palette_entries_.push_back({"close other tabs", "", {}, "close_other_tabs"});
    palette_entries_.push_back({"close all tabs", "", {}, "close_all_tabs"});
    palette_entries_.push_back({"reopen closed tab", "Ctrl+Shift+T · most recently closed", {}, "reopen_tab"});
    palette_entries_.push_back({"reopen closed file", "Ctrl+Alt+O · most recently closed path", {}, "reopen_file"});
    palette_entries_.push_back({"open last recovery file", "newest recovery-*.lua in the temp directory", {}, "open_recovery_last"});
    palette_entries_.push_back({"clear recovery files", "deletes every recovery-*.lua snapshot", {}, "clear_recovery_files"});
    palette_entries_.push_back({"duplicate tab", "Ctrl+Shift+D · copy of the active tab", {}, "duplicate_tab"});
    palette_entries_.push_back({"toggle word wrap " + std::string(word_wrap_ ? "on" : "off"),
                                "Ctrl+Alt+W · editor wrap preference", {}, "toggle_word_wrap"});
    palette_entries_.push_back({"export settings", "workspace/caesium-settings.json", {}, "export_settings"});
    palette_entries_.push_back({"import settings", "workspace/caesium-settings.json", {}, "import_settings"});
    palette_entries_.push_back({"copy settings to clipboard", "settings as json", {}, "copy_settings_clipboard"});
    palette_entries_.push_back({"copy session summary", "activity log stats as one json line", {}, "copy_session_summary"});
    palette_entries_.push_back({"copy diagnostics", "version, attach preflight and target counts", {}, "copy_diagnostics_clipboard"});
    palette_entries_.push_back({"paste settings from clipboard", "settings as json", {}, "paste_settings_clipboard"});
    palette_entries_.push_back({"workspace presets...", "save, apply or delete presets", {}, "presets"});
    for (const auto& preset : presets_) {
        palette_entries_.push_back({"apply preset: " + preset.name,
                                    preset.theme + " · " + std::to_string(preset.tabs.size()) + " tabs",
                                    {}, "preset_apply:" + preset.name});
    }
    palette_entries_.push_back({"export presets", "workspace/caesium-presets.json", {}, "export_presets"});
    palette_entries_.push_back({"import presets", "workspace/caesium-presets.json", {}, "import_presets"});
    palette_entries_.push_back({"queue workspace scripts", "run every workspace script in order", {}, "queue_workspace"});
    palette_entries_.push_back({"clear run queue", "", {}, "queue_clear"});
    palette_entries_.push_back({"run queue history...", "finished jobs with duration and retry", {}, "queue_history"});
    palette_entries_.push_back({"clear run queue history", "", {}, "queue_history_clear"});
    palette_entries_.push_back({"replace preview...", "matches, lines and before/after rows", {}, "replace_preview"});
    palette_entries_.push_back({"edit history...", "size before/after, time and repeat", {}, "history"});
    palette_entries_.push_back({"clear edit history", "", {}, "history_clear"});
    palette_entries_.push_back({"next tab", "Ctrl+Tab", {}, "next_tab"});
    palette_entries_.push_back({"previous tab", "Ctrl+Shift+Tab", {}, "prev_tab"});

    for (const std::string& path : recent_) {
        if (!paths::file_exists(wide(path))) continue;
        palette_entries_.push_back({cae::recent::label(path), "recent · " + path, wide(path), "recent"});
    }

    for (size_t i = 0; i < tabs_.count(); ++i) {
        const EditorTab& tab = tabs_.items()[i];
        palette_entries_.push_back({"go to tab: " + tab.name + (tab.dirty ? " *" : ""),
                                    "tab " + std::to_string(i + 1), {}, "tab:" + std::to_string(i)});
    }

    // Functions of the active tab ("fn name"), jumped to on Enter, and the
    // bookmarked lines of every open tab ("bm tab:line") with a line preview.
    if (const EditorTab* active_tab = tabs_.active()) {
        const int active_index = tabs_.active_index();
        for (const auto& symbol : cae::outline::scan(active_tab->text)) {
            palette_entries_.push_back({"fn " + symbol.name,
                                        symbol.kind + " · line " + std::to_string(symbol.line + 1),
                                        {},
                                        "symbol:" + std::to_string(active_index) + ":" +
                                            std::to_string(symbol.line)});
        }
    }
    for (size_t i = 0; i < tabs_.count(); ++i) {
        const EditorTab& tab = tabs_.items()[i];
        for (int line : tab.bookmarks) {
            if (line < 0) continue;
            palette_entries_.push_back({"bm " + tab.name + ":" + std::to_string(line + 1),
                                        cae::outline::line_preview(tab.text, line),
                                        {},
                                        "bm:" + std::to_string(i) + ":" + std::to_string(line)});
        }
    }

    // Workspace files: anything the sandbox file API wrote and the usual
    // script extensions anywhere under the workspace folder.
    static const char* kExtensions[] = {".lua", ".luau", ".txt", ".json", ".md"};
    const std::wstring root_text = paths::join(data_root_.empty() ? paths::app_data_directory() : data_root_, L"workspace");
    std::error_code code;
    std::filesystem::recursive_directory_iterator it(std::filesystem::path(root_text), code);
    const std::filesystem::recursive_directory_iterator end;
    int added = 0;
    while (!code && it != end && added < 240) {
        const auto& entry = *it;
        it.increment(code);
        if (!entry.is_regular_file(code)) continue;
        const std::wstring name = entry.path().filename().wstring();
        const std::string name_utf8 = utf8(name);
        const std::string lower = lower_ascii(name_utf8);
        bool wanted = false;
        for (const char* extension : kExtensions) {
            const size_t length = std::strlen(extension);
            if (lower.size() >= length && lower.compare(lower.size() - length, length, extension) == 0) {
                wanted = true;
                break;
            }
        }
        if (!wanted) continue;
        std::error_code relative_code;
        const auto relative = std::filesystem::relative(entry.path(), std::filesystem::path(root_text),
                                                        relative_code);
        if (relative_code) continue;
        palette_entries_.push_back({name_utf8, "workspace/" + utf8(relative.generic_wstring()),
                                    entry.path().wstring(), "file"});
        ++added;
    }
}

void App::palette_open() {
    palette_refresh();
    palette_is_open_ = true;
    palette_focus_ = true;
    palette_query_.clear();
    palette_selected_ = 0;
    palette_refreshed_at_ = GetTickCount64();
}

void App::palette_activate(int match_index) {
    if (match_index < 0 || match_index >= static_cast<int>(palette_matches_.size())) return;
    const PaletteEntry chosen =
        palette_entries_[static_cast<size_t>(palette_matches_[static_cast<size_t>(match_index)])];
    palette_is_open_ = false;
    if (chosen.command == "new") new_tab();
    else if (chosen.command == "cycle_accent") cycle_accent_preset();
    else if (chosen.command == "cycle_theme") cycle_theme();
    else if (chosen.command == "toggle_rgb") toggle_rgb_cycle();
    else if (chosen.command == "open") open_script();
    else if (chosen.command == "save") save_script(false);
    else if (chosen.command == "save_as") save_script(true);
    else if (chosen.command == "run") execute();
    else if (chosen.command == "sandbox") attach_sandbox();
    else if (chosen.command == "roblox") attach_roblox();
    else if (chosen.command == "disconnect") disconnect();
    else if (chosen.command == "find") {
        find_open_ = true;
        find_focus_ = true;
        replace_focus_ = false;
        find_status_.clear();
    } else if (chosen.command == "find_tabs") {
        open_tab_search();
    } else if (chosen.command == "replace") {
        find_open_ = true;
        replace_focus_ = true;
        find_focus_ = false;
        find_status_.clear();
    } else if (chosen.command == "goto") {
        open_goto();
    } else if (chosen.command == "toggle_bookmark") {
        toggle_bookmark();
    } else if (chosen.command == "next_bookmark") {
        bookmark_step(1);
    } else if (chosen.command == "prev_bookmark") {
        bookmark_step(-1);
    } else if (chosen.command == "clear_bookmarks") {
        clear_bookmarks();
    } else if (chosen.command == "outline") {
        open_outline();
    } else if (chosen.command == "duplicate_line") {
        duplicate_current_line();
    } else if (chosen.command == "toggle_comment") {
        toggle_comment_current();
    } else if (chosen.command == "match_bracket") {
        goto_matching_bracket();
    } else if (chosen.command == "sort_lines_asc") {
        sort_lines_current(false);
    } else if (chosen.command == "sort_lines_desc") {
        sort_lines_current(true);
    } else if (chosen.command == "sort_lines_len") {
        sort_lines_by_length_current();
    } else if (chosen.command == "dedupe_lines") {
        dedupe_lines_current();
    } else if (chosen.command == "trim_whitespace") {
        trim_whitespace_current();
    } else if (chosen.command == "case_upper") {
        caseops_current(caseops::Mode::Upper);
    } else if (chosen.command == "case_lower") {
        caseops_current(caseops::Mode::Lower);
    } else if (chosen.command == "case_title") {
        caseops_current(caseops::Mode::Title);
    } else if (chosen.command == "case_sentence") {
        caseops_current(caseops::Mode::Sentence);
    } else if (chosen.command == "case_invert") {
        caseops_current(caseops::Mode::Invert);
    } else if (chosen.command == "stats") {
        open_stats();
    } else if (chosen.command == "encoding") {
        open_encoding();
    } else if (chosen.command == "enc_strip_bom") {
        encoding_current(encoding::Action::StripBom);
    } else if (chosen.command == "enc_add_bom") {
        encoding_current(encoding::Action::AddBom);
    } else if (chosen.command == "enc_utf16_utf8") {
        encoding_current(encoding::Action::DecodeUtf16);
    } else if (chosen.command == "move_lines_up") {
        move_lines_current(-1);
    } else if (chosen.command == "move_lines_down") {
        move_lines_current(1);
    } else if (chosen.command == "indent_lines") {
        indent_current(false);
    } else if (chosen.command == "outdent_lines") {
        indent_current(true);
    } else if (chosen.command == "endings_lf") {
        line_endings_current(false);
    } else if (chosen.command == "endings_crlf") {
        line_endings_current(true);
    } else if (chosen.command == "newline_add") {
        final_newline_current(true);
    } else if (chosen.command == "newline_remove") {
        final_newline_current(false);
    } else if (chosen.command == "whitespace") {
        const int active = tabs_.active_index();
        if (active >= 0 && active < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(active);
            editor.SetShowWhitespaces(!editor.IsShowingWhitespaces());
        }
    } else if (chosen.command == "clear_console") {
        std::lock_guard lock(console_mutex_);
        console_.clear();
    } else if (chosen.command == "copy_output") {
        std::vector<std::pair<std::string, std::string>> lines;
        {
            std::lock_guard lock(console_mutex_);
            for (const auto& line : console_) lines.emplace_back(line.level, line.text);
        }
        ImGui::SetClipboardText(cae::outfmt::format_lines(lines).c_str());
        push("app", "output copied");
    } else if (chosen.command == "save_output") {
        save_console_output();
    } else if (chosen.command == "zoom_in") {
        zoom_font(2);
    } else if (chosen.command == "zoom_out") {
        zoom_font(-2);
    } else if (chosen.command == "toggle_focus") {
        toggle_focus_mode();
    } else if (chosen.command == "zoom_reset") {
        reset_font();
    } else if (chosen.command == "toggle_autosave") {
        autosave_enabled_ = !autosave_enabled_;
        touch_state();
        push("app", std::string("autosave ") + (autosave_enabled_ ? "on" : "off"));
        toast(std::string("autosave ") + (autosave_enabled_ ? "on" : "off"));
    } else if (chosen.command == "toggle_autoexec") {
        autoexec_enabled_ = !autoexec_enabled_;
        touch_state();
        push("app", std::string("autoexec ") + (autoexec_enabled_ ? "on" : "off"));
        toast(std::string("autoexec ") + (autoexec_enabled_ ? "on" : "off"));
    } else if (chosen.command == "open_settings") {
        settings_open_ = true;
    } else if (chosen.command == "open_shortcuts") {
        shortcuts_open_ = true;
    } else if (chosen.command == "toggle_rgb") {
        const bool rgb_on = active_theme_.id == "rgb";
        preview_theme(rgb_on ? "carbon" : "rgb");
        touch_state();
        push("app", rgb_on ? "rgb accent off" : "rgb accent on");
    } else if (chosen.command == "toggle_simple") {
        simple_mode_ = !simple_mode_;
        touch_state();
        toast(simple_mode_ ? "simple mode" : "advanced mode");
    } else if (chosen.command == "open_hub") {
        open_hub();
    } else if (chosen.command == "open_env") {
        env_open_ = true;
    } else if (chosen.command == "open_diag") {
        diag_open_ = true;
    } else if (chosen.command == "open_updates") {
        updates_open_ = true;
    } else if (chosen.command == "close_other_tabs") {
        while (tabs_.count() > 1) {
            const int active = tabs_.active_index();
            close_tab(active == 0 ? 1 : 0);
        }
    } else if (chosen.command == "close_all_tabs") {
        while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
        close_tab(0);
    } else if (chosen.command == "reopen_tab") {
        reopen_closed_tab();
    } else if (chosen.command == "reopen_file") {
        reopen_closed_file();
    } else if (chosen.command == "open_recovery_last") {
        open_last_recovery_file();
    } else if (chosen.command == "clear_recovery_files") {
        clear_recovery_files();
    } else if (chosen.command == "duplicate_tab") {
        duplicate_tab();
    } else if (chosen.command == "toggle_word_wrap") {
        toggle_word_wrap();
    } else if (chosen.command == "export_settings") {
        export_settings();
    } else if (chosen.command == "import_settings") {
        import_settings();
    } else if (chosen.command == "copy_diagnostics_clipboard") {
        copy_diagnostics_clipboard();
    } else if (chosen.command == "copy_settings_clipboard") {
        copy_settings_clipboard();
    } else if (chosen.command == "copy_session_summary") {
        copy_session_summary();
    } else if (chosen.command == "paste_settings_clipboard") {
        paste_settings_clipboard();
    } else if (chosen.command == "presets") {
        open_presets();
    } else if (chosen.command == "export_presets") {
        export_presets();
    } else if (chosen.command == "import_presets") {
        import_presets();
    } else if (chosen.command == "queue_workspace") {
        queue_workspace_scripts();
    } else if (chosen.command == "queue_clear") {
        queue_clear();
    } else if (chosen.command == "queue_history") {
        open_queue_history();
    } else if (chosen.command == "queue_history_clear") {
        const bool had = !queue_history_.empty();
        cae::qh::clear(queue_history_);
        save_queue_history_file();
        toast(had ? "queue history cleared" : "queue history is empty");
    } else if (chosen.command == "format_preview") {
        open_format_preview();
    } else if (chosen.command == "format_document") {
        format_current(false);
    } else if (chosen.command == "format_selection") {
        format_current(true);
    } else if (chosen.command == "toggle_format_on_save") {
        format_on_save_ = !format_on_save_;
        touch_state();
        push("app", std::string("format on save ") + (format_on_save_ ? "on" : "off"));
        toast(std::string("format on save ") + (format_on_save_ ? "on" : "off"));
    } else if (chosen.command == "replace_preview") {
        open_replace_preview();
    } else if (chosen.command == "history") {
        open_history();
    } else if (chosen.command == "history_clear") {
        clear_history();
    } else if (chosen.command.rfind("preset_apply:", 0) == 0) {
        const std::string name = chosen.command.substr(13);
        if (const auto* preset = cae::presets::find(presets_, name)) apply_preset(*preset);
    } else if (chosen.command == "next_tab") {
        cycle_tab(1);
    } else if (chosen.command == "prev_tab") {
        cycle_tab(-1);
    } else if (chosen.command == "recent") {
        if (paths::file_exists(chosen.path)) {
            open_path(chosen.path);
        } else {
            recent_ = cae::recent::drop(recent_, chosen.path.empty() ? std::string() : utf8(chosen.path));
            touch_state();
            push("error", "recent file is gone: " + utf8(chosen.path));
        }
    } else if (chosen.command.rfind("tab:", 0) == 0) {
        select_tab(std::atoi(chosen.command.c_str() + 4));
    } else if (chosen.command.rfind("symbol:", 0) == 0 || chosen.command.rfind("bm:", 0) == 0) {
        const bool is_symbol = chosen.command.rfind("symbol:", 0) == 0;
        const size_t prefix = is_symbol ? 7u : 3u;
        const size_t colon = chosen.command.find(':', prefix);
        if (colon != std::string::npos) {
            const int tab_index = std::atoi(chosen.command.c_str() + prefix);
            const int line = std::atoi(chosen.command.c_str() + colon + 1);
            jump_to_line_in_tab(tab_index, line);
        }
    } else if (chosen.command == "file") {
        open_path(chosen.path);
    }
}

// Cuts a string with "..." until it fits in max_width pixels. keep_tail keeps
// the end (paths, file names); otherwise the start (commands) is kept.
std::string ellipsize_text(const std::string& text, float max_width, bool keep_tail) {
    if (max_width <= 0.0f) return {};
    if (ImGui::CalcTextSize(text.c_str()).x <= max_width) return text;
    std::string out = text;
    auto drop_front = [&]() {
        size_t cut = 1;
        while (cut < out.size() && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) ++cut;
        out.erase(0, cut);
    };
    auto drop_back = [&]() {
        size_t cut = 1;
        while (cut < out.size() &&
               (static_cast<unsigned char>(out[out.size() - cut]) & 0xC0) == 0x80) {
            ++cut;
        }
        out.erase(out.size() - cut);
    };
    while (!out.empty() &&
           ImGui::CalcTextSize(("..." + out).c_str()).x > max_width) {
        if (keep_tail) drop_front(); else drop_back();
    }
    return "..." + out;
}

// ---------------------------------------------------------------------------
// Command palette (Ctrl+K)

void App::command_refresh() {
    command_entries_.clear();
    // The recents section (0.75.0) rides on top: the last executed commands
    // first, then the full list. With an empty query the stable sort keeps
    // that order, so the section is a plain prefix of the shown rows.
    command_recent_count_ = static_cast<int>(palette_recents_.size());
    for (const fx::RecentCommand& row : palette_recents_) {
        command_entries_.push_back({row.label, row.detail, row.command});
    }
    for (const Theme& skin : themes()) {
        const bool current = &skin == &theme_at(theme_index_);
        command_entries_.push_back({std::string("switch theme: ") + skin.name,
                                    current ? "current skin" : "skin",
                                    "theme:" + skin.id});
    }
    command_entries_.push_back({"cycle accent preset", "Ctrl+T", "cycle_accent"});
    command_entries_.push_back({"cycle theme", "Ctrl+Alt+T", "cycle_theme"});
    command_entries_.push_back({"toggle rgb cycling", "Ctrl+Shift+R", "toggle_rgb"});
    command_entries_.push_back({"toggle focus mode", "Ctrl+Alt+F", "toggle_focus"});
    command_entries_.push_back({"duplicate tab", "Ctrl+Shift+D", "duplicate_tab"});
    command_entries_.push_back({"toggle word wrap", "Ctrl+Alt+W", "toggle_word_wrap"});
    command_entries_.push_back(
        {"open themes panel...", "skins, accent presets and rgb", "open_theme_panel"});
    command_entries_.push_back({"go to line", "Ctrl+G", "goto"});
    for (size_t i = 0; i < tabs_.count(); ++i) {
        const EditorTab& tab = tabs_.items()[i];
        command_entries_.push_back({"open tab: " + tab.name + (tab.dirty ? " *" : ""),
                                    "tab " + std::to_string(i + 1),
                                    "tab:" + std::to_string(i)});
    }
    command_entries_.push_back(
        {"check for updates...", "current version and the newest release", "open_updates"});
    command_entries_.push_back(
        {"open diagnostics...", "core pid, uptime, init state, pipe", "open_diag"});
    command_entries_.push_back(
        {"open activity log...", "last 200 events, filter and copy", "open_log"});
    command_entries_.push_back({"save settings", "writes settings.json now", "save_settings"});
    command_entries_.push_back(
        {"keyboard shortcuts", "F1 · every shortcut in the workspace", "open_shortcuts"});
}

void App::command_open() {
    command_refresh();
    command_open_ = true;
    command_focus_ = true;
    command_query_.clear();
    command_selected_ = 0;
}

void App::command_record_recent(const fx::CommandEntry& entry) {
    palette_recents_ = fx::palette_recents_push(std::move(palette_recents_),
                                                 fx::RecentCommand{entry.label, entry.detail,
                                                                   entry.command});
    touch_state();  // persisted with the debounced settings write
}

void App::command_activate(int match_index) {
    if (match_index < 0 || match_index >= static_cast<int>(command_matches_.size())) return;
    const fx::CommandEntry chosen =
        command_entries_[static_cast<size_t>(command_matches_[static_cast<size_t>(match_index)])];
    command_open_ = false;
    // Every executed command lands in the recents ring, deduped by command
    // id and capped at 5, whatever the dispatch below does with it.
    command_record_recent(chosen);
    if (chosen.command.rfind("theme:", 0) == 0) {
        preview_theme(chosen.command.substr(6));
        touch_state();
        toast("theme · " + active_theme_.name, fx::ToastKind::Success);
    } else if (chosen.command == "cycle_accent") {
        cycle_accent_preset();
    } else if (chosen.command == "cycle_theme") {
        cycle_theme();
    } else if (chosen.command == "toggle_rgb") {
        toggle_rgb_cycle();
    } else if (chosen.command == "toggle_focus") {
        toggle_focus_mode();
    } else if (chosen.command == "duplicate_tab") {
        duplicate_tab();
    } else if (chosen.command == "toggle_word_wrap") {
        toggle_word_wrap();
    } else if (chosen.command == "open_theme_panel") {
        theme_panel_open_ = true;
    } else if (chosen.command == "goto") {
        open_goto();
    } else if (chosen.command.rfind("tab:", 0) == 0) {
        select_tab(std::atoi(chosen.command.c_str() + 4));
    } else if (chosen.command == "open_updates") {
        updates_open_ = true;
    } else if (chosen.command == "open_diag") {
        diag_open_ = true;
    } else if (chosen.command == "open_log") {
        log_open_ = true;
    } else if (chosen.command == "save_settings") {
        save_state();
        toast("settings saved", fx::ToastKind::Success);
    } else if (chosen.command == "open_shortcuts") {
        shortcuts_open_ = true;
    }
}

void App::draw_command_palette() {
    if (!command_open_) return;
    const Theme& theme = active_theme_;

    command_matches_ = fx::command_palette_matches(command_entries_, command_query_, 10);
    const int shown = static_cast<int>(command_matches_.size());
    command_selected_ = std::clamp(command_selected_, 0, std::max(0, shown - 1));
    // The "recent" / "all commands" section headers only mean something over
    // the unfiltered list: an empty query shows the recents prefix first, any
    // query folds everything into one ranked list.
    const bool sections = command_query_.empty() && command_recent_count_ > 0;
    const float header_room = sections ? 44.0f : 0.0f;
    const float row_h = 32.0f;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(620.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(96.0f + std::max(1, shown) * row_h + header_room,
                                  viewport->WorkSize.y - 32.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + viewport->WorkSize.y * 0.42f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, color_of(theme, ThemeField::Background));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    if (ImGui::Begin("##commands", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 org = ImGui::GetWindowPos();
        const float ww = ImGui::GetWindowWidth();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        // Search row: a small magnifier and a borderless field on the surface.
        draw->AddCircle(ImVec2(org.x + 23.0f, org.y + 26.0f), 5.0f, theme.color(ThemeField::TextFaint), 16, 1.6f);
        draw->AddLine(ImVec2(org.x + 26.8f, org.y + 29.8f), ImVec2(org.x + 31.0f, org.y + 34.0f),
                      theme.color(ThemeField::TextFaint), 1.8f);
        ImGui::SetCursorPos(ImVec2(40.0f, 12.0f));
        ImGui::SetNextItemWidth(ww - 56.0f);
        if (command_focus_) {
            ImGui::SetKeyboardFocusHere();
            command_focus_ = false;
        }
        const bool submitted = ImGui::InputTextWithHint("##commands-input", "type a command...",
                                                        &command_query_,
                                                        ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            command_open_ = false;
        } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && shown > 0) {
            command_selected_ = fx::command_palette_step(command_selected_, shown, 1);
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && shown > 0) {
            command_selected_ = fx::command_palette_step(command_selected_, shown, -1);
        } else if ((submitted || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && shown > 0) {
            command_activate(command_selected_);
        }
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + 55.0f), ImVec2(org.x + ww - 1.0f, org.y + 56.0f),
                            theme.color(ThemeField::Border));
        float y = 62.0f;
        if (shown == 0) {
            draw->AddText(ImVec2(org.x + 22.0f, org.y + y + 6.0f), theme.color(ThemeField::TextFaint),
                          "no commands match");
        }
        for (int row = 0; row < shown; ++row) {
            const fx::CommandEntry& entry =
                command_entries_[static_cast<size_t>(command_matches_[static_cast<size_t>(row)])];
            ImGui::PushID(row);
            if (sections && (row == 0 || row == command_recent_count_)) {
                const char* head = row == 0 ? "Recent" : "All commands";
                if (bold) draw->AddText(bold, 15.0f * scale, ImVec2(org.x + 22.0f, org.y + y + 3.0f),
                                        theme.color(ThemeField::TextFaint), head);
                else draw->AddText(ImVec2(org.x + 22.0f, org.y + y + 3.0f), theme.color(ThemeField::TextFaint), head);
                y += 22.0f;
            }
            const ImVec2 pos(org.x + 8.0f, org.y + y);
            ImGui::SetCursorScreenPos(pos);
            ImGui::InvisibleButton("##row", ImVec2(ww - 16.0f, row_h));
            const bool hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) command_activate(row);
            const bool selected = row == command_selected_;
            if (selected) {
                draw->AddRectFilled(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                                    with_alpha(theme.color(ThemeField::Accent), 0.14f), 8.0f);
                draw->AddRectFilled(ImVec2(pos.x, pos.y + 7.0f), ImVec2(pos.x + 3.0f, pos.y + row_h - 7.0f),
                                    theme.color(ThemeField::Accent), 1.5f);
            } else if (hovered) {
                draw->AddRectFilled(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                                    with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
            }
            const float row_width = ww - 40.0f;
            const float max_detail = row_width * 0.55f;
            const std::string detail_shown = entry.detail.empty()
                                                 ? std::string()
                                                 : ellipsize_text(entry.detail, max_detail, true);
            const float detail_width =
                detail_shown.empty() ? 0.0f : ImGui::CalcTextSize(detail_shown.c_str()).x;
            const float max_label = std::max(
                40.0f, row_width - (detail_width > 0.0f ? detail_width + 28.0f : 8.0f));
            const std::string label_shown = ellipsize_text(entry.label, max_label, false);
            draw->AddText(ImVec2(org.x + 22.0f, pos.y + 7.0f),
                          selected ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim),
                          label_shown.c_str());
            if (!detail_shown.empty()) {
                draw->AddText(ImVec2(org.x + ww - 22.0f - detail_width, pos.y + 7.0f),
                              selected ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::TextFaint),
                              detail_shown.c_str());
            }
            ImGui::PopID();
            y += row_h;
        }
        // Footer hint bar.
        const float fy = height - 34.0f;
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + fy), ImVec2(org.x + ww - 1.0f, org.y + fy + 1.0f),
                            theme.color(ThemeField::Border));
        draw->AddText(ImVec2(org.x + 20.0f, org.y + fy + 9.0f), theme.color(ThemeField::TextFaint),
                      "↑↓ move · Enter run · Esc close");
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
}

void App::draw_palette() {
    if (!palette_is_open_) return;
    const Theme& theme = active_theme_;

    // Substring match over label and detail; commands stay above files/tabs
    // because they were inserted first and the sort is stable.
    palette_matches_.clear();
    const std::string query = lower_ascii(palette_query_);
    for (size_t i = 0; i < palette_entries_.size(); ++i) {
        if (query.empty() ||
            lower_ascii(palette_entries_[i].label).find(query) != std::string::npos ||
            lower_ascii(palette_entries_[i].detail).find(query) != std::string::npos) {
            palette_matches_.push_back(static_cast<int>(i));
        }
    }
    constexpr int kMaxShown = 10;
    const int shown = std::min<int>(static_cast<int>(palette_matches_.size()), kMaxShown);
    if (palette_selected_ >= shown) palette_selected_ = std::max(0, shown - 1);
    const float row_h = 32.0f;

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(600.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(96.0f + std::max(1, shown) * row_h, viewport->WorkSize.y - 120.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                   viewport->WorkPos.y + 96.0f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, color_of(theme, ThemeField::Background));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    if (ImGui::Begin("##palette", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 org = ImGui::GetWindowPos();
        const float ww = ImGui::GetWindowWidth();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddCircle(ImVec2(org.x + 23.0f, org.y + 26.0f), 5.0f, theme.color(ThemeField::TextFaint), 16, 1.6f);
        draw->AddLine(ImVec2(org.x + 26.8f, org.y + 29.8f), ImVec2(org.x + 31.0f, org.y + 34.0f),
                      theme.color(ThemeField::TextFaint), 1.8f);
        ImGui::SetCursorPos(ImVec2(40.0f, 12.0f));
        ImGui::SetNextItemWidth(ww - 56.0f);
        if (palette_focus_) {
            ImGui::SetKeyboardFocusHere();
            palette_focus_ = false;
        }
        const bool submitted = ImGui::InputTextWithHint("##palette-input", "type a command, file or tab...",
                                                        &palette_query_,
                                                        ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            palette_is_open_ = false;
        } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && shown > 0) {
            palette_selected_ = (palette_selected_ + 1) % shown;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && shown > 0) {
            palette_selected_ = (palette_selected_ + shown - 1) % shown;
        } else if (submitted && shown > 0) {
            palette_activate(palette_selected_);
        }
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + 55.0f), ImVec2(org.x + ww - 1.0f, org.y + 56.0f),
                            theme.color(ThemeField::Border));
        float y = 62.0f;
        if (shown == 0) {
            draw->AddText(ImVec2(org.x + 22.0f, org.y + y + 6.0f), theme.color(ThemeField::TextFaint),
                          "no matches");
        }
        for (int row = 0; row < shown; ++row) {
            const PaletteEntry& entry = palette_entries_[static_cast<size_t>(
                palette_matches_[static_cast<size_t>(row)])];
            ImGui::PushID(row);
            const ImVec2 pos(org.x + 8.0f, org.y + y);
            ImGui::SetCursorScreenPos(pos);
            ImGui::InvisibleButton("##row", ImVec2(ww - 16.0f, row_h));
            const bool hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemClicked()) palette_activate(row);
            const bool selected = row == palette_selected_;
            if (selected) {
                draw->AddRectFilled(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                                    with_alpha(theme.color(ThemeField::Accent), 0.14f), 8.0f);
                draw->AddRectFilled(ImVec2(pos.x, pos.y + 7.0f), ImVec2(pos.x + 3.0f, pos.y + row_h - 7.0f),
                                    theme.color(ThemeField::Accent), 1.5f);
            } else if (hovered) {
                draw->AddRectFilled(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                                    with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
            }
            // A small dot marks the kind: accent for commands, faint for files and tabs.
            const ImU32 dot = entry.command.empty() ? theme.color(ThemeField::TextFaint)
                                                    : theme.color(ThemeField::Accent);
            draw->AddCircleFilled(ImVec2(pos.x + 14.0f, pos.y + row_h * 0.5f), 2.5f, dot, 10);
            const float row_width = ww - 48.0f;
            const float max_detail = row_width * 0.55f;
            const std::string detail_shown =
                entry.detail.empty() ? std::string() : ellipsize_text(entry.detail, max_detail, true);
            const float detail_width =
                detail_shown.empty() ? 0.0f : ImGui::CalcTextSize(detail_shown.c_str()).x;
            const float max_label =
                std::max(40.0f, row_width - (detail_width > 0.0f ? detail_width + 28.0f : 8.0f));
            const std::string label_shown = ellipsize_text(entry.label, max_label, false);
            draw->AddText(ImVec2(org.x + 26.0f, pos.y + 7.0f),
                          selected ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim),
                          label_shown.c_str());
            if (!detail_shown.empty()) {
                draw->AddText(ImVec2(org.x + ww - 22.0f - detail_width, pos.y + 7.0f),
                              selected ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::TextFaint),
                              detail_shown.c_str());
            }
            ImGui::PopID();
            y += row_h;
        }
        const float fy = height - 34.0f;
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + fy), ImVec2(org.x + ww - 1.0f, org.y + fy + 1.0f),
                            theme.color(ThemeField::Border));
        draw->AddText(ImVec2(org.x + 20.0f, org.y + fy + 9.0f), theme.color(ThemeField::TextFaint),
                      "↑↓ move · Enter open · Esc close");
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
}

void App::open_presets() {
    presets_open_ = true;
    presets_focus_ = true;
    preset_name_.clear();
    preset_status_ = presets_.empty() ? "no presets yet · type a name and press save"
                                      : "type a name to save · click a preset to apply";
}

void App::save_presets_file() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;
    paths::write_text(paths::join(root, L"presets.json"),
                      cae::presets::to_json(presets_), error);
}

void App::save_current_preset(const std::string& name) {
    std::string clean = cae::presets::sanitize_name(name);
    if (clean.empty()) clean = "preset " + std::to_string(presets_.size() + 1);
    sync_active_tab();
    cae::presets::Preset preset;
    preset.name = clean;
    preset.theme = active_theme_.id;
    preset.follow = follow_;
    preset.console_height = static_cast<double>(console_height_);
    preset.font_size = font_size_;
    preset.autoexec = autoexec_enabled_;
    const EditorTab* active = active_tab();
    const std::string active_path = active ? active->path : std::string();
    for (const auto& tab : tabs_.items()) {
        if (tab.path.empty()) continue;
        if (tab.path == active_path) preset.active = static_cast<int>(preset.tabs.size());
        preset.tabs.push_back(tab.path);
        if (preset.tabs.size() >= cae::presets::kMaxTabs) break;
    }
    std::string error;
    if (!cae::presets::upsert(presets_, preset, error)) {
        preset_status_ = "error · " + error;
        return;
    }
    save_presets_file();
    preset_name_.clear();
    preset_status_ = "saved · " + presets_.back().name + " (" + std::to_string(presets_.size()) + ")";
    push("app", "preset saved · " + clean);
    toast("preset saved · " + clean, fx::ToastKind::Success);
}

void App::apply_preset(const cae::presets::Preset& preset) {
    sync_active_tab();
    theme_index_ = theme_index_for(preset.theme, 0);
    follow_ = preset.follow;
    console_height_ = std::clamp(static_cast<float>(preset.console_height), 96.0f, 520.0f);
    font_size_ = settings_io::clamp_font_size(preset.font_size);
    autoexec_enabled_ = preset.autoexec;
    apply_current_theme();
    int missing = 0;
    int saved_index = -1;
    std::string active_path;
    if (preset.active >= 0 && preset.active < static_cast<int>(preset.tabs.size())) {
        active_path = preset.tabs[static_cast<size_t>(preset.active)];
    }
    for (const auto& path : preset.tabs) {
        if (!paths::file_exists(wide(path))) {
            ++missing;
            continue;
        }
        open_path(wide(path));
        if (path == active_path) saved_index = tabs_.find_path(path);
    }
    if (saved_index >= 0) select_tab(saved_index);
    presets_open_ = false;
    touch_state();
    const std::string suffix = missing > 0 ? " · " + std::to_string(missing) + " missing" : "";
    push("app", "preset applied · " + preset.name + suffix);
    toast("preset · " + preset.name + suffix);
}

void App::delete_preset(const std::string& name) {
    if (!cae::presets::remove(presets_, name)) {
        preset_status_ = "preset not found";
        return;
    }
    save_presets_file();
    preset_status_ = "deleted · " + cae::presets::sanitize_name(name);
    push("app", "preset deleted · " + cae::presets::sanitize_name(name));
}

void App::export_presets() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(folder, code);
    const std::wstring file = paths::join(folder, L"caesium-presets.json");
    std::string error;
    if (!paths::write_text(file, cae::presets::to_json(presets_), error)) {
        push("error", "export presets failed: " + error);
        toast("export presets failed", fx::ToastKind::Error);
        return;
    }
    push("app", "exported presets · workspace/caesium-presets.json");
    toast("presets exported", fx::ToastKind::Success);
}

void App::import_presets() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring file = paths::join(paths::join(root, L"workspace"), L"caesium-presets.json");
    const auto text = paths::read_text(file);
    if (!text) {
        push("error", "import presets: file not found at workspace/caesium-presets.json");
        toast("presets file not found", fx::ToastKind::Error);
        return;
    }
    std::vector<cae::presets::Preset> loaded;
    std::string error;
    if (!cae::presets::from_json(*text, loaded, error)) {
        push("error", "import presets failed: " + error);
        toast("import presets failed", fx::ToastKind::Error);
        return;
    }
    presets_ = std::move(loaded);
    save_presets_file();
    push("app", "imported " + std::to_string(presets_.size()) + " presets");
    toast("presets imported", fx::ToastKind::Success);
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
        const std::string detail = cae::txn::size_text(entry.bytes_before) + " -> " +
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

void App::caseops_current(caseops::Mode mode) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const size_t cursor_offset = offset_for_coordinates(text, editor.GetCursorPosition());
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    // An empty selection converts the whole document, like the line tools.
    const bool whole_document = start == end;
    const caseops::Result result = caseops::convert(text, start, end, mode);
    if (!result.ok) return;
    if (!result.changed) {
        toast(caseops::unchanged_text(mode));
        return;
    }
    editor.SetText(result.text);
    if (whole_document) {
        editor.SetCursorPosition(coordinates_for_offset(result.text, cursor_offset));
    } else {
        const TextEditor::Coordinates start_pos =
            coordinates_for_offset(result.text, result.sel_start);
        const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
        editor.SetSelection(start_pos, end_pos);
        editor.SetCursorPosition(end_pos);
    }
    sync_active_tab();
    touch_state();
    toast(std::string("converted to ") + caseops::label(mode));
    record_transform(caseops::op_name(mode), caseops::label(mode), {}, before, now_ms() - t0);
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

void App::preview_caseops() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText("local PlayerName = getname()\nlocal TargetPart = findpart()\nprint(PlayerName, TargetPart)\n");
    editor.SetSelection(TextEditor::Coordinates(0, 0), TextEditor::Coordinates(2, 0));
    caseops_current(caseops::Mode::Upper);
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
    open_stats();
    toasts_.clear();
}

void App::open_encoding() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    const std::string text = editor_at(index).GetText();
    encoding_info_ = encoding::detect(text);
    encoding_open_ = true;
    stats_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    tab_search_open_ = false;
    goto_open_ = false;
    const EditorTab* tab = tabs_.active();
    encoding_status_ = (tab ? tab->name : std::string("untitled")) + " · " +
                       encoding::label(encoding_info_);
}

void App::encoding_current(encoding::Action action) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string before_text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = before_text.size();
    const encoding::Result result = encoding::apply(before_text, action);
    if (!result.ok) {
        encoding_status_ = result.message;
        toast(result.message, fx::ToastKind::Error);
        return;
    }
    if (!result.changed) {
        encoding_status_ = result.message;
        toast(result.message);
        return;
    }
    editor.SetText(result.text);
    editor.SetCursorPosition(TextEditor::Coordinates());
    sync_active_tab();
    touch_state();
    encoding_info_ = encoding::detect(result.text);
    encoding_status_ = result.message;
    toast(result.message);
    record_transform(encoding::op_name(action), encoding::action_label(action), {}, before,
                     now_ms() - t0);
}

void App::draw_encoding_modal() {
    if (!encoding_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##encoding", "Encoding and BOM", encoding_status_.c_str(), 500.0f, 440.0f,
                         &encoding_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    const int index = tabs_.active_index();
    const std::string text = index >= 0 && index < static_cast<int>(editors_.size())
                                 ? editor_at(index).GetText()
                                 : std::string();
    ImGui::BeginChild("##encoding-rows", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (const auto& row : encoding::rows(text)) {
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
    ImGui::Dummy(ImVec2(avail, 2.0f));
    float row_x = 0.0f;
    auto place = [&](float w) {
        if (row_x > 0.0f && row_x + 6.0f + w <= avail) {
            ImGui::SameLine(0.0f, 6.0f);
            row_x += 6.0f + w;
        } else {
            row_x = w;
        }
    };
    place(98.0f);
    if (ui_button(theme, "##enc-strip", "strip bom", 98.0f, 32.0f, 0, false, reduce_motion_)) {
        encoding_current(encoding::Action::StripBom);
    }
    place(122.0f);
    if (ui_button(theme, "##enc-add", "add utf-8 bom", 122.0f, 32.0f, 0, false, reduce_motion_)) {
        encoding_current(encoding::Action::AddBom);
    }
    place(122.0f);
    if (ui_button(theme, "##enc-decode", "decode utf-16", 122.0f, 32.0f, 0, false, reduce_motion_)) {
        encoding_current(encoding::Action::DecodeUtf16);
    }
    modal_footer_hint(theme, "Esc closes · changes apply to the active tab");
    end_modal();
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

// Crash recovery (0.92.0): nothing to sum when no script has ever run.
size_t App::hub_runs_total() const {
    size_t total = 0;
    for (const auto& entry : hub_runs_) {
        if (entry.second > 0) total += static_cast<size_t>(entry.second);
    }
    return total;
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
    const std::string text = editor_at(index).GetText();
    replace_preview_ = replace::preview(text, find_buffer_, replace_buffer_, find_match_case_, 4);
    replace_preview_query_ = "\"" + find_buffer_ + "\" -> \"" + replace_buffer_ + "\" · " +
                             (find_match_case_ ? "case on" : "case off");
    replace_preview_open_ = true;
    queue_history_open_ = false;
    encoding_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextWrapped("\"%s\" -> \"%s\"", row.before.c_str(), row.after.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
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
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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
    encoding_open_ = false;
    queue_history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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
    encoding_open_ = false;
    replace_preview_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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

void App::open_format_preview() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    format_preview_selection_ = start != end;
    format_preview_ = luau_format::preview(text, start, end, {format_indent_width_, true}, 8);
    format_preview_open_ = true;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    encoding_open_ = false;
    replace_preview_open_ = false;
    queue_history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    updates_open_ = false;
    const EditorTab* tab = tabs_.active();
    const std::string name = tab ? tab->name : std::string("untitled");
    const std::string scope = format_preview_selection_ ? "selection" : "document";
    if (!format_preview_.ok) {
        format_preview_status_ = name + " · could not format";
    } else if (!format_preview_.changed) {
        format_preview_status_ =
            name + " · " + scope + " · already formatted · nothing would change";
    } else {
        format_preview_status_ = name + " · " + scope + " · " +
                                 std::to_string(format_preview_.lines_changed) + " of " +
                                 std::to_string(format_preview_.formatted_lines) +
                                 " lines would change · indent " +
                                 std::to_string(format_indent_width_) + " spaces";
    }
}

void App::format_current(bool selection_only) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    size_t start = 0;
    size_t end = 0;
    selection_range(editor, text, start, end);
    if (!selection_only) {
        start = 0;
        end = 0;
    }
    const double t0 = now_ms();
    const size_t before = text.size();
    const luau_format::Result result =
        luau_format::format(text, start, end, {format_indent_width_, true});
    if (!result.ok) {
        toast("format failed", fx::ToastKind::Error);
        return;
    }
    if (!result.changed) {
        format_preview_open_ = false;
        toast("already formatted");
        return;
    }
    editor.SetText(result.text);
    if (result.sel_start == 0 && result.sel_end == 0) {
        editor.SetCursorPosition(
            coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    } else {
        const TextEditor::Coordinates start_pos =
            coordinates_for_offset(result.text, result.sel_start);
        const TextEditor::Coordinates end_pos = coordinates_for_offset(result.text, result.sel_end);
        editor.SetSelection(start_pos, end_pos);
        editor.SetCursorPosition(end_pos);
    }
    sync_active_tab();
    touch_state();
    format_preview_open_ = false;
    toast("formatted " + std::to_string(result.changed_lines) + " lines");
    record_transform("format", "format luau", {}, before, now_ms() - t0);
}

bool App::apply_format_on_save(EditorTab* tab) {
    if (!format_on_save_ || !tab) return false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return false;
    }
    if (&tabs_.items()[static_cast<size_t>(index)] != tab) return false;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const luau_format::Result result =
        luau_format::format(text, 0, 0, {format_indent_width_, true});
    if (!result.ok || !result.changed) return false;
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    record_transform("format", "format on save", {}, before, now_ms() - t0);
    return true;
}

void App::draw_format_modal() {
    if (!format_preview_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##format", "Format preview", format_preview_status_.c_str(), 580.0f, 480.0f,
                         &format_preview_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    bool apply = false;
    int new_indent = 0;
    if (ui_button(theme, "##indent-2", "indent 2", 84.0f, 30.0f, format_indent_width_ == 2 ? 4 : 0, false,
                  reduce_motion_) && format_indent_width_ != 2) {
        new_indent = 2;
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##indent-4", "indent 4", 84.0f, 30.0f, format_indent_width_ == 4 ? 4 : 0, false,
                  reduce_motion_) && format_indent_width_ != 4) {
        new_indent = 4;
    }
    ImGui::Dummy(ImVec2(avail, 2.0f));
    if (ui_toggle_row(theme, "##format-save", "format on save", "format the tab before save and autosave",
                      &format_on_save_, reduce_motion_)) {
        touch_state();
        const std::string state = std::string("format on save ") + (format_on_save_ ? "on" : "off");
        push("app", state);
        toast(state);
    }
    ImGui::Dummy(ImVec2(avail, 2.0f));
    const float body_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 82.0f);
    ImGui::BeginChild("##format-rows", ImVec2(avail, body_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (!format_preview_.ok) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "could not format this document",
                 "check the syntax and try again");
    } else if (!format_preview_.changed) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "already formatted",
                 "nothing would change");
    } else {
        for (const auto& row : format_preview_.rows) {
            ImGui::PushID(row.line);
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            ImGui::Text("line %d", row.line);
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextWrapped("- %s", row.before.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Text));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextWrapped("+ %s", row.after.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
            ImGui::Separator();
            ImGui::PopID();
        }
        if (format_preview_.lines_changed > format_preview_.rows.size()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            ImGui::Text("and %zu more changed lines",
                        format_preview_.lines_changed - format_preview_.rows.size());
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
    ImGui::Dummy(ImVec2(avail, 2.0f));
    if (ui_button(theme, "##format-apply", "format", 100.0f, 32.0f, 1, !format_preview_.changed,
                  reduce_motion_)) {
        apply = true;
    }
    modal_footer_hint(theme, "Esc closes · format changes the active tab");
    end_modal();
    if (new_indent != 0) {
        format_indent_width_ = new_indent;
        touch_state();
        open_format_preview();
        return;
    }
    if (apply && format_preview_open_) format_current(format_preview_selection_);
}

void App::preview_format() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    encoding_open_ = false;
    replace_preview_open_ = false;
    queue_history_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    updates_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText(
        "local function greet(name)\n"
        "if name == \"\" then\n"
        "return \"hello\"\n"
        "else\n"
        "return \"hi \" .. name   \n"
        "end\n"
        "end\n"
        "for i = 1, 3 do\n"
        "print(greet(\"caesium\"), i)\n"
        "end\n");
    sync_active_tab();
    format_indent_width_ = 4;
    open_format_preview();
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
        diag_snapshot_.version = "0.103.0";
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

void App::preview_hub() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    log_open_ = false;  // the activity log capture ran just before this one
    hub_entries_.clear();
    const auto add = [&](const char* source, const char* id, const char* title, const char* game,
                         bool keyless, bool verified, int views, bool code) {
        hub::Entry entry;
        entry.source = source;
        entry.id = id;
        entry.title = title;
        entry.game = game;
        entry.keyless = keyless;
        entry.verified = verified;
        entry.views = views;
        if (code) entry.code = "loadstring(game:HttpGet(\"https://example.invalid/script.lua\"))()";
        hub_entries_.push_back(std::move(entry));
    };
    add("roscripts", "r1", "Blade Ball Auto Parry", "Blade Ball", true, true, 264, true);
    add("scriptblox", "s1", "Blade Ball ESP", "Blade Ball", true, false, 1180, true);
    add("roscripts", "r2", "Blox Fruits Auto Farm", "Blox Fruits", false, true, 2140, true);
    add("scriptblox", "s2", "Pet Simulator 99 Auto Hatch", "Pet Simulator 99", true, true, 870, false);
    add("scriptblox", "s3", "Rivals Aim Assist", "Rivals", true, false, 430, true);
    add("roscripts", "r3", "Blade Ball Hitbox", "Blade Ball", false, false, 92, true);
    hub_query_.clear();
    hub_filter_ = "blade";
    hub_source_ = 0;
    hub_keyless_ = false;
    hub_loading_ = false;
    // 0.66.0: stars and history come from hub.json; the preview fills them
    // with two known keys so the row stars and the filter chips show.
    hub_meta_loaded_ = true;
    hub_favorites_.clear();
    hub_recent_.clear();
    hub_runs_.clear();
    if (!hub_entries_.empty()) {
        hub::toggle_favorite(hub_favorites_, hub_entries_[0]);
        hub::toggle_favorite(hub_favorites_, hub_entries_[1]);
        hub::remember_recent(hub_recent_, hub_entries_[1]);
        hub::remember_recent(hub_recent_, hub_entries_[0]);
        // 0.67.0: seeded run counters so the rows show real numbers.
        hub::bump_run(hub_runs_, hub_entries_[0]);
        hub::bump_run(hub_runs_, hub_entries_[0]);
        hub::bump_run(hub_runs_, hub_entries_[0]);
        // The ESP listing gets the top run count so the "sort by runs"
        // toggle (on in this capture) visibly reorders the ranked rows.
        hub::bump_run(hub_runs_, hub_entries_[1]);
        hub::bump_run(hub_runs_, hub_entries_[1]);
        hub::bump_run(hub_runs_, hub_entries_[1]);
        hub::bump_run(hub_runs_, hub_entries_[1]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
        hub::bump_run(hub_runs_, hub_entries_[2]);
    }
    hub_favs_only_ = false;
    hub_recent_only_ = false;
    hub_sort_runs_ = true;  // the capture shows the sorted rows and the ticked toggle
    hub_game_index_ = 0;    // "All" — the -hub capture keeps every game visible
    hub_row_sel_ = 0;  // the capture shows the keyboard-selection highlight
    hub_status_ = "6 results for \"blade ball\"";
    hub_notice_ = "exported 6 scripts to workspace/hub-saved.json";
    hub_open_ = true;
    toasts_.clear();
}

// Game filter capture (0.76.0): the dropdown picked "Blade Ball", so the
// rows narrow to the three Blade Ball listings with the filter box clear.
void App::preview_hub_game_filter() {
    preview_hub();
    hub_filter_.clear();
    // "All" is choice 0; "Blade Ball" is the first distinct game after it.
    hub_game_index_ = 1;
    hub_row_sel_ = 0;
    hub_status_ = "6 results for \"blade ball\"";
    hub_notice_.clear();
    toasts_.clear();
}

void App::preview_script_filter(const char* query) {
    // 0.87.0: the rail search after typing a filter. Three scripts are written
    // into the render data folder (never %APPDATA%) so the rail has real rows,
    // the WORKSPACE header reads shown/total and the clear button is drawn.
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    log_open_ = false;
    hub_open_ = false;
    settings_open_ = false;
    shortcuts_open_ = false;
    tips_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    focus_mode_ = false;
    editor_focused_ = false;
    simple_mode_ = false;
    toasts_.clear();
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code dir_error;
    std::filesystem::create_directories(std::filesystem::path(folder), dir_error);
    const std::pair<const wchar_t*, const char*> seeds[] = {
        {L"auto farm.lua", "-- demo: auto farm\nprint(\"farm\")\n"},
        {L"hubs/esp.lua", "-- demo: esp\nprint(\"esp\")\n"},
        {L"walkspeed.lua", "-- demo: walkspeed\nprint(\"speed\")\n"},
    };
    for (const auto& seed : seeds) {
        const std::wstring path = paths::join(folder, seed.first);
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), dir_error);
        std::string write_error;
        paths::write_text(path, seed.second, write_error);
    }
    refresh_workspace_scripts();
    std::snprintf(script_filter_, sizeof(script_filter_), "%s", query ? query : "");
}

void App::preview_script_filter_clear() {
    script_filter_[0] = '\0';
    simple_mode_ = true;
}

void App::preview_wc_popover() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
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

void App::draw_presets_modal() {
    if (!presets_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle = preset_status_.empty()
                                     ? "save the current tabs, theme, zoom and console height"
                                     : preset_status_;
    const ModalSpec spec{"##presets", "Workspace presets", subtitle.c_str(), 480.0f, 420.0f, &presets_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(avail - 86.0f);
    if (presets_focus_) {
        ImGui::SetKeyboardFocusHere();
        presets_focus_ = false;
    }
    const bool entered = ImGui::InputTextWithHint(
        "##preset-name", "preset name · enter saves current workspace", &preset_name_,
        ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine(0.0f, 6.0f);
    const bool pressed = ui_button(theme, "##preset-save", "save", 80.0f, 30.0f, 1, false, reduce_motion_);
    if ((entered || pressed) && !preset_name_.empty()) save_current_preset(preset_name_);
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##preset-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (presets_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no presets saved yet",
                 "type a name and press save");
    }
    std::string apply_name;
    std::string delete_name;
    for (size_t i = 0; i < presets_.size(); ++i) {
        const auto& preset = presets_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 46.0f;
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##apply", ImVec2(row_w - 84.0f, row_h));
        const bool apply_clicked = ImGui::IsItemClicked();
        const bool apply_hover = ImGui::IsItemHovered();
        const float e = ui_hover(apply_hover, reduce_motion_);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f + 0.45f * e), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        const std::string name = ellipsize_text(preset.name, row_w - 100.0f, false);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 5.0f), theme.color(ThemeField::Text), name.c_str());
        const std::string detail = preset.theme + " · " + std::to_string(preset.tabs.size()) +
                                   (preset.tabs.size() == 1 ? " tab" : " tabs");
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 24.0f), theme.color(ThemeField::TextFaint),
                    detail.c_str());
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x + row_w - 76.0f, row_pos.y + 9.0f));
        if (ui_button(theme, "##delete", "delete", 64.0f, 28.0f, 3, false, reduce_motion_)) {
            delete_name = preset.name;
        }
        if (apply_clicked) apply_name = preset.name;
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        if (!apply_name.empty() || !delete_name.empty()) break;
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · click a preset to apply it");
    end_modal();
    if (!apply_name.empty()) {
        for (const auto& preset : presets_) {
            if (preset.name == apply_name) {
                apply_preset(preset);
                break;
            }
        }
    } else if (!delete_name.empty()) {
        delete_preset(delete_name);
    }
}

void App::preview_presets() {
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    presets_.clear();
    cae::presets::Preset night;
    night.name = "night editing";
    night.theme = "midnight";
    night.font_size = 18;
    night.console_height = 240.0;
    night.tabs = {"C:/Caesium/workspace/hello.lua", "C:/Caesium/workspace/tasks.lua"};
    night.active = 0;
    cae::presets::Preset rgb;
    rgb.name = "rgb review";
    rgb.theme = "rgb";
    rgb.font_size = 16;
    rgb.tabs = {"C:/Caesium/workspace/http.lua"};
    std::string error;
    cae::presets::upsert(presets_, night, error);
    cae::presets::upsert(presets_, rgb, error);
    presets_open_ = true;
    presets_focus_ = false;
    preset_name_ = "weekend";
    preset_status_ = "2 saved presets · click one to apply · delete removes it";
}

void App::preview_line_tools() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(index);
    editor.SetText(R"lua(local longerName = 1
local x = 2
local longerName = 1
local mid = 3
local x = 2
local a = 4
)lua");
    editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
    editor.SetSelection(TextEditor::Coordinates(0, 0), TextEditor::Coordinates(0, 0));
    dedupe_lines_current();
    sort_lines_by_length_current();
    toast("removed 2 duplicate lines · sorted by length");
}

void App::preview_queue() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    run_queue_ = cae::runqueue::Queue{};
    cae::runqueue::enqueue(run_queue_, "hello.lua", "hello.lua");
    cae::runqueue::enqueue(run_queue_, "tasks.lua", "tasks.lua");
    cae::runqueue::enqueue(run_queue_, "instance.lua", "instance.lua");
    cae::runqueue::start_next(run_queue_);
    cae::runqueue::finish_current(run_queue_, true);
    cae::runqueue::start_next(run_queue_);
}

void App::preview_bookmarks() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    const int active = tabs_.active_index();
    if (active < 0 || active >= static_cast<int>(editors_.size())) return;
    EditorTab& tab = tabs_.items()[static_cast<size_t>(active)];
    cae::bookmarks::clear(tab.bookmarks);
    cae::bookmarks::add(tab.bookmarks, 1);
    cae::bookmarks::add(tab.bookmarks, 3);
    cae::bookmarks::add(tab.bookmarks, 5);
    apply_bookmark_markers(active);
    toasts_.clear();
    editor_at(active).SetCursorPosition(TextEditor::Coordinates(1, 0));
}

void App::preview_outline() {
    presets_open_ = false;
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    palette_is_open_ = false;
    tab_search_open_ = false;
    const int index = tabs_.add("outline-demo.lua", {},
                                "local Players = game:GetService(\"Players\")\n\n"
                                "local function clampHealth(value, limit)\n"
                                "    return math.min(value, limit)\n"
                                "end\n\n"
                                "function aimbot:enable(range)\n"
                                "    self.range = range\n"
                                "end\n\n"
                                "function M.helpers.spawn(x)\n"
                                "    print(x)\n"
                                "end\n\n"
                                "local run = function()\n"
                                "    print(\"tick\")\n"
                                "end\n");
    if (index >= 0) {
        auto editor = std::make_unique<TextEditor>();
        apply_editor_palette(*editor, active_theme_);
        editor->SetText(tabs_.items()[static_cast<size_t>(index)].text);
        if (index >= static_cast<int>(editors_.size())) {
            editors_.push_back(std::move(editor));
        } else {
            editors_.insert(editors_.begin() + index, std::move(editor));
        }
    }
    palette_open();
    palette_query_ = "fn ";
    palette_focus_ = false;
}

void App::preview_recent_palette() {
    goto_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring workspace = paths::join(root, L"workspace");
    for (const wchar_t* name : {L"hello.lua", L"tasks.lua", L"instance.lua", L"http.lua"}) {
        std::string error;
        const std::wstring file = paths::join(workspace, name);
        if (!paths::file_exists(file)) paths::write_text(file, "-- render sample\n", error);
        recent_ = cae::recent::push(recent_, utf8(file));
    }
    palette_open();
    palette_query_ = "recent";
    palette_focus_ = false;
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
                           presets_open_ || history_open_ || stats_open_ || encoding_open_ ||
                           format_preview_open_ || replace_preview_open_ || queue_history_open_ ||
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
    draw_presets_modal();
    draw_history_modal();
    draw_stats_modal();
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
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_S)) save_script(true);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) save_script(false);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_F)) open_tab_search();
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
    if (find_open_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) find_open_ = false;
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) execute();
}

// ---------------------------------------------------------------------------
// Completion popup

void App::complete_open_at_cursor(bool auto_open) {
    if (tabs_.items().empty()) return;
    if (tabs_.active_index() < 0 ||
        tabs_.active_index() >= static_cast<int>(tabs_.items().size())) return;
    TextEditor& editor = editor_at(tabs_.active_index());
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    const std::string before = text.substr(0, offset);
    const size_t newline = before.rfind('\n');
    const std::string line = newline == std::string::npos ? before : before.substr(newline + 1);
    const complete::Query query = complete::parse_line(line);
    complete_trigger_ = query.trigger;
    complete_receiver_ = query.receiver;
    complete_context_ = query.context;
    complete_prefix_len_ = query.prefix.size();
    complete_query_ = query.prefix;
    complete_document_ = text;
    // Auto-open only for a member trigger or a call context, never for a
    // plain quote or a number dot.
    if (auto_open && query.context.empty() && query.trigger == 0) return;
    complete_items_ = complete::filter_query(query, query.prefix, 20, text);
    if (auto_open && complete_items_.empty()) return;
    complete_selected_ = 0;
    complete_open_ = true;
    complete_focus_ = true;
}

void App::complete_insert() {
    complete_open_ = false;
    if (complete_items_.empty()) return;
    if (complete_selected_ < 0 || complete_selected_ >= static_cast<int>(complete_items_.size())) return;
    if (tabs_.active_index() < 0 ||
        tabs_.active_index() >= static_cast<int>(tabs_.items().size())) return;
    TextEditor& editor = editor_at(tabs_.active_index());
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    const complete::Item& item = *complete_items_[static_cast<size_t>(complete_selected_)];
    complete::Replacement result = complete::apply(text, offset, complete_prefix_len_, item);
    if (!result.ok) return;
    if (!complete_context_.empty() && offset > complete_prefix_len_) {
        const char quote = text[offset - complete_prefix_len_ - 1];
        if (quote == '"' || quote == '\'') {
            const complete::Replacement closed =
                complete::close_call_string(result.text, result.cursor, quote);
            if (closed.ok) result = closed;
        }
    }
    editor.SetText(result.text);
    editor.SetCursorPosition(coordinates_for_offset(result.text, result.cursor));
    sync_active_tab();
    touch_state();
    ImGui::SetWindowFocus("##text");
    toast("inserted " + item.label);
}

void App::draw_complete() {
    if (!complete_open_) return;
    const Theme& theme = active_theme_;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(500.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(340.0f, viewport->WorkSize.y - 120.0f);
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - width) * 0.5f,
                                   viewport->WorkPos.y + 96.0f),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, color_of(theme, ThemeField::Surface, 0.985f));
    ImGui::PushStyleColor(ImGuiCol_Border, color_of(theme, ThemeField::BorderStrong));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, color_of(theme, ThemeField::Background));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    if (ImGui::Begin("##complete", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 org = ImGui::GetWindowPos();
        const float ww = ImGui::GetWindowWidth();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddCircle(ImVec2(org.x + 23.0f, org.y + 26.0f), 5.0f, theme.color(ThemeField::TextFaint), 16, 1.6f);
        draw->AddLine(ImVec2(org.x + 26.8f, org.y + 29.8f), ImVec2(org.x + 31.0f, org.y + 34.0f),
                      theme.color(ThemeField::TextFaint), 1.8f);
        ImGui::SetCursorPos(ImVec2(40.0f, 12.0f));
        ImGui::SetNextItemWidth(ww - 56.0f);
        if (complete_focus_) {
            ImGui::SetKeyboardFocusHere();
            complete_focus_ = false;
        }
        if (ImGui::InputTextWithHint("##complete-query", "filter · enter inserts · esc closes",
                                     &complete_query_)) {
            complete::Query query;
            query.trigger = complete_trigger_;
            query.receiver = complete_receiver_;
            query.context = complete_context_;
            query.prefix = complete_query_;
            complete_items_ = complete::filter_query(query, complete_query_, 20, complete_document_);
            complete_selected_ = 0;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && !complete_items_.empty()) {
            complete_selected_ =
                (complete_selected_ + 1) % static_cast<int>(complete_items_.size());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && !complete_items_.empty()) {
            complete_selected_ = (complete_selected_ +
                                  static_cast<int>(complete_items_.size()) - 1) %
                                 static_cast<int>(complete_items_.size());
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
            ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
            complete_insert();
        }
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + 55.0f), ImVec2(org.x + ww - 1.0f, org.y + 56.0f),
                            theme.color(ThemeField::Border));
        if (complete_open_) {
            const float list_h = height - 62.0f - 34.0f;
            ImGui::SetCursorPos(ImVec2(8.0f, 62.0f));
            ImGui::BeginChild("##complete-list", ImVec2(ww - 16.0f, list_h), false);
            ImDrawList* list_draw = ImGui::GetWindowDrawList();
            const float row_w = ImGui::GetContentRegionAvail().x;
            if (complete_items_.empty()) {
                const ImVec2 c = ImGui::GetCursorScreenPos();
                ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 70.0f), row_w, "no matches",
                         "keep typing or press Esc to close");
            }
            for (int i = 0; i < static_cast<int>(complete_items_.size()); ++i) {
                const complete::Item& item = *complete_items_[static_cast<size_t>(i)];
                ImGui::PushID(i);
                const ImVec2 row_pos = ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("##complete-row", ImVec2(row_w, 30.0f));
                const bool hovered = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked()) {
                    complete_selected_ = i;
                    if (ImGui::IsMouseDoubleClicked(0)) complete_insert();
                }
                const bool selected = i == complete_selected_;
                if (selected) {
                    list_draw->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + 30.0f),
                                        with_alpha(theme.color(ThemeField::Accent), 0.14f), 8.0f);
                    list_draw->AddRectFilled(ImVec2(row_pos.x, row_pos.y + 6.0f), ImVec2(row_pos.x + 3.0f, row_pos.y + 24.0f),
                                        theme.color(ThemeField::Accent), 1.5f);
                } else if (hovered) {
                    list_draw->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + 30.0f),
                                        with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
                }
                const float kind_w = ImGui::CalcTextSize(item.kind.c_str()).x + 14.0f;
                const float detail_w = item.detail.empty() ? 0.0f : ImGui::CalcTextSize(item.detail.c_str()).x;
                const float label_max = std::max(40.0f, row_w - kind_w - detail_w - 40.0f);
                const std::string label_shown = ellipsize_text(item.label, label_max, false);
                list_draw->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 6.0f),
                              selected ? theme.color(ThemeField::Text) : theme.color(ThemeField::TextDim),
                              label_shown.c_str());
                if (!item.detail.empty()) {
                    list_draw->AddText(ImVec2(row_pos.x + row_w - kind_w - detail_w - 12.0f, row_pos.y + 6.0f),
                                  theme.color(ThemeField::TextFaint), item.detail.c_str());
                }
                const ImVec2 kp(row_pos.x + row_w - kind_w - 4.0f, row_pos.y + 5.0f);
                list_draw->AddRectFilled(kp, ImVec2(kp.x + kind_w, kp.y + 20.0f),
                                    with_alpha(theme.color(ThemeField::SurfaceRaised), 0.9f), 10.0f);
                list_draw->AddText(ImVec2(kp.x + 7.0f, kp.y + 2.0f), theme.color(ThemeField::TextFaint), item.kind.c_str());
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
        const float fy = height - 34.0f;
        draw->AddRectFilled(ImVec2(org.x + 1.0f, org.y + fy), ImVec2(org.x + ww - 1.0f, org.y + fy + 1.0f),
                            theme.color(ThemeField::Border));
        draw->AddText(ImVec2(org.x + 20.0f, org.y + fy + 9.0f), theme.color(ThemeField::TextFaint),
                      "↑↓ move · Enter insert · Esc close");
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(3);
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
        ui_empty(theme, ImVec2(c.x + avail * 0.5f, c.y + 120.0f), avail, "probing the executor table...",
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
    ImGui::TextWrapped("green = present in the live global table · red = missing (a script that calls it fails)");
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
    modal_footer_hint(theme, "Esc closes · missing functions fail when a script calls them");
    end_modal();
}

void App::open_hub() {
    hub_load_meta();
    hub_open_ = true;
    hub_focus_ = true;
    if (hub_entries_.empty() && !hub_loading_) hub_fetch(std::string(), true);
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
        const std::string shown = ellipsize_text(row.text, row_w - 146.0f, false);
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
        ImGui::SetClipboardText(fx::action_log_copy_text(rows, visible).c_str());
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

void App::hub_fetch(const std::string& query, bool trending) {
    if (hub_worker_.joinable()) hub_worker_.join();
    hub_loading_ = true;
    hub_done_.store(false);
    hub_selected_ = -1;
    hub_row_sel_ = -1;
    hub_confirm_ = -1;
    hub_notice_.clear();
    hub_status_ = trending ? "loading trending scripts..." : "searching...";
    hub_worker_ = std::thread([this, query, trending] {
        std::vector<hub::Entry> out;
        std::string status;
        const std::vector<std::wstring> browser = {
            L"User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/126.0 Safari/537.36",
            L"Accept: application/json",
        };
        const std::vector<std::wstring> plain = {L"User-Agent: Caesium", L"Accept: application/json"};
        const auto detail_code = [&](hub::Entry& entry) {
            if (!entry.code.empty() || entry.source != "roscripts") return;
            const auto detail = http::get(wide(hub::roscripts_detail_url(entry.id)), plain, 256u * 1024u);
            if (detail.ok) entry.code = hub::parse_roscripts_loadstring(detail.body);
        };
        if (trending || query.empty()) {
            const auto response = http::get(wide(hub::trending_url()), plain, 2u * 1024u * 1024u);
            std::string error;
            if (response.ok) out = hub::parse_roscripts(response.body, error);
            else error = response.error.empty() ? "http " + std::to_string(response.status) : response.error;
            int loaded = 0;
            for (auto& entry : out) {
                if (loaded >= 12) break;
                if (entry.code.empty()) {
                    detail_code(entry);
                    if (!entry.code.empty()) ++loaded;
                }
            }
            status = out.empty() ? "no trending scripts (" + error + ")"
                                 : std::to_string(out.size()) + " trending scripts from RoScripts";
        } else {
            std::string error;
            const auto sb = http::get(wide(hub::scriptblox_search_url(query)), browser, 2u * 1024u * 1024u);
            if (sb.ok) out = hub::parse_scriptblox(sb.body, error);
            else error = sb.error.empty() ? "http " + std::to_string(sb.status) : sb.error;
            const auto rs = http::get(wide(hub::roscripts_search_url(query)), plain, 2u * 1024u * 1024u);
            if (rs.ok) {
                std::string ignored;
                auto more = hub::parse_roscripts(rs.body, ignored);
                int loaded = 0;
                for (auto& entry : more) {
                    if (loaded < 6) {
                        detail_code(entry);
                        if (!entry.code.empty()) ++loaded;
                    }
                    out.push_back(std::move(entry));
                }
            }
            status = out.empty() ? "no results for \"" + query + "\"" + (error.empty() ? "" : " (" + error + ")")
                                 : std::to_string(out.size()) + " results for \"" + query + "\"";
        }
        {
            std::lock_guard lock(hub_mutex_);
            hub_pending_ = std::move(out);
            hub_pending_status_ = std::move(status);
        }
        hub_done_.store(true);
    });
}

void App::hub_view(int index) {
    if (index < 0 || index >= static_cast<int>(hub_entries_.size())) return;
    const hub::Entry entry = hub_entries_[static_cast<size_t>(index)];
    if (entry.code.empty()) {
        hub_notice_ = "this listing has no loadstring code; open it on the site";
        return;
    }
    std::string name = entry.title;
    for (char& ch : name) {
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' ||
            ch == '<' || ch == '>' || ch == '|') ch = '_';
    }
    if (name.size() > 36) name.resize(36);
    name += ".lua";
    const int tab = tabs_.add(name, {}, entry.code + "\n");
    if (tab < 0) {
        push("warn", "tab limit reached");
        return;
    }
    auto editor = std::make_unique<TextEditor>();
    apply_editor_palette(*editor, active_theme_);
    editor->SetText(entry.code + "\n");
    editors_.insert(editors_.begin() + tab, std::move(editor));
    select_tab(tab);
    hub_open_ = false;
    push("app", "opened " + entry.source + " script: " + entry.title);
}

void App::hub_save(int index) {
    if (index < 0 || index >= static_cast<int>(hub_entries_.size())) return;
    const hub::Entry& entry = hub_entries_[static_cast<size_t>(index)];
    if (entry.code.empty()) {
        hub_notice_ = "this listing has no loadstring code to save";
        return;
    }
    std::string name;
    for (const char ch : entry.title) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
        name.push_back(ok ? ch : '_');
    }
    while (name.size() > 1 && name.front() == '_') name.erase(name.begin());
    if (name.size() > 40) name.resize(40);
    if (name.empty()) name = "hub_script";
    name += ".lua";
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    if (!paths::write_text(paths::join(folder, wide(name)), entry.code + "\n", error)) {
        hub_notice_ = "save failed: " + error;
        return;
    }
    refresh_workspace_scripts();
    hub_notice_ = "saved to workspace/" + name;
    push("app", "hub script saved: workspace/" + name);
}

void App::hub_run(int index) {
    if (index < 0 || index >= static_cast<int>(hub_entries_.size())) return;
    const hub::Entry& entry = hub_entries_[static_cast<size_t>(index)];
    if (entry.code.empty()) {
        hub_notice_ = "this listing has no loadstring code; use View or the site";
        return;
    }
    if (!connected_.load()) {
        hub_notice_ = "attach a target first, then Run";
        return;
    }
    // Unverified scripts need a second click before they touch the target.
    if (!entry.verified && hub_confirm_ != index) {
        hub_confirm_ = index;
        hub_notice_ = "unverified script \"" + entry.title + "\" - click Run again to confirm";
        return;
    }
    hub_confirm_ = -1;
    hub::remember_recent(hub_recent_, entry);
    hub::bump_run(hub_runs_, entry);
    hub_save_meta();
    hub_view(index);
    execute();
}

void App::hub_load_meta() {
    if (hub_meta_loaded_) return;
    hub_meta_loaded_ = true;
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    if (const auto text = paths::read_text(paths::join(root, L"hub.json"))) {
        hub::meta_from_json(*text, hub_favorites_, hub_recent_, hub_runs_);
    }
}

void App::hub_save_meta() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    std::string error;
    if (!paths::write_text(paths::join(root, L"hub.json"),
                           hub::meta_to_json(hub_favorites_, hub_recent_, hub_runs_), error)) {
        hub_notice_ = "hub favorites not saved: " + error;
    }
}

void App::hub_toggle_favorite(int index) {
    if (index < 0 || index >= static_cast<int>(hub_entries_.size())) return;
    const hub::Entry& entry = hub_entries_[static_cast<size_t>(index)];
    const bool now = hub::toggle_favorite(hub_favorites_, entry);
    hub_notice_ = (now ? "favorite: " : "removed favorite: ") + entry.title;
    hub_save_meta();
}

// Hub "clear recents" (0.74.0): wipes the recently-run history; the
// per-listing run counters stay. The confirmation toast names the removed
// count.
void App::hub_clear_recent() {
    const int removed = fx::hub_clear_recent(hub_recent_);
    if (removed == 0) {
        hub_notice_ = "no recent runs to clear";
        return;
    }
    hub_save_meta();
    if (hub_row_sel_ >= removed) hub_row_sel_ = -1;
    log_action("app", "cleared " + std::to_string(removed) + " recent runs");
    toast("cleared " + std::to_string(removed) + " recent runs", fx::ToastKind::Success);
}

void App::hub_export() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    if (!paths::write_text(paths::join(folder, L"hub-saved.json"), hub::to_json(hub_entries_), error)) {
        hub_notice_ = "export failed: " + error;
        return;
    }
    hub_notice_ = "exported " + std::to_string(hub_entries_.size()) + " scripts to workspace/hub-saved.json";
    push("app", "hub list exported: workspace/hub-saved.json");
}

void App::hub_import() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const auto text = paths::read_text(paths::join(paths::join(root, L"workspace"), L"hub-saved.json"));
    if (!text) {
        hub_notice_ = "no workspace/hub-saved.json to import yet";
        return;
    }
    std::string error;
    auto saved = hub::import_json(*text, error);
    if (!error.empty()) {
        hub_notice_ = "import failed: " + error;
        return;
    }
    int added = 0;
    for (auto& entry : saved) {
        const bool duplicate = std::any_of(hub_entries_.begin(), hub_entries_.end(), [&](const hub::Entry& e) {
            return e.title == entry.title && e.source == entry.source && e.id == entry.id;
        });
        if (!duplicate) {
            hub_entries_.push_back(std::move(entry));
            ++added;
        }
    }
    hub_notice_ = "imported " + std::to_string(added) + " scripts from workspace/hub-saved.json";
    push("app", "hub list imported: " + std::to_string(added) + " scripts");
}

// Lists exchange (0.70.0): favorites + recently-run + run counters to one
// JSON file, same schema as hub.json plus a "schema" mark. Merge on the way
// back: counts take the max, favorites union, keys only one side knows stay.
void App::hub_export_lists() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    fx::HubLists lists;
    lists.favorites = hub_favorites_;
    lists.recent = hub_recent_;
    lists.runs = hub_runs_;
    std::string error;
    if (!paths::write_text(paths::join(folder, L"caesium-hub-lists.json"),
                           fx::hub_lists_export_json(lists), error)) {
        hub_notice_ = "lists export failed: " + error;
        return;
    }
    hub_notice_ = "exported lists to workspace/caesium-hub-lists.json";
    push("app", "hub lists exported: workspace/caesium-hub-lists.json");
    toast("hub lists exported", fx::ToastKind::Success);
}

void App::hub_import_lists() {
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const auto text = paths::read_text(
        paths::join(paths::join(root, L"workspace"), L"caesium-hub-lists.json"));
    if (!text) {
        hub_notice_ = "no workspace/caesium-hub-lists.json to import yet";
        return;
    }
    fx::HubLists incoming;
    std::string error;
    if (!fx::hub_lists_import_json(*text, incoming, error)) {
        hub_notice_ = "lists import failed: " + error;
        return;
    }
    const size_t favorites_before = hub_favorites_.size();
    fx::hub_lists_merge_favorites(hub_favorites_, incoming.favorites);
    fx::hub_lists_merge_recent(hub_recent_, incoming.recent);
    fx::hub_lists_merge_runs(hub_runs_, incoming.runs);
    hub_save_meta();
    hub_notice_ = "imported lists: " +
                  std::to_string(hub_favorites_.size() - favorites_before) +
                  " new favorites \xc2\xb7 run counters merged";
    push("app", "hub lists imported: workspace/caesium-hub-lists.json");
    toast("hub lists imported", fx::ToastKind::Success);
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
        {2, "Model", "Map", "game.Workspace.Map", false},
        {2, "RemoteEvent", "Hit", "game.Workspace.Hit", false},
        {1, "Players", "Players", "game:GetService(\"Players\")", true},
        {2, "Player", "LocalPlayer", "game.Players.LocalPlayer", false},
        {3, "Part", "HumanoidRootPart", "game.Players.LocalPlayer.Character.HumanoidRootPart", false},
        {1, "ReplicatedStorage", "ReplicatedStorage", "game:GetService(\"ReplicatedStorage\")", true},
        {2, "RemoteFunction", "Fire", "game.ReplicatedStorage.Fire", false},
        {2, "ModuleScript", "Config", "game.ReplicatedStorage.Config", false},
        {1, "Lighting", "Lighting", "game:GetService(\"Lighting\")", true},
        {1, "StarterGui", "StarterGui", "game:GetService(\"StarterGui\")", true},
    };
    explorer_selected_ = 6;
    explorer_filter_[0] = '\0';
    explorer_status_ = "live \xc2\xb7 12 instances \xc2\xb7 5 services";
    explorer_open_ = true;
    toasts_.clear();
}

void App::preview_problems() {
    format_preview_open_ = false;
    clear_session_banner();
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    {
        std::lock_guard lock(console_mutex_);
        bool has_problem = false;
        for (const auto& line : console_)
            if (line.level == "error" || line.level == "warn") has_problem = true;
        if (!has_problem) {
            console_.push_back({"warn", "script.lua:4: unused local 'range'", "12:04:11"});
            console_.push_back({"error", "script.lua:9: attempt to index nil with 'Character'", "12:04:12"});
            console_.push_back({"warn", "script.lua:12: deprecated wait(), use task.wait()", "12:04:12"});
            console_.push_back({"error", "script.lua:21: HttpPost is not available in this core", "12:04:13"});
            warn_count_ = 2;
            error_count_ = 2;
        }
    }
    problems_open_ = true;
    toasts_.clear();
}

void App::draw_explorer_modal() {
    if (!explorer_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle = explorer_status_.empty() ? "browse the live instance tree" : explorer_status_;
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
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-refresh", "refresh", 78.0f, 30.0f, 0, false, reduce_motion_)) {
            explorer_status_ = connected_.load()
                                   ? "live · " + std::to_string(explorer_nodes_.size()) + " instances"
                                   : "not attached · open Roblox and attach to browse";
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-insert", "insert", 78.0f, 30.0f, 1, false, reduce_motion_)) do_insert();
    } else {
        ImGui::SetNextItemWidth(avail);
        ImGui::InputTextWithHint("##ex-filter", "filter by class, name or path", explorer_filter_,
                                 sizeof(explorer_filter_));
        ImGui::Dummy(ImVec2(avail, 2.0f));
        if (ui_button(theme, "##ex-refresh", "refresh", 84.0f, 30.0f, 0, false, reduce_motion_)) {
            explorer_status_ = connected_.load()
                                   ? "live · " + std::to_string(explorer_nodes_.size()) + " instances"
                                   : "not attached · open Roblox and attach to browse";
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##ex-insert", "insert", 84.0f, 30.0f, 1, false, reduce_motion_)) do_insert();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##ex-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    std::string filter = explorer_filter_;
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (explorer_nodes_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no instances yet",
                 "attach to Roblox to list services and their children");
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
    const ModalSpec spec{"##problems", "Problems", "warnings and errors from the output log", 680.0f, 500.0f,
                         &problems_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    std::vector<ConsoleLine> rows;
    {
        std::lock_guard lock(console_mutex_);
        for (const auto& line : console_)
            if (line.level == "error" || line.level == "warn") rows.push_back(line);
    }
    size_t errors = 0, warns = 0;
    for (const auto& line : rows) (line.level == "error" ? errors : warns) += 1;
    const std::string err_label = std::to_string(errors) + (errors == 1 ? " error" : " errors");
    const std::string warn_label = std::to_string(warns) + (warns == 1 ? " warning" : " warnings");
    ui_badge(theme, err_label.c_str(), with_alpha(theme.color(ThemeField::Danger), 0.16f),
             theme.color(ThemeField::Danger));
    ImGui::SameLine(0.0f, 6.0f);
    ui_badge(theme, warn_label.c_str(), with_alpha(theme.color(ThemeField::Warning), 0.16f),
             theme.color(ThemeField::Warning));
    ImGui::SameLine(avail - 146.0f);
    if (ui_button(theme, "##problems-copy", "copy", 70.0f, 26.0f, 0, rows.empty(), reduce_motion_)) {
        std::string text;
        for (const auto& line : rows) text += "[" + line.level + "] " + line.text + "\n";
        ImGui::SetClipboardText(text.c_str());
        push("app", "problems copied");
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##problems-clear", "clear", 70.0f, 26.0f, 3, rows.empty(), reduce_motion_)) {
        std::lock_guard lock(console_mutex_);
        std::deque<ConsoleLine> kept;
        for (const auto& line : console_)
            if (line.level != "error" && line.level != "warn") kept.push_back(line);
        console_.swap(kept);
        warn_count_ = 0;
        error_count_ = 0;
        rows.clear();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##problems-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (rows.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 100.0f), row_w, "no problems in the output",
                 "errors and warnings show up here");
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& line = rows[i];
        ImGui::PushID(9500 + static_cast<int>(i));
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float row_h = 30.0f;
        ImGui::InvisibleButton("##prow", ImVec2(row_w, row_h));
        const bool hovered = ImGui::IsItemHovered();
        const ImU32 ink = line.level == "error" ? theme.color(ThemeField::Danger) : theme.color(ThemeField::Warning);
        if (hovered) {
            dl->AddRectFilled(pos, ImVec2(pos.x + row_w, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::SurfaceRaised), 0.7f), 8.0f);
            ImGui::SetTooltip("jump to line");
        }
        if (ImGui::IsItemClicked()) {
            // Jump to the first :<number> in the message (script.lua:12: ...).
            int target = 0;
            for (size_t k = 0; k + 1 < line.text.size(); ++k) {
                if (line.text[k] == ':' && std::isdigit(static_cast<unsigned char>(line.text[k + 1]))) {
                    size_t n = k + 1;
                    int value = 0;
                    while (n < line.text.size() && std::isdigit(static_cast<unsigned char>(line.text[n])) && value < 100000) {
                        value = value * 10 + (line.text[n] - '0');
                        ++n;
                    }
                    target = value;
                    break;
                }
            }
            if (target > 0) jump_to_line_in_tab(tabs_.active_index(), target - 1);
        }
        dl->AddCircleFilled(ImVec2(pos.x + 10.0f, pos.y + 15.0f), 3.4f, ink, 12);
        dl->AddText(ImVec2(pos.x + 22.0f, pos.y + 7.0f), theme.color(ThemeField::TextFaint), line.time.c_str());
        dl->AddText(ImVec2(pos.x + 76.0f, pos.y + 7.0f), ink, line.level.c_str());
        const std::string shown = ellipsize_text(line.text, row_w - 134.0f, false);
        dl->AddText(ImVec2(pos.x + 126.0f, pos.y + 7.0f), theme.color(ThemeField::Text), shown.c_str());
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · click a row to jump to its line");
    end_modal();
}

void App::draw_hub_modal() {
    if (!hub_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##hub", "Script hub", "RoScripts and ScriptBlox · keyless listings", 860.0f, 620.0f,
                         &hub_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const bool narrow = avail < 600.0f;

    // Compact toggle chip used for the filter toggles.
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
                    on ? theme.color(tint) : theme.color(ThemeField::TextDim), label);
        ImGui::PopID();
    };
    float row_x = 0.0f;
    auto flow = [&](float w) {
        if (row_x > 0.0f && row_x + 6.0f + w <= avail) {
            ImGui::SameLine(0.0f, 6.0f);
            row_x += 6.0f + w;
        } else {
            row_x = w;
        }
    };

    // Row 1: search field and the fetch buttons.
    bool query_has_focus = false;
    if (hub_focus_) {
        ImGui::SetKeyboardFocusHere();
        hub_focus_ = false;
    }
    if (!narrow) {
        ImGui::SetNextItemWidth(avail - 278.0f);
        if (ImGui::InputTextWithHint("##hub-query", "search scripts (e.g. blox fruits)", &hub_query_,
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            hub_fetch(hub_query_, hub_query_.empty());
        }
        query_has_focus = ImGui::IsItemFocused();
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##hub-search", "search", 78.0f, 30.0f, 1, false, reduce_motion_)) {
            hub_fetch(hub_query_, hub_query_.empty());
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##hub-trending", "trending", 84.0f, 30.0f, 0, false, reduce_motion_)) {
            hub_query_.clear();
            hub_fetch(std::string(), true);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui_button(theme, "##hub-clear-recent", "clear recent", 92.0f, 30.0f, 2, false, reduce_motion_)) {
            hub_clear_recent();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("wipe the recently-run history (run counters stay)");
        ImGui::Dummy(ImVec2(avail, 2.0f));
        // Row 2: filter field and game picker.
        ImGui::SetNextItemWidth(avail - 150.0f);
        ImGui::InputTextWithHint("##hub-filter", "filter list (title, game, source)", &hub_filter_);
        ImGui::SameLine(0.0f, 6.0f);
        const std::vector<std::string> game_choices = fx::hub_game_choices(hub_entries_);
        if (hub_game_index_ > static_cast<int>(game_choices.size()) - 1) hub_game_index_ = 0;
        std::vector<const char*> game_items;
        game_items.reserve(game_choices.size());
        for (const std::string& game : game_choices) game_items.push_back(game.c_str());
        ImGui::SetNextItemWidth(144.0f);
        if (!game_items.empty() && ImGui::Combo("##hubgame", &hub_game_index_, game_items.data(),
                                                static_cast<int>(game_items.size()))) {
            hub_row_sel_ = -1;
        }
        if (ImGui::IsItemHovered() && !game_items.empty()) ImGui::SetTooltip("show only scripts for one game");
        ImGui::Dummy(ImVec2(avail, 2.0f));
        // Row 3: source filter and list exchange.
        row_x = 0.0f;
        flow(56.0f);
        if (ui_button(theme, "##hub-src-all", "all", 56.0f, 28.0f, hub_source_ == 0 ? 4 : 0, false, reduce_motion_)) hub_source_ = 0;
        flow(92.0f);
        if (ui_button(theme, "##hub-src-ros", "RoScripts", 92.0f, 28.0f, hub_source_ == 1 ? 4 : 0, false, reduce_motion_)) hub_source_ = 1;
        flow(96.0f);
        if (ui_button(theme, "##hub-src-sb", "ScriptBlox", 96.0f, 28.0f, hub_source_ == 2 ? 4 : 0, false, reduce_motion_)) hub_source_ = 2;
        flow(96.0f);
        if (ui_button(theme, "##hub-export", "export list", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_export();
        flow(96.0f);
        if (ui_button(theme, "##hub-import", "import list", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_import();
        ImGui::Dummy(ImVec2(avail, 2.0f));
        // Row 4: toggles and the persisted lists.
        row_x = 0.0f;
        flow(ImGui::CalcTextSize("Keyless only").x + 26.0f);
        chip("keyless", "Keyless only", hub_keyless_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Favorites").x + 26.0f);
        chip("favs", "Favorites", hub_favs_only_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Recently run").x + 26.0f);
        chip("recent", "Recently run", hub_recent_only_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Sort by runs").x + 26.0f);
        chip("sortruns", "Sort by runs", hub_sort_runs_, ThemeField::Accent);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("order the rows by the run counter, most run first");
        flow(96.0f);
        if (ui_button(theme, "##hub-export-lists", "export lists", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_export_lists();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("write the star, history and run counters to workspace/caesium-hub-lists.json");
        flow(96.0f);
        if (ui_button(theme, "##hub-import-lists", "import lists", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_import_lists();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("merge counters (max) and stars from workspace/caesium-hub-lists.json");
        ImGui::Dummy(ImVec2(avail, 2.0f));
    } else {
        ImGui::SetNextItemWidth(avail);
        if (ImGui::InputTextWithHint("##hub-query", "search scripts (e.g. blox fruits)", &hub_query_,
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            hub_fetch(hub_query_, hub_query_.empty());
        }
        query_has_focus = ImGui::IsItemFocused();
        ImGui::Dummy(ImVec2(avail, 2.0f));
        row_x = 0.0f;
        flow(78.0f);
        if (ui_button(theme, "##hub-search", "search", 78.0f, 30.0f, 1, false, reduce_motion_)) {
            hub_fetch(hub_query_, hub_query_.empty());
        }
        flow(84.0f);
        if (ui_button(theme, "##hub-trending", "trending", 84.0f, 30.0f, 0, false, reduce_motion_)) {
            hub_query_.clear();
            hub_fetch(std::string(), true);
        }
        flow(92.0f);
        if (ui_button(theme, "##hub-clear-recent", "clear recent", 92.0f, 30.0f, 2, false, reduce_motion_)) {
            hub_clear_recent();
        }
        ImGui::Dummy(ImVec2(avail, 2.0f));
        ImGui::SetNextItemWidth(avail);
        ImGui::InputTextWithHint("##hub-filter", "filter list (title, game, source)", &hub_filter_);
        ImGui::Dummy(ImVec2(avail, 2.0f));
        const std::vector<std::string> game_choices = fx::hub_game_choices(hub_entries_);
        if (hub_game_index_ > static_cast<int>(game_choices.size()) - 1) hub_game_index_ = 0;
        std::vector<const char*> game_items;
        game_items.reserve(game_choices.size());
        for (const std::string& game : game_choices) game_items.push_back(game.c_str());
        ImGui::SetNextItemWidth(avail);
        if (!game_items.empty() && ImGui::Combo("##hubgame", &hub_game_index_, game_items.data(),
                                                static_cast<int>(game_items.size()))) {
            hub_row_sel_ = -1;
        }
        ImGui::Dummy(ImVec2(avail, 2.0f));
        row_x = 0.0f;
        flow(56.0f);
        if (ui_button(theme, "##hub-src-all", "all", 56.0f, 28.0f, hub_source_ == 0 ? 4 : 0, false, reduce_motion_)) hub_source_ = 0;
        flow(92.0f);
        if (ui_button(theme, "##hub-src-ros", "RoScripts", 92.0f, 28.0f, hub_source_ == 1 ? 4 : 0, false, reduce_motion_)) hub_source_ = 1;
        flow(96.0f);
        if (ui_button(theme, "##hub-src-sb", "ScriptBlox", 96.0f, 28.0f, hub_source_ == 2 ? 4 : 0, false, reduce_motion_)) hub_source_ = 2;
        flow(96.0f);
        if (ui_button(theme, "##hub-export", "export list", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_export();
        flow(96.0f);
        if (ui_button(theme, "##hub-import", "import list", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_import();
        ImGui::Dummy(ImVec2(avail, 2.0f));
        row_x = 0.0f;
        flow(ImGui::CalcTextSize("Keyless only").x + 26.0f);
        chip("keyless", "Keyless only", hub_keyless_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Favorites").x + 26.0f);
        chip("favs", "Favorites", hub_favs_only_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Recently run").x + 26.0f);
        chip("recent", "Recently run", hub_recent_only_, ThemeField::Accent);
        flow(ImGui::CalcTextSize("Sort by runs").x + 26.0f);
        chip("sortruns", "Sort by runs", hub_sort_runs_, ThemeField::Accent);
        flow(96.0f);
        if (ui_button(theme, "##hub-export-lists", "export lists", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_export_lists();
        flow(96.0f);
        if (ui_button(theme, "##hub-import-lists", "import lists", 96.0f, 28.0f, 2, false, reduce_motion_)) hub_import_lists();
        ImGui::Dummy(ImVec2(avail, 2.0f));
    }

    // Status line and notice.
    {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted(hub_loading_ ? "loading..." : hub_status_.c_str());
        ImGui::PopStyleColor();
        if (!hub_notice_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Warning));
            ImGui::TextWrapped("%s", hub_notice_.c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::Dummy(ImVec2(avail, 2.0f));

    const float list_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##hub-list", ImVec2(avail, list_h), false);
    const float card_w = ImGui::GetContentRegionAvail().x;
    const char* source = hub_source_ == 1 ? "roscripts" : (hub_source_ == 2 ? "scriptblox" : "");
    const std::vector<int> ranked_rows = fx::hub_search_rows(
        hub_entries_, hub_filter_, source, hub_keyless_, hub_favs_only_, hub_recent_only_,
        hub_favorites_, hub_recent_);
    const std::vector<std::string> game_choices = fx::hub_game_choices(hub_entries_);
    const std::string game_pick =
        hub_game_index_ > 0 && hub_game_index_ < static_cast<int>(game_choices.size())
            ? game_choices[static_cast<size_t>(hub_game_index_)]
            : std::string();
    const std::vector<int> game_rows = fx::hub_rows_by_game(hub_entries_, ranked_rows, game_pick);
    const std::vector<int> rows = hub_sort_runs_
        ? fx::hub_rows_by_runs(hub_entries_, hub_runs_, game_rows)
        : game_rows;
    const int shown = static_cast<int>(rows.size());
    // Keyboard-first hub: Up/Down move the selection highlight over the ranked
    // rows and Enter runs it, so the filter box is the whole flow. delta 0
    // clamps the selection when a shorter filter result list came back; Enter
    // only fires with a filter active so a bare list never runs a script
    // behind the user's back.
    const bool filter_active = hub_filter_[0] != '\0';
    const bool sel_down = ImGui::IsKeyPressed(ImGuiKey_DownArrow, true);
    const bool sel_up = ImGui::IsKeyPressed(ImGuiKey_UpArrow, true);
    if (sel_down) hub_row_sel_ = fx::hub_selection_move(hub_row_sel_, shown, 1);
    if (sel_up) hub_row_sel_ = fx::hub_selection_move(hub_row_sel_, shown, -1);
    hub_row_sel_ = fx::hub_selection_move(hub_row_sel_, shown, 0);
    const bool sel_moved = sel_down || sel_up;
    if (filter_active && shown > 0 && !hub_loading_ && !query_has_focus &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
        const int pick = hub_row_sel_ >= 0 ? hub_row_sel_ : 0;
        const int entry_index = rows[static_cast<size_t>(pick)];
        if (!hub_entries_[static_cast<size_t>(entry_index)].code.empty()) hub_run(entry_index);
    }
    if (shown == 0) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        if (hub_loading_) {
            ui_empty(theme, ImVec2(c.x + card_w * 0.5f, c.y + 100.0f), card_w, "loading scripts...",
                     "asking RoScripts and ScriptBlox");
        } else if (hub_entries_.empty()) {
            ui_empty(theme, ImVec2(c.x + card_w * 0.5f, c.y + 100.0f), card_w, "no scripts yet",
                     "press trending or search for a game");
        } else {
            ui_empty(theme, ImVec2(c.x + card_w * 0.5f, c.y + 100.0f), card_w, "no scripts match this filter",
                     "clear the filter or turn a toggle off");
        }
    }
    int display_row = 0;
    for (const int i : rows) {
        const hub::Entry& entry = hub_entries_[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const ImVec2 card_pos = ImGui::GetCursorScreenPos();
        const float card_h = 96.0f;
        const bool selected = display_row == hub_row_sel_;
        ImGui::InvisibleButton("##card", ImVec2(card_w, card_h));
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) hub_row_sel_ = display_row;
        if (selected && sel_moved) ImGui::SetScrollHereY(0.4f);
        const float e = ui_hover(hovered, reduce_motion_);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(card_pos, ImVec2(card_pos.x + card_w, card_pos.y + card_h),
                          selected ? with_alpha(theme.color(ThemeField::Accent), 0.10f)
                                   : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.45f + 0.35f * e),
                          10.0f);
        dl->AddRect(card_pos, ImVec2(card_pos.x + card_w, card_pos.y + card_h),
                    selected ? with_alpha(theme.color(ThemeField::Accent), 0.55f)
                             : with_alpha(theme.color(ThemeField::Border), 0.85f),
                    10.0f, 0, selected ? 1.5f : 1.0f);
        if (selected) {
            dl->AddRectFilled(ImVec2(card_pos.x, card_pos.y + 10.0f),
                              ImVec2(card_pos.x + 3.0f, card_pos.y + card_h - 10.0f),
                              theme.color(ThemeField::Accent), 1.5f);
        }
        const char* src_label = entry.source == "roscripts" ? "RoScripts" : "ScriptBlox";
        const float src_w = ImGui::CalcTextSize(src_label).x + 14.0f;
        const char* ver_label = entry.verified ? "verified" : "unverified";
        const float ver_w = ImGui::CalcTextSize(ver_label).x + 14.0f;
        const float title_max = std::max(60.0f, card_w - 24.0f - src_w - ver_w - 16.0f);
        const std::string title = ellipsize_text(entry.title, title_max, false);
        dl->AddText(ImVec2(card_pos.x + 14.0f, card_pos.y + 10.0f), theme.color(ThemeField::Text), title.c_str());
        const float title_w = ImGui::CalcTextSize(title.c_str()).x;
        const float badge_x = card_pos.x + 14.0f + title_w + 10.0f;
        const ImVec2 sp(badge_x, card_pos.y + 9.0f);
        dl->AddRectFilled(sp, ImVec2(sp.x + src_w, sp.y + 20.0f),
                          with_alpha(theme.color(ThemeField::SurfaceHover), 0.9f), 10.0f);
        dl->AddText(ImVec2(sp.x + 7.0f, sp.y + 2.0f), theme.color(ThemeField::TextDim), src_label);
        const ImVec2 vp(badge_x + src_w + 6.0f, card_pos.y + 9.0f);
        const ImU32 ver_ink = entry.verified ? theme.color(ThemeField::Success) : theme.color(ThemeField::Warning);
        dl->AddRectFilled(vp, ImVec2(vp.x + ver_w, vp.y + 20.0f), with_alpha(ver_ink, 0.14f), 10.0f);
        dl->AddText(ImVec2(vp.x + 7.0f, vp.y + 2.0f), ver_ink, ver_label);
        // Summary line and the run counter.
        const int runs = hub::run_count(hub_runs_, entry);
        const std::string runs_text = std::to_string(runs) + (runs == 1 ? " run" : " runs");
        const float runs_w = ImGui::CalcTextSize(runs_text.c_str()).x;
        const std::string summary = ellipsize_text(hub::summary_line(entry), std::max(40.0f, card_w - 28.0f - runs_w - 12.0f), false);
        dl->AddText(ImVec2(card_pos.x + 14.0f, card_pos.y + 34.0f), theme.color(ThemeField::TextDim), summary.c_str());
        dl->AddText(ImVec2(card_pos.x + card_w - runs_w - 14.0f, card_pos.y + 34.0f), theme.color(ThemeField::TextFaint),
                    runs_text.c_str());
        // Action buttons along the bottom of the card.
        const float by = card_pos.y + card_h - 36.0f;
        ImGui::SetCursorScreenPos(ImVec2(card_pos.x + 14.0f, by));
        if (ui_button(theme, "##hub-run", "run", 62.0f, 26.0f, 1, entry.code.empty(), reduce_motion_)) hub_run(i);
        ImGui::SetCursorScreenPos(ImVec2(card_pos.x + 14.0f + 68.0f, by));
        if (ui_button(theme, "##hub-view", "view code", 86.0f, 26.0f, 0, entry.code.empty(), reduce_motion_)) hub_view(i);
        ImGui::SetCursorScreenPos(ImVec2(card_pos.x + 14.0f + 160.0f, by));
        if (ui_button(theme, "##hub-save", "save", 62.0f, 26.0f, 0, entry.code.empty(), reduce_motion_)) hub_save(i);
        const bool starred = hub::is_favorite(hub_favorites_, entry);
        ImGui::SetCursorScreenPos(ImVec2(card_pos.x + 14.0f + 228.0f, by));
        if (ui_button(theme, "##hub-star", starred ? "unstar" : "star", 72.0f, 26.0f, starred ? 4 : 0, false, reduce_motion_)) {
            hub_toggle_favorite(i);
        }
        if (entry.verified && !entry.keyless && card_w > 520.0f) {
            dl->AddText(ImVec2(card_pos.x + 14.0f + 312.0f, by + 5.0f), theme.color(ThemeField::TextFaint),
                        "needs key at runtime");
        }
        ImGui::SetCursorScreenPos(ImVec2(card_pos.x, card_pos.y + card_h));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
        ++display_row;
    }
    ImGui::EndChild();
    std::string footer = std::to_string(shown) + " of " + std::to_string(hub_entries_.size()) +
                         " scripts shown · " + std::to_string(hub_favorites_.size()) + " starred · " +
                         std::to_string(hub_recent_.size()) + " recent";
    if (!hub_filter_.empty()) footer += " · filter: " + hub_filter_;
    modal_footer_hint(theme, footer.c_str());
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
