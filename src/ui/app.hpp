#pragma once

#include "agent.hpp"
#include "common/autoexec.hpp"
#include "common/bookmarks.hpp"
#include "common/brackets.hpp"
#include "common/breadcrumb.hpp"
#include "common/caseops.hpp"
#include "common/colors.hpp"
#include "common/complete.hpp"
#include "common/inlay.hpp"
#include "common/workspace_symbols.hpp"
#include "common/call_hierarchy.hpp"
#include "common/streamer.hpp"
#include "common/docstats.hpp"
#include "common/encoding.hpp"
#include "common/luau_format.hpp"
#include "common/queue_history.hpp"
#include "common/replace.hpp"
#include "common/frame.hpp"
#include "common/outline.hpp"
#include "common/search.hpp"
#include "common/workspace_search.hpp"
#include "common/indent_guides.hpp"
#include "common/type_defs.hpp"
#include "common/require_links.hpp"
#include "common/occurrences.hpp"
#include "common/todos.hpp"
#include "common/settings_io.hpp"
#include "common/workspace_presets.hpp"
#include "common/runqueue.hpp"
#include "common/scripthub.hpp"
#include "common/transform_history.hpp"
#include "inject/inject.hpp"
#include "ui/action_log.hpp"
#include "common/linediff.hpp"
#include "common/sticky.hpp"
#include "common/symbols.hpp"
#include "common/sighelp.hpp"
#include "ui/command_palette.hpp"
#include "ui/palette_recents.hpp"
#include "ui/toast_copy.hpp"
#include "ui/toast_dismiss.hpp"
#include "ui/wc_popover.hpp"
#include "ui/log_filter.hpp"
#include "ui/problems_model.hpp"
#include "ui/diagnostics.hpp"
#include "ui/first_run.hpp"
#include "ui/session_stats.hpp"
#include "ui/settings_transfer.hpp"
#include "ui/session_export.hpp"
#include "ui/hub_sort.hpp"
#include "ui/hub_game.hpp"
#include "ui/session_streak.hpp"
#include "ui/settings_search.hpp"
#include "ui/status_banner.hpp"
#include "ui/line_ruler.hpp"
#include "ui/recent_files.hpp"
#include "ui/tab_duplicate.hpp"
#include "ui/tab_reopen.hpp"
#include "ui/tabs.hpp"
#include "ui/word_wrap.hpp"
#include "ui/theme.hpp"
#include "ui/theme_cycle.hpp"
#include "ui/toast_fx.hpp"
#include "ui/toast_history.hpp"
#include "ui/updates.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class TextEditor;

namespace cae::ui {

struct ConsoleLine {
    std::string level;
    std::string text;
    std::string time;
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

// ---- shared modal shell and widgets (look.cpp) ----------------------------
// One rounded panel with a title, a subtitle and a close button for every
// modal, so the workspace reads as one product instead of a stack of default
// ImGui windows.
struct ModalSpec {
    const char* id = "";
    const char* title = "";
    const char* subtitle = nullptr;
    float width = 560.0f;
    float height = 420.0f;
    bool* open = nullptr;
    bool popup = false;
    bool auto_height = false;
    float top = 0.0f;
};
bool begin_modal(const Theme& theme, const ModalSpec& spec);
void end_modal(bool popup = false);
void modal_footer_hint(const Theme& theme, const char* text);

// Button styles: 0 neutral, 1 primary, 2 ghost, 3 danger, 4 soft accent.
bool ui_button(const Theme& theme, const char* id, const char* label, float width,
               float height = 32.0f, int style = 0, bool disabled = false, bool reduced = false);
bool ui_toggle_row(const Theme& theme, const char* id, const char* label, const char* hint,
                   bool* value, bool reduced = false);
void ui_section(const Theme& theme, const char* title);
void ui_kbd(const Theme& theme, const char* keys);
void ui_badge(const Theme& theme, const char* text, ImU32 bg, ImU32 ink);
void ui_empty(const Theme& theme, ImVec2 center, float width, const char* title, const char* hint);
float ui_hover(bool hovered, bool reduced);

class App {
public:
    ~App();
    bool initialize(HWND window, std::string& error);
    void shutdown();
    void frame();

    // Called from the window procedure when files are dropped on the window.
    // The paths are queued and opened at the start of the next frame.
    void queue_drop(std::wstring path);

    bool wants_quit() const { return quit_; }
    // Close safeguard: counted from the tab model, asked at the window proc.
    bool should_confirm_close();
    void show_close_confirm();

    // Used by --render so image capture never reads or writes the user's
    // %APPDATA%\Caesium state, and can show the rgb theme without saving it.
    void set_data_root(std::wstring root) { data_root_ = std::move(root); }
    void preview_theme(const std::string& id);
    void preview_mode(bool simple) { simple_mode_ = simple; }
    void set_render_mode(bool on) { render_mode_ = on; }
    void preview_settings() {
        settings_open_ = true;
        settings_search_[0] = '\0';
        clear_session_banner();
    }
    void preview_shortcuts() { settings_open_ = false; shortcuts_open_ = true; clear_session_banner(); }
    // --render: focus mode while typing — sidebar tool tiles hidden, banner
    // strip dimmed, editor front and centre. Advanced layout so the sidebar is
    // in the shot; the activity log modal from an earlier capture is closed.
    void preview_focus() {
        settings_open_ = false;
        shortcuts_open_ = false;
        tips_open_ = false;
        log_open_ = false;
        simple_mode_ = false;
        focus_mode_ = true;
        editor_focused_ = true;
        set_session_banner("attached to the sandbox \xc2\xb7 focus mode dims the chrome", false);
    }
    // --render: the first-run tips strip with its three chord rows.
    void preview_tips() {
        settings_open_ = false;
        shortcuts_open_ = false;
        tips_open_ = true;
        tips_dismissed_ = false;
        clear_session_banner();
    }
    // --render: a fresh scratch tab shows the welcome panel in the editor,
    // with three recent files and the simple-mode layout.
    void preview_welcome() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        hub_open_ = false;
        clear_session_banner();
        toasts_.clear();
        simple_mode_ = true;
        recent_.clear();
        recent_.push_back("C:\\scripts\\farm.lua");
        recent_.push_back("C:\\scripts\\auto-reap.lua");
        recent_.push_back("C:\\scripts\\teleport.lua");
        new_tab();
    }
    // --render: the tab strip with the first two tabs pinned to the front
    // (accent bar, context menu path) while focus mode is off again.
    void preview_tab_pins() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        new_tab();
        new_tab();
        new_tab();
        pin_tab(1, true);
        pin_tab(2, true);
    }
    // --render: reopen the just-closed scratch tab — the strip gets it back
    // with its content and the success toast names it.
    void preview_reopen() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        new_tab();
        close_tab(static_cast<int>(tabs_.count()) - 1);
        reopen_closed_tab();
    }
    // --render: duplicate the active tab — the clone lands right after the
    // original, named " (copy)", with the success toast.
    void compare_tabs();
    // 0.116.0: full sticky scroll. Every enclosing block header at least 6
    // lines above the cursor stacks at the top of the editor, outermost first.
    std::vector<sticky::Header> sticky_headers_;
    std::vector<sticky::Header> sticky_rows_for() const;
    // 0.116.0: hover info. -1 follows the mouse; a byte offset forces the
    // tooltip for the render capture.
    int hover_force_offset_ = -1;
    size_t hover_hash_ = 0;
    size_t hover_offset_ = 0;
    std::string hover_cache_;
    // Inlay hints cache: the text hash and the hints found for it.
    size_t inlay_hash_ = 0;
    std::vector<inlay::Hint> inlay_cache_;
    // 0.123.0: occurrence highlight cache, keyed by text hash and cursor.
    size_t occurrence_hash_ = 0;
    size_t occurrence_cursor_ = static_cast<size_t>(-1);
    std::vector<occurrences::Span> occurrence_cache_;
    // 0.118.0: signature help. -1 follows the cursor; a byte offset forces the
    // popup for the render capture.
    int sig_force_offset_ = -1;
    size_t sig_hash_ = 0;
    size_t sig_offset_ = 0;
    sighelp::Result sig_cache_;
    bool any_modal_open() const {
        return updates_open_ || env_open_ || diag_open_ || log_open_ || hub_open_ ||
               explorer_open_ || problems_open_ || rename_open_ || palette_is_open_ ||
               command_open_ || complete_open_ || goto_open_ || tab_search_open_ ||
               tab_replace_preview_open_ ||
               presets_open_ || history_open_ || stats_open_ || colors_open_ ||
               references_open_ || symbol_rename_open_ || encoding_open_ ||
               format_preview_open_ || replace_preview_open_ || queue_history_open_ ||
               workspace_symbols_open_ || call_hierarchy_open_ ||
               type_defs_open_ || require_links_open_ || todos_open_ || agent_open_ ||
               shortcuts_open_ || tips_open_ || settings_open_ || find_open_;
    }
    void draw_tab_diff_modal();
    // --render: the tab-diff panel over a two-tab session.
    void preview_tab_diff() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        compare_tabs();
        tab_diff_open_ = true;
    }
        void preview_duplicate_tab() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        duplicate_tab();
    }
    // --render: word wrap toggled on — the success toast names the new state.
    void preview_word_wrap() {
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        word_wrap_ = false;
        toggle_word_wrap();
    }
    // --render: minimap off, the editor back to full width.
    void preview_minimap_off() {
        minimap_ = false;
        toasts_.clear();
    }
    // --render: the active strip tab swapped for an inline rename edit.
    void preview_tab_rename() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        // The strip clips overflow tabs at narrow sizes, so the capture
        // renames the first visible tab rather than the active one.
        const int index = tabs_.count() > 0 ? 0 : -1;
        if (index >= 0) {
            rename_tab(index, true);
            tab_rename_buffer_ = "auto farm.lua ";
        }
    }
    // --render: the hub with its recent history just wiped — the
    // clear-recents button row and the confirmation toast naming the count.
    void preview_hub_clear_recent() {
        format_preview_open_ = false;
        clear_session_banner();
        env_open_ = false;
        diag_open_ = false;
        log_open_ = false;
        tab_rename_active_ = false;  // the -renametab capture ran just before
        preview_hub();
        toasts_.clear();  // preview_hub seeds the state; this capture shows only the clear
        hub_clear_recent();
    }
    // --render: the backup reminder strip over a dirty buffer born well past
    // the threshold, with no autosave snapshot to cover it.
    void preview_backup_remind() {
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        backup_remind_dismissed_ = false;
        sync_active_tab();
        if (EditorTab* tab = active_tab(); tab) {
            tab->dirty = true;
            tab->dirty_since_ms = GetTickCount64() - 60ull * 1000ull * 31ull;
        }
    }
    // --render: the status-bar "backup now" button with its path toast.
    void preview_backup_now() {
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        toasts_.clear();
        const ULONGLONG now = GetTickCount64();
        toasts_.push_back(Toast{"backup saved \xc2\xb7 C:\\scripts\\farm.lua",
                                now, now + 8000, fx::ToastKind::Success});
    }
    // --render: the close-confirm strip over a dirty buffer born well past
    // the threshold, as if the X had just been clicked.
    void preview_close_confirm() {
        tips_open_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        clear_session_banner();
        sync_active_tab();
        if (EditorTab* tab = active_tab(); tab) tab->dirty = true;
        show_close_confirm();
    }
    // --render: the degraded-core banner with the init error the diagnostics
    // reported, and the settings modal filtered by the search field.
    // --render: the mandatory-update gate (0.80.0) — a newer release is known,
    // so the top-bar chip turns amber and the updates panel opens with the
    // gate reason.
    void preview_update_gate();
    void preview_update_gate_clear() {
        updates_open_ = false;
        updates_.preview(UpdateSnapshot{});
    }
    void preview_degraded_banner() {
        settings_open_ = false;
        problems_open_ = false;
        diag_open_ = false;
        clear_session_banner();
        fx::degraded_banner_report(degraded_banner_,
                                   "core init degraded: offsets map is for a newer Roblox build");
        // Born in the past so the capture shows the settled strip, not the
        // 160 ms ease-in at opacity zero.
        degraded_banner_born_ = GetTickCount64() - (fx::kBannerAppearMs + 200);
    }
    void preview_settings_search() {
        settings_open_ = true;
        simple_mode_ = false;
        clear_session_banner();
        fx::degraded_banner_dismiss(degraded_banner_);
        degraded_banner_.message.clear();
        std::snprintf(settings_search_, sizeof(settings_search_), "opacity");
    }
    void preview_completion() { complete_open_at_cursor(); }
    void preview_replace() {
        complete_open_ = false;
        find_open_ = true;
        find_focus_ = false;
        replace_focus_ = false;
        find_buffer_ = "print";
        replace_buffer_ = "warn";
        find_status_ = "3 matches";
    }
    void preview_replace_all() {
        complete_open_ = false;
        find_buffer_ = "print";
        replace_buffer_ = "warn";
        find_match_case_ = true;
        replace_all_matches();
        find_open_ = true;
        find_focus_ = false;
        replace_focus_ = false;
    }
    void preview_goto() {
        find_open_ = false;
        open_goto();
        goto_focus_ = false;
        goto_query_ = "12";
        goto_status_.clear();
    }
    void preview_recent_palette();
    // --render: the Ctrl+K command palette over the full command list.
    void preview_command_palette() {
        palette_is_open_ = false;
        complete_open_ = false;
        find_open_ = false;
        goto_open_ = false;
        command_open();
        command_focus_ = false;
        // Show the tab-history status hint in the capture when a tab exists.
        if (last_tab_hint_.empty()) {
            if (const EditorTab* tab = tabs_.active()) last_tab_hint_ = tab->name;
        }
    }
    void preview_save_output() {
        palette_is_open_ = false;
        command_open_ = false;
        save_console_output();
    }
    void preview_duplicate_line();
    void preview_comment_toggle();
    void preview_search();
    void preview_presets();
    void preview_queue();
    bool preview_history();
    void preview_line_tools();
    void preview_caseops();
    void preview_stats();
    void preview_colors();
    void preview_crumbs();
    void preview_minimap();
    void preview_encoding();
    void preview_format();
    void preview_replace_preview();
    void preview_queue_history();
    void preview_bookmarks();
    void preview_outline();
    void preview_environment();
    // --render: the live diagnostics panel over a sample diagnostics reply.
    void preview_diagnostics();
    // --render: the activity log over a seeded sample of recent events.
    void preview_action_log();
    // --render: a stacked success/info/error toast corner for the capture.
    void preview_toasts() {
        problems_open_ = false;
        hover_force_offset_ = -1;
        toasts_.clear();
        const ULONGLONG now = GetTickCount64();
        toasts_.push_back(Toast{"settings saved", now, now + 8000, fx::ToastKind::Success});
        toasts_.push_back(Toast{"accent · violet", now, now + 8000, fx::ToastKind::Info});
        toasts_.push_back(Toast{"core pipe timeout", now, now + 8000, fx::ToastKind::Error});
    }
    // --render: the click-to-copy toast — the top toast freshly clicked, its
    // "copied" tick still alive next to the text.
    void preview_toast_copy() {
        preview_toasts();
        toasts_.back().copied_at = GetTickCount64() - 150;
    }
    // Toast dismissal (0.77.0): the × kills just that toast, order preserved.
    void dismiss_toast(size_t index) {
        if (!fx::toast_remove_at(toasts_, index)) return;
        log_action("app", "toast dismissed");
    }
    // --render: the toast stack with one toast already dismissed — two
    // toasts left, each with its × close button in the right padding.
    void preview_toast_dismiss() {
        preview_toasts();
        dismiss_toast(1);  // the middle (info) toast is the dismissed one
    }
    // Word-count popover (0.77.0): the status segment clicked, the detail
    // counts open above the bar.
    void preview_wc_popover();
    // --render: the zoom badge (0.78.0) — the status bar chip at 125 %,
    // freshly inside its two-second hold.
    void preview_zoom_badge() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        presets_open_ = false;
        history_open_ = false;
        stats_open_ = false;
        colors_open_ = false;
        goto_open_ = false;
        complete_open_ = false;
        find_open_ = false;
        palette_is_open_ = false;
        tab_search_open_ = false;
        problems_open_ = false;
        wc_popover_open_ = false;  // the -wcpop capture ran just before
        toasts_.clear();
        font_size_ = 20;  // 125 % — three ladder rungs above the default
        zoom_badge_born_ = GetTickCount64() - 400;
    }
    // --render cleanup: back to the default zoom so no later capture keeps
    // the badge alive.
    void preview_zoom_badge_clear() {
        font_size_ = settings_io::kDefaultFontSize;
        zoom_badge_born_ = 0;
    }
    // --render: the unsaved-changes dot (0.78.0) — a pinned dirty tab with
    // the dot beside its label, and a dirty label so long it overflows and
    // hides its dot.
    void preview_tab_dot() {
        tips_open_ = false;
        focus_mode_ = false;
        editor_focused_ = false;
        settings_open_ = false;
        shortcuts_open_ = false;
        problems_open_ = false;
        wc_popover_open_ = false;  // the -wcpop capture ran just before
        clear_session_banner();
        toasts_.clear();
        tab_dot_saved_name_.clear();
        new_tab();
        const int fresh = static_cast<int>(tabs_.count()) - 1;
        if (fresh < 0) return;
        const ULONGLONG now = GetTickCount64();
        if (fresh >= 1) {
            EditorTab& wide = tabs_.items()[static_cast<size_t>(fresh - 1)];
            tab_dot_saved_name_ = wide.name;
            wide.name = "auto-reap-replay-long-session-script.lua";
            wide.dirty = true;
            wide.dirty_since_ms = now;
        }
        EditorTab& fresh_tab = tabs_.items()[static_cast<size_t>(fresh)];
        fresh_tab.dirty = true;
        fresh_tab.dirty_since_ms = now;
        tabs_.pin(fresh, nullptr);  // pinned + dirty: the dot stays
    }
    // --render cleanup: clear the dirty flags and restore the borrowed name
    // so no later capture keeps the dot or the long label.
    void preview_tab_dot_clear() {
        for (EditorTab& tab : tabs_.items()) {
            tab.dirty = false;
            tab.dirty_since_ms = 0;
            if (!tab_dot_saved_name_.empty() &&
                tab.name == "auto-reap-replay-long-session-script.lua") {
                tab.name = tab_dot_saved_name_;
            }
        }
        tab_dot_saved_name_.clear();
    }
    // --render: the Ctrl+K command palette with its recents section — the
    // last executed commands on top, newest first, under the muted header.
    void preview_command_recent() {
        palette_is_open_ = false;
        complete_open_ = false;
        find_open_ = false;
        goto_open_ = false;
        palette_recents_.clear();
        palette_recents_.push_back({"cycle theme", "Ctrl+Alt+T", "cycle_theme"});
        palette_recents_.push_back({"open diagnostics...", "core pid, uptime, init state, pipe", "open_diag"});
        palette_recents_.push_back({"toggle word wrap", "Ctrl+Alt+W", "toggle_word_wrap"});
        command_open();
        command_focus_ = false;
    }
    void preview_hub();
    void preview_hub_game_filter();
    // --render: the workspace rail with a search typed (0.87.0) \u2014 shown/total
    // header, the clear button inside the field and, when nothing matches, the
    // empty line naming the query. Seeds three scripts in the render data
    // folder and switches to the advanced layout so the rail is in the shot.
    void preview_script_filter(const char* query);
    void preview_script_filter_clear();
    void preview_explorer();
    // --render: the explorer with a filter typed, the match count in the
    // subtitle and only the matching rows in the list.
    void preview_explorer_filter();
    void preview_problems();
    // --render: the same Problems view on the errors-only chip (0.112.0).
    void preview_problems_errors();
    // --render: the editor with live lint squiggles under the code and the
    // problems count in the status bar (0.113.0).
    void preview_underlines();
    // --render: the problems view over a script with the new 0.115.0 lints.
    void preview_lints();
    // --render: the hover tooltip over a documented function (0.116.0).
    void preview_hover();
    // --render: the hover tooltip over a Roblox API member with its type and
    // read-only note, plus the new API lints in the editor (0.127.0).
    void preview_api_hover();
    // --render: the stacked sticky headers over a deep nested block (0.116.0).
    void preview_sticky();
    // --render: the references list of the local under the cursor (0.114.0).
    void preview_references();
    // --render: the rename symbol box with the new name typed (0.114.0).
    void preview_symbol_rename();
    // --render: find in all tabs with the replace row filled (0.117.0).
    void preview_replace_tabs();
    // --render: the replace-in-all-tabs preview before apply (0.117.0).
    void preview_replace_tabs_preview();
    // --render: the problems view with fix all and every safe fix kind (0.117.0).
    void preview_fixall();
    // --render: signature help while typing a call (0.118.0).
    void preview_signature();
    // --render: signature help on a Roblox API call (0.118.0).
    void preview_signature_api();
    // --render: the problems view with the 0.118.0 lints and fixes (0.118.0).
    void preview_lints2();
    // --render: inlay hints after local declarations without a type (0.119.0).
    void preview_inlay();
    // --render: the problems view with the 0.119.0 lints and fixes (0.119.0).
    void preview_lints3();
    // --render: workspace symbols across two tabs with a query typed (0.120.0).
    void preview_workspace_symbols();
    // --render: call hierarchy of a function with callers and calls (0.120.0).
    void preview_call_hierarchy();
    // --render: streamer mode on with masked paths in the output (0.120.0).
    void preview_streamer();
    // --render: find in workspace files with matches across the workspace
    // folder on disk (0.121.0).
    void preview_workspace_search();
    // --render: the replace-in-workspace-files preview before apply (0.121.0).
    void preview_workspace_replace_preview();
    // --render: the matching bracket pair highlighted under the cursor (0.121.0).
    void preview_brackets();
    // --render: indent guides in a nested script (0.121.0).
    void preview_indent_guides();
    // --render: the type definition modal of a Roblox class (0.122.0).
    void preview_type_defs();
    // --render: the require links modal with found and missing targets (0.122.0).
    void preview_require_links();
    // --render: regex search in the find bar with matches (0.123.0).
    void preview_regex();
    // --render: every occurrence of the symbol under the cursor (0.123.0).
    void preview_occurrences();
    // --render: the todos modal with TODO and FIXME comments (0.123.0).
    void preview_todos();
    // --render: the repo agent modal with its real checks, learned stats and
    // one-line report (0.128.0).
    void preview_agent();
    // --render: show the attach handshake while the core pipe is still being
    // retried (amber strip) and the result toasts in the same frame.
    void preview_attach_wait(unsigned seconds);
    // --render: attach preflight (0.82.0) — a Fishstrap copy in a loaded place
    // by its client log, so the status bar and the target card print the
    // loader, the signal and the pid. preview_preflight_clear restores the
    // live target list after the capture.
    void preview_preflight();
    void preview_preflight_clear();

private:
    void draw_chrome();
    void draw_sidebar();
    void draw_workspace();
    void draw_tab_strip();
    void draw_backup_remind();
    void draw_close_confirm();
    void draw_editor();
    void draw_minimap(TextEditor& editor, const std::string& text, float width, float line_height);
    // Live lint underlines, gutter bars and hover text over the active editor.
    void draw_editor_diags(TextEditor& editor, const std::string& text);
    // Signature help popup while the cursor is inside a call (0.118.0).
    void draw_signature_help(TextEditor& editor, const std::string& text);
    void draw_console();
    void draw_status_bar();
    void draw_updates_modal();
    void draw_env_modal();
    void draw_diag_modal();
    void draw_log_modal();
    void draw_hub_modal();
    void draw_explorer_modal();
    void draw_problems_modal();
    // Problems view (0.112.0): open, rebuild from open tabs plus output, step
    // with F8 / Shift+F8, toggle with Ctrl+Shift+M.
    void open_problems();
    void toggle_problems();
    void rebuild_problems();
    void problem_step(bool forward);
    void fix_deprecated_tab(int index);
    void fix_unused_name_tab(int index, int line, const std::string& name);
    void fix_comparison_tab(int index, int line, int column);
    void fix_chained_comparison_tab(int index, int line, int column);
    void fix_misleading_and_or_tab(int index, int line, int column);
    void fix_duplicate_condition_tab(int index, int line, int column);
    void fix_same_line_tab(int index, int line, int column);
    void fix_table_operation_tab(int index, int line, int column, const std::string& token);
    // API lints (0.126.0): replace a case-only API name and turn a method
    // call's '.' into ':'.
    void fix_api_name_tab(int index, int line, int column, int length, const std::string& replacement);
    void fix_dot_method_tab(int index, int line, int column);
    void fix_all_problems();
    // Symbol navigation (0.114.0): go to declaration (F12 / Ctrl+Click), find
    // references (Shift+F12) and rename symbol (Ctrl+F12).
    void goto_declaration();
    void goto_declaration_at(size_t offset);
    // Go to type definition (0.122.0): jumps to a `type` alias or opens the
    // class or enum info modal.
    void goto_type_definition();
    void open_type_defs(const std::string& type_name);
    void draw_type_defs_modal();
    // Require links (0.122.0): Ctrl+Click on a require string opens the file,
    // and the modal lists every require in the active tab.
    void open_require_links();
    void draw_require_links_modal();
    // Repo agent (0.128.0): one-line sidebar status, modal with checks and
    // learned stats, and the real observe/decide/act/learn cycle.
    cae::agent::ActionOptions agent_options() const;
    void refresh_agent_status();
    void refresh_agent();
    void open_agent();
    void run_agent_cycle(bool dry_run);
    void draw_agent_modal();
    // TODOs (0.123.0): TODO, FIXME, HACK, NOTE, BUG and XXX comments in the
    // open tabs or the workspace files.
    void open_todos();
    void refresh_todos();
    void draw_todos_modal();
    void jump_to_todo(int index);
    std::vector<cae::search::Source> todo_sources();
    bool open_require_at(size_t offset);
    std::string workspace_relative_path(const std::string& path_utf8) const;
    std::wstring workspace_script_path(const std::string& relative);
    std::vector<std::string> workspace_relative_files();
    void refresh_require_links_cache(const std::string& text, const std::string& file);
    bool editor_offset_at_mouse(TextEditor& editor, const std::string& text, size_t& offset);
    void find_references();
    // Workspace symbols (0.120.0): search functions, locals and for names in
    // every open tab.
    void open_workspace_symbols();
    void draw_workspace_symbols_modal();
    // Call hierarchy (0.120.0): callers and calls of the symbol under the
    // cursor across the open tabs.
    void open_call_hierarchy();
    void draw_call_hierarchy_modal();
    void open_symbol_rename();
    void draw_references_modal();
    void draw_symbol_rename_modal();
    bool update_blocks_attach(std::string& reason);
    void draw_rename_modal();
    void open_hub();
    // Instance explorer: opens the modal and asks the core for the live tree.
    void open_explorer();
    void request_explorer();
    void hub_fetch(const std::string& query, bool trending);
    void hub_run(int index);
    void hub_view(int index);
    void hub_save(int index);
    void hub_export();
    void hub_import();
    void hub_export_lists();
    void hub_import_lists();
    void hub_load_meta();
    void hub_save_meta();
    void hub_toggle_favorite(int index);
    void hub_clear_recent();
    void draw_toasts();
    void draw_theme_panel();
    void draw_encoding_modal();
    void draw_format_modal();
    void open_format_preview();
    void format_current(bool selection_only);
    bool apply_format_on_save(EditorTab* tab);
    void draw_replace_preview_modal();
    void draw_queue_history_modal();
    void draw_shortcuts_modal();
    void draw_tips_modal();
    void open_replace_preview();
    void open_queue_history();
    void save_queue_history_file();
    void record_queue_finish(const std::string& name, const std::string& path, bool ok);
    void retry_queue_entry(const cae::qh::Entry& entry);
    void maybe_autosave();
    void maybe_auto_save();
    void maybe_recovery_snapshots();
    void open_last_recovery_file();
    void clear_recovery_files();
    size_t hub_runs_total() const;

    // Completion popup (Ctrl+Space).
    void draw_complete();
    void complete_open_at_cursor(bool auto_open = false);
    void complete_insert();
    bool complete_open_ = false;
    bool complete_focus_ = false;
    int complete_selected_ = 0;
    char complete_trigger_ = 0;
    size_t complete_prefix_len_ = 0;
    std::string complete_receiver_;
    std::string complete_context_;
    std::string complete_query_;
    std::string complete_document_;
    std::vector<const complete::Item*> complete_items_;

    // Tabs and editor state.
    TextEditor& editor_at(int index);
    EditorTab* active_tab();
    void new_tab();
    void select_tab(int index);
    void close_tab(int index);
    void close_other_tabs(int keep_index);
    void reopen_closed_tab();
    void reopen_closed_file();
    void duplicate_tab();
    void rename_tab(int index, bool from_strip);
    void commit_tab_rename(int index);
    void cancel_tab_rename();
    void refresh_title_uptime();
    void pin_tab(int index, bool pin);
    void sync_active_tab();
    void open_script();
    void save_script(bool save_as);
    void backup_now();
    void mark_error_line(const std::string& error);
    void update_tab_name(EditorTab& tab, const std::wstring& path);

    // Session.
    void poll_targets();
    bool home_only_targets() const;
    void connect_pipe(uint32_t pid, int timeout_ms = 15000, bool quiet = false);
    void retry_pending_core();
    // 0.80.0: the blocking inject runs on a worker; the frame pumps results.
    void pump_inject_worker();
    void finish_inject_worker();
    void draw_settings_modal();
    void draw_degraded_banner();
    void cycle_accent_preset();
    void cycle_theme();
    void toggle_rgb_cycle();
    void reader_loop();
    void stop_reader();
    bool write_frame(std::string frame);
    bool attach_roblox();
    bool attach_sandbox();
    void disconnect();
    void execute();
    void open_release_page();
    void apply_update();
    void finish_update_marker();
    void push(std::string level, std::string text);
    void set_result(std::string text, double ms);
    void queue_error_marker(std::string message);
    void drain_actions();

    // Persistence.
    void load_state();
    void save_state();
    void touch_state();
    void apply_current_theme();

    std::wstring core_path() const;
    std::string core_utf8() const;

    HWND window_ = nullptr;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    // A synchronous pipe handle serializes its I/O, so every client-side read
    // and write is taken under this mutex and reads are only issued when
    // PeekNamedPipe reports bytes waiting.
    std::mutex io_mutex_;
    std::thread reader_;
    std::atomic<bool> reader_stop_{false};
    std::atomic<bool> connected_{false};
    std::atomic<bool> executing_{false};
    mutable std::mutex console_mutex_;
    std::deque<ConsoleLine> console_;
    size_t warn_count_ = 0;
    size_t error_count_ = 0;
    std::mutex session_mutex_;
    Session session_;

    struct Toast {
        std::string text;
        ULONGLONG born = 0;
        ULONGLONG until = 0;
        fx::ToastKind kind = fx::ToastKind::Info;
        // Click-to-copy (0.75.0): 0 until the toast was clicked, then the
        // GetTickCount64 stamp that keeps the "copied" tick alive for a beat.
        ULONGLONG copied_at = 0;
    };

    // The pipe reader runs on its own thread and must never touch widgets or
    // the editor. It queues toasts and error markers here; the UI thread drains
    // them at the top of the frame.
    std::deque<Toast> pending_toasts_;
    std::string pending_error_marker_;
    bool pending_error_set_ = false;

    std::vector<inject::Target> targets_;
    int selected_target_ = 0;
    ULONGLONG last_target_poll_ = 0;
    // When non-zero, the "wait for game" toggle is armed since this tick:
    // poll_targets attaches as soon as a loaded copy appears or expires at 60 s.
    ULONGLONG wait_started_ = 0;
    // Last attach outcome shown in the target card (empty after a good attach).
    std::string attach_status_;
    // Attach/connection state distance toasts: the strip under the header shows
    // where the session is ("waiting for core · 12 s", "core pipe timeout") and a
    // toast marks every real transition so a background attach never is silent.
    std::string session_banner_;
    bool session_banner_error_ = false;
    // --render only: keep the pending core handshake on screen for the capture.
    bool preview_hold_pending_core_ = false;
    // --render only: hold the seeded target list so the 2 s poll never swaps
    // it out between the preflight capture frames.
    bool preview_targets_frozen_ = false;
    std::vector<inject::Target> preview_saved_targets_;
    // --render: never attach to a live game during offscreen frame capture.
    bool render_mode_ = false;
    void set_session_banner(std::string text, bool error = false);
    void clear_session_banner();

    Tabs tabs_;
    std::vector<std::unique_ptr<TextEditor>> editors_;
    // Closed-tab stack for Ctrl+Shift+T: snapshots in close order, newest on
    // the back, capped in ui/tab_reopen.hpp. Session-only, never persisted.
    reopen::ClosedTabStack closed_tabs_;
    // Recently closed files for Ctrl+Alt+O: paths of closed tabs that had
    // one, newest at the front, capped in ui/recent_files.hpp. Session-only,
    // never persisted — the files themselves are re-read on reopen.
    std::vector<recentfiles::RecentClosed> recent_files_;
    int theme_index_ = theme_index_for("carbon", 0);
    // Accent preset from the themes panel (-1 = theme default) and the RGB
    // accent cycling toggle; both are saved in settings.json. Cycling recolours
    // the active theme's accent fields every frame from the clock.
    int accent_preset_ = -1;
    bool rgb_cycle_ = false;
    // The theme actually drawn this frame: the base theme, or the base theme
    // with the current accent hue applied. Every custom-drawn widget reads this
    // one.
    Theme active_theme_;
    float last_rgb_hue_ = -1.0f;
    // Appearance -> reduce motion: freezes the RGB hue and skips entrance motion.
    bool reduce_motion_ = false;
    // Word wrap (Ctrl+Alt+W): the editor's wrap preference, persisted in
    // settings.json as "word_wrap" like the other toggles.
    bool word_wrap_ = false;
    // Minimap: the thin code preview on the right of the editor. Clicking it
    // jumps to that line. Saved in settings.json as "minimap".
    bool minimap_ = true;
    // Signature help: the call signature popup while typing arguments. Saved
    // in settings.json as "signature_help".
    bool signature_help_ = true;
    // Inlay hints: the inferred type after local declarations without a type.
    // Saved in settings.json as "inlay_hints".
    bool inlay_hints_ = true;
    // Indent guides: faint vertical lines in the leading whitespace of indented
    // lines. Saved in settings.json as "indent_guides".
    bool indent_guides_ = true;
    // Occurrence highlight: every use of the symbol under the cursor gets a
    // soft accent wash. Saved in settings.json as "occurrence_highlight".
    bool occurrence_highlight_ = true;
    // Streamer mode: hides the user name and the user profile folder in the
    // output, toasts, activity log and recent files. Saved as "streamer_mode".
    bool streamer_mode_ = false;
    // Windows user name read once at start, used by streamer mode.
    std::string user_name_;
    // Always on top: keep the window above other windows. Saved in
    // settings.json as "always_on_top".
    bool always_on_top_ = false;
    // True while a click that started on the minimap is held down.
    bool minimap_drag_ = false;
    // Focus mode (Ctrl+Alt+F): with the main editor focused, the sidebar tool
    // tiles hide and the banner strips dim so the script is the only thing on
    // screen. Saved in settings.json as "focus_mode".
    bool focus_mode_ = false;
    // Set every frame in draw_editor: the editor child window owns keyboard
    // focus. Drives the focus-mode chrome visibility (ui/focus_mode.hpp).
    bool editor_focused_ = false;
    // Appearance -> window opacity (0.55..1.0), applied with WS_EX_LAYERED.
    float window_opacity_ = 1.0f;
    // Appearance -> overlay opacity (0.50..1.0), the alpha of everything the
    // menu draws (ImGui style.Alpha). Default is the fully opaque menu.
    float overlay_opacity_ = 1.0f;
    int applied_opacity_ = -1;
    void apply_window_opacity();
    float console_height_ = 210.0f;
    // Simple mode hides the sidebar and shows only the editor, run controls,
    // console and status bar. Advanced shows every panel and statistic. The
    // choice is saved in settings.json as "mode".
    bool simple_mode_ = true;
    bool follow_ = true;
    bool filter_print_ = true;
    bool filter_warn_ = true;
    bool filter_error_ = true;
    bool filter_app_ = true;

    std::string last_result_;
    double last_result_ms_ = 0.0;

    UpdateService updates_;
    bool update_started_ = false;
    bool updates_open_ = false;
    // Auto-update scheduling: periodic check while open and a re-check when
    // the window regains focus (throttled in common/update_schedule.hpp).
    int64_t last_update_check_at_ = 0;
    bool update_focus_was_ = false;
    // Mandatory update gate: a newer release auto-downloads, auto-installs and
    // blocks inject/sandbox attach until the app runs the new build.
    std::string auto_update_latest_;
    bool auto_update_applied_ = false;

    // Instance explorer: services and children of the attached game.
    struct InstanceNode {
        int depth = 0;
        std::string cls;
        std::string name;
        std::string path;
        bool service = false;
    };
    bool explorer_open_ = false;
    char explorer_filter_[64] = "";
    int explorer_selected_ = 0;
    std::vector<InstanceNode> explorer_nodes_;
    std::string explorer_status_;
    ULONGLONG explorer_requested_at_ = 0;
    // Problems view (0.112.0): live lint on every open tab plus the warnings
    // and errors of the output log. problems_sig_ changes when a tab text or
    // the log changed, so the rows rebuild only when they really need to.
    bool problems_open_ = false;
    int problems_filter_ = 0;  // 0 all, 1 errors, 2 warnings
    char problems_query_[64] = "";
    size_t problems_sig_ = 0;
    std::vector<fx::ProblemRow> problems_rows_;
    int problems_cursor_ = -1;
    // 0.113.0: the active tab text hash marks the problem cache stale while
    // typing, and live_diag_rows_ holds the active tab findings the editor
    // draws under the code.
    size_t problems_active_hash_ = 0;
    int problems_hash_tab_ = -2;
    std::vector<fx::ProblemRow> live_diag_rows_;

    // Environment modal: list of executor globals the attached core reports
    // from its live global table (Diagnose -> runtime.api / runtime.missing).
    bool env_open_ = false;
    bool env_requested_ = false;
    std::vector<std::string> env_api_;
    std::vector<std::string> env_missing_;
    std::string env_identity_;
    // One-line offsets state from Diagnose -> runtime.offsets (live Roblox build).
    std::string offsets_line_;
    ULONGLONG diag_requested_at_ = 0;
    // Live diagnostics panel: the last diagnostics reply flattened into rows
    // (pid, uptime, mode, version, init state, init_error, pipe), refreshed
    // every 2 s while the panel is open plus a manual refresh button.
    bool diag_open_ = false;
    // Tab diff (0.98.0): the active tab vs the next one, computed once when
    // the panel opens. Rows are capped by linediff::kMaxLinesPerSide.
    bool tab_diff_open_ = false;
    std::vector<linediff::Row> tab_diff_rows_;
    linediff::Summary tab_diff_summary_;
    std::string tab_diff_a_name_, tab_diff_b_name_;
    fx::DiagSnapshot diag_snapshot_;
    ULONGLONG diag_refreshed_at_ = 0;
    // Status-bar uptime clock: session uptime since the workspace process
    // started. Toast-free ambient state, read from a tick captured at start.
    ULONGLONG process_start_tick_ = GetTickCount64();

    // Script hub: RoScripts + ScriptBlox results fetched off the UI thread.
    bool hub_open_ = false;
    bool hub_focus_ = false;
    bool hub_keyless_ = false;
    std::string hub_filter_;
    int hub_source_ = 0;  // 0 any, 1 RoScripts, 2 ScriptBlox
    bool hub_loading_ = false;
    std::atomic<bool> hub_done_{false};
    std::string hub_query_;
    std::string hub_status_;
    std::string hub_notice_;
    int hub_confirm_ = -1;
    int hub_selected_ = -1;
    int hub_row_sel_ = -1;  // keyboard selection over the visible ranked rows
    std::vector<hub::Entry> hub_entries_;
    std::vector<std::string> hub_favorites_;  // "source:id" keys, persisted in hub.json
    std::vector<std::string> hub_recent_;     // most recently run first, capped at 20
    hub::RunCounts hub_runs_;                 // per-listing run counts, persisted in hub.json
    bool hub_meta_loaded_ = false;
    bool hub_favs_only_ = false;
    bool hub_recent_only_ = false;
    bool hub_sort_runs_ = false;  // rows sorted by run count desc instead of the ranking
    int hub_game_index_ = 0;      // 0.76.0 game filter: 0 = All, else 1 + index into hub_games
    std::vector<hub::Entry> hub_pending_;
    std::string hub_pending_status_;
    std::mutex hub_mutex_;
    std::thread hub_worker_;

    // Workspace rename modal.
    // After a successful inject the core can take a few seconds to map and
    // open its pipe. The UI keeps trying in the background for 45 s instead
    // of failing once and leaving RUN dead.
    uint32_t pending_core_pid_ = 0;
    // 0.80.0: background inject state. 0 idle, 1 running, 2 result ready,
    // 3 waiting to retry. Everything the worker touches is captured by value;
    // the error string goes through console_mutex_.
    std::thread inject_worker_;
    std::atomic<int> inject_phase_{0};
    std::atomic<bool> inject_worker_ok_{false};
    uint32_t inject_worker_pid_ = 0;
    int inject_attempts_ = 0;
    unsigned long long inject_next_retry_ = 0;
    std::string inject_worker_error_;
    ULONGLONG pending_core_at_ = 0;
    ULONGLONG pending_core_last_try_ = 0;
    std::string pending_core_error_;
    bool settings_open_ = false;
    bool shortcuts_open_ = false;
    // First-run tips strip: opens on the very first run (no marker file yet),
    // dismissed for good by the button and for the session by the flag.
    bool tips_open_ = false;
    bool tips_dismissed_ = false;
    // Backup reminder strip: a muted one-timer while the active buffer has
    // been dirty for a while with no durable snapshot. Session-dismissed.
    bool backup_remind_dismissed_ = false;
    bool backup_remind_active_ = false;
    // Backup now: the last run's ms tick, 0 until the first one. Only the
    // 60 s gate in ui/backup_now.hpp reads it; never persisted.
    unsigned long long backup_now_last_ms_ = 0;
    // Title-bar uptime: last tick the window title was refreshed (every 30 s).
    ULONGLONG title_uptime_at_ = 0;
    // Close safeguard: the confirm strip behind the window X while any buffer
    // is dirty. Confirming starts a five-minute grace window (session-only,
    // never persisted); within it a second close just closes.
    bool close_confirm_active_ = false;
    unsigned long long close_confirm_seen_ms_ = 0;
    char script_filter_[64] = "";
    std::wstring pending_delete_path_;
    // Tab rename in place (0.74.0): the strip (or sidebar) label swapped for
    // an inline edit. Session-only state, never persisted.
    bool tab_rename_active_ = false;
    int tab_rename_index_ = -1;
    bool tab_rename_strip_ = false;  // which surface owns the edit box
    bool tab_rename_focus_ = false;  // one-shot keyboard focus on open
    std::string tab_rename_buffer_;
    bool rename_open_ = false;
    bool rename_focus_ = false;
    std::wstring rename_path_;
    std::string rename_buffer_;
    std::string rename_status_;
    bool theme_popup_open_ = false;
    // Themes panel: a floating sheet under the topbar's themes button with the
    // skin list, accent presets, RGB cycling and reduce motion.
    bool theme_panel_open_ = false;
    float theme_panel_anim_ = 0.0f;
    // Degraded-core banner: shown while the attached core reports a non-empty
    // init error in its diagnostics. Session-only state, never persisted.
    fx::DegradedBanner degraded_banner_;
    ULONGLONG degraded_banner_born_ = 0;
    // Settings modal search: empty shows every row, otherwise palette scoring
    // filters rows by label and keywords.
    char settings_search_[64] = "";
    std::string last_update_error_;
    bool quit_ = false;
    std::string status_;

    bool state_load_attempted_ = false;
    bool state_save_pending_ = false;
    ULONGLONG state_change_at_ = 0;

    // Session streak (0.76.0): the UTC epoch days with at least one recorded
    // session, sorted, persisted in settings.json as "session_days". The
    // streak badge reads it in the title bar and on the diagnostics page.
    std::vector<long long> session_days_;
    void record_session_day();

    // Settings and tabs live under this folder: Caesium\ or Caesium\profiles\<slug>
    // when the window started with --profile <name>.
    std::wstring data_root_;
    std::wstring profile_name_;

    std::vector<Toast> toasts_;

    // Word-count popover (0.77.0): open state plus the last-drawn anchor of
    // the status bar segment (absolute pixels; recomputed every frame).
    bool wc_popover_open_ = false;
    float wc_popover_x_ = 0.0f;
    float wc_popover_w_ = 0.0f;

    // Find bar, replace and go to line.
    void draw_find_bar();
    void find_next(bool backwards);
    void replace_one();
    void replace_all_matches();
    void draw_goto();
    void open_goto();
    // Search across every open tab (Ctrl+Shift+F) and replace across every
    // open tab (Ctrl+Shift+H, 0.117.0).
    void draw_tab_search();
    void open_tab_search();
    void open_tab_replace();
    void open_workspace_search();
    void open_workspace_replace();
    void open_tab_replace_preview();
    void apply_tab_replace();
    void draw_tab_replace_preview_modal();
    void refresh_tab_search();
    void jump_to_tab_match(int match_index);
    void load_workspace_search_files();
    std::vector<cae::search::Source> tab_search_sources();
    void duplicate_current_line();
    void toggle_comment_current();
    void goto_matching_bracket();
    // Line bookmarks (Ctrl+F2 toggle, F2 / Shift+F2 step, palette jump) and the
    // function outline (Ctrl+Shift+O opens the palette on the fn rows).
    void toggle_bookmark();
    void bookmark_step(int direction);
    void clear_bookmarks();
    void open_outline();
    void jump_to_line_in_tab(int tab_index, int line);
    void apply_bookmark_markers(int tab_index);
    void sort_lines_current(bool descending);
    void sort_lines_by_length_current();
    void dedupe_lines_current();
    void trim_whitespace_current();
    void move_lines_current(int direction);
    void indent_current(bool outdent);
    void line_endings_current(bool crlf);
    void final_newline_current(bool present);
    // Byte range of the editor selection, or the cursor position when nothing
    // is selected; the cursor is returned as the end of the range.
    void selection_range(TextEditor& editor, const std::string& text, size_t& start, size_t& end);
    bool find_open_ = false;
    bool find_focus_ = false;
    bool replace_focus_ = false;
    bool find_match_case_ = false;
    std::string find_buffer_;
    std::string replace_buffer_;
    std::string find_status_;
    bool replace_preview_open_ = false;
    cae::replace::Preview replace_preview_;
    std::string replace_preview_query_;
    bool goto_open_ = false;
    bool goto_focus_ = false;
    std::string goto_query_;
    std::string goto_status_;

    bool tab_search_open_ = false;
    bool tab_search_focus_ = false;
    bool tab_search_match_case_ = false;
    // 0.121.0: false searches the open tabs, true searches the .lua and .luau
    // files in the workspace folder on disk.
    bool tab_search_workspace_ = false;
    std::string tab_search_query_;
    std::string tab_search_status_;
    cae::search::Result tab_search_result_;
    std::vector<std::string> tab_search_names_;
    std::vector<std::string> tab_search_paths_;
    std::vector<cae::wsearch::FileText> tab_search_files_;
    bool tab_search_files_loaded_ = false;
    int tab_search_selected_ = 0;
    std::string tab_search_replace_;
    bool tab_search_replace_focus_ = false;
    bool tab_replace_preview_open_ = false;
    cae::search::ReplacePreview tab_replace_preview_;
    std::string tab_replace_query_;
    // 0.122.0: match whole word in the find bar and the Find modal.
    bool find_whole_word_ = false;
    bool tab_search_whole_word_ = false;
    // 0.123.0: regular expression search in the find bar and the Find modal.
    bool find_regex_ = false;
    bool tab_search_regex_ = false;

    // 0.122.0: go to type definition modal for a Roblox class or enum.
    struct TypeDefRow {
        std::string kind;
        std::string name;
        std::string detail;
    };
    bool type_defs_open_ = false;
    std::string type_defs_title_;
    std::string type_defs_subtitle_;
    std::string type_defs_filter_;
    bool type_defs_focus_ = false;
    std::vector<TypeDefRow> type_defs_rows_;

    // 0.122.0: require links modal and the editor underline cache.
    bool require_links_open_ = false;
    std::string require_links_subtitle_;
    std::vector<cae::reqlinks::Link> require_links_rows_;
    std::string require_links_file_;
    size_t require_links_hash_ = 0;
    std::string require_links_cache_file_;
    std::vector<cae::reqlinks::Link> require_links_cache_;

    // 0.128.0: repo agent modal, sidebar one-line status and last cycle.
    bool agent_open_ = false;
    bool agent_has_repo_ = false;
    std::string agent_line_;
    cae::agent::StatusSummary agent_status_;
    cae::agent::Observation agent_observation_;
    std::vector<cae::agent::Candidate> agent_candidates_;
    bool agent_has_chosen_ = false;
    cae::agent::Candidate agent_chosen_;
    cae::agent::ActionResult agent_result_;
    std::string agent_result_note_;
    bool agent_dry_run_ = false;

    // 0.123.0: TODO, FIXME, HACK, NOTE, BUG and XXX comments modal.
    bool todos_open_ = false;
    bool todos_workspace_ = false;
    bool todos_focus_ = false;
    std::string todos_query_;
    std::string todos_status_;
    std::vector<cae::todos::Item> todos_all_;
    std::vector<cae::todos::Item> todos_rows_;
    int todos_selected_ = 0;

    // Quick open palette (Ctrl+P).
    void draw_palette();
    void palette_open();
    void palette_refresh();
    void palette_activate(int match_index);
    struct PaletteEntry {
        std::string label;
        std::string detail;
        std::wstring path;
        std::string command;
    };
    void palette_activate_more(const PaletteEntry& chosen);
    std::vector<PaletteEntry> palette_entries_;
    std::vector<int> palette_matches_;
    bool palette_is_open_ = false;
    bool palette_focus_ = false;
    int palette_selected_ = 0;
    std::string palette_query_;
    ULONGLONG palette_refreshed_at_ = 0;

    // Command palette (Ctrl+K): every command and action in one centered
    // overlay — switch theme, toggle rgb, open each tab, check for updates,
    // save settings. Filtering, scoring and selection wrapping live in
    // ui/command_palette.hpp so test-ui drives them without a window.
    void draw_command_palette();
    void command_open();
    void command_refresh();
    void command_activate(int match_index);
    std::vector<fx::CommandEntry> command_entries_;
    std::vector<int> command_matches_;
    bool command_open_ = false;
    bool command_focus_ = false;
    int command_selected_ = 0;
    std::string command_query_;
    // Command palette recents (0.75.0): the last 5 executed commands, newest
    // first, persisted in settings.json and re-prepended on every refresh so
    // the Ctrl+K list opens with a "recent" section on top. The row count is
    // the slice of the shown list the section header covers.
    std::vector<fx::RecentCommand> palette_recents_;
    int command_recent_count_ = 0;
    void command_record_recent(const fx::CommandEntry& entry);

    // Files dropped on the window, queued from the window procedure.
    std::vector<std::wstring> pending_drops_;
    void open_path(const std::wstring& file);

    // Recent files (Ctrl+P > recent) and tab cycling (Ctrl+Tab / Ctrl+Shift+Tab).
    void remember_recent(const std::string& path);
    void cycle_tab(int step);
    void save_console_output();
    std::vector<std::string> recent_;

    // Last visited tab: persisted as settings.json "last_tab", restored
    // clamped on launch (ui/command_palette.hpp clamp_last_tab) and shown as a
    // toast-free "last tab: X" hint in the status bar.
    int last_tab_ = -1;
    std::string last_tab_hint_;

    // Editor font zoom, autoexec folder, settings export/import and the
    // workspace scripts list in the sidebar.
    void zoom_font(int delta);
    void zoom_font_ladder(int direction);
    void reset_font();
    // Zoom badge (0.78.0): restart the two-second hold after a zoom change.
    void zoom_badge_touch();
    void toggle_focus_mode();
    void toggle_word_wrap();
    void toggle_minimap();
    void toggle_signature_help();
    void toggle_inlay_hints();
    void toggle_indent_guides();
    void toggle_occurrence_highlight();
    void toggle_streamer_mode();
    // Text and paths as shown on screen: masked when streamer mode is on.
    std::string shown_text(const std::string& text) const;
    std::string shown_path(const std::string& path) const;
    void toggle_always_on_top();
    void apply_always_on_top();
    void refresh_workspace_scripts();
    void run_autoexec();
    void open_presets();
    void draw_presets_modal();
    void export_settings();
    void import_settings();
    void copy_settings_clipboard();
    void paste_settings_clipboard();
    void copy_session_summary();
    void copy_diagnostics_clipboard();
    void dismiss_first_run_tips();
    void save_presets_file();
    void save_current_preset(const std::string& name);
    void apply_preset(const cae::presets::Preset& preset);
    void delete_preset(const std::string& name);
    void export_presets();
    void import_presets();
    void queue_workspace_scripts();
    void enqueue_script(const autoexec::ScriptEntry& script);
    void queue_start_next();
    void queue_finish_notice();
    void queue_clear();
    void open_history();
    void draw_history_modal();
    void caseops_current(caseops::Mode mode);
    void open_stats();
    void draw_stats_modal();
    void fix_deprecated_current();
    void open_colors();
    void draw_colors_modal();
    void save_history_file();
    void record_transform(const std::string& op, const std::string& label,
                          const std::string& param, size_t bytes_before, double ms);
    bool repeat_transform(const cae::txn::Entry& entry);
    void clear_history();
    void apply_typing_helpers(TextEditor& editor, const std::string& before_text, size_t before_offset);
    void toast(std::string text, fx::ToastKind kind = fx::ToastKind::Info,
               ULONGLONG ms = fx::kToastDefaultTtlMs);
    // One user-relevant event into the activity log ring (last ~200, session
    // only): toasts, warn/error console lines, update checks.
    void log_action(std::string kind, const std::string& text);
    fx::ActionLog action_log_;
    fx::ToastHistory toast_history_;  // last faded toasts, shown in the log viewer
    // Activity log viewer: newest-first rows, palette-scored filter, kind
    // chips, copy-to-clipboard, clear. Session-only state, never persisted.
    bool log_open_ = false;
    char log_filter_[64] = "";
    fx::LogKindChips log_chips_{};  // info / warn / error visibility toggles
    int font_size_ = settings_io::kDefaultFontSize;
    // Zoom badge (0.78.0): the tick of the last zoom change, 0 when the size
    // sits at 100 % (the chip never draws at the default).
    ULONGLONG zoom_badge_born_ = 0;
    // Unsaved-changes dot (0.78.0): the tab name borrowed for the overflow
    // case in the -tabdot capture, restored once the capture is taken.
    std::string tab_dot_saved_name_;
    bool autoexec_enabled_ = false;
    // Attach on its own as soon as a loaded place is detected (on by default).
    bool auto_attach_enabled_ = true;
    ULONGLONG last_auto_attach_tick_ = 0;
    uint32_t last_auto_attach_pid_ = 0;
    // Pid the user detached from by hand: auto-attach leaves it alone until
    // the game closes, returns home or a new place loads.
    uint32_t manual_detach_pid_ = 0;
    std::vector<autoexec::ScriptEntry> workspace_scripts_;
    ULONGLONG last_scripts_scan_ = 0;

    // Workspace presets: named snapshots of settings and saved tab paths.
    std::vector<cae::presets::Preset> presets_;
    bool presets_open_ = false;
    bool presets_focus_ = false;
    std::string preset_name_;
    std::string preset_status_;

    // Completed editor conversions: size before/after, duration and repeat.
    std::vector<cae::txn::Entry> history_;
    bool history_open_ = false;
    std::string history_status_ = "";

    // Document statistics: lines, words, chars, bytes and longest line.
    bool stats_open_ = false;
    docstats::Stats stats_;
    std::string stats_status_;

    // Color3 literals of the active tab: swatches, hex and line numbers.
    bool colors_open_ = false;
    std::vector<colors::Hit> colors_hits_;
    std::string colors_status_;

    // Symbol references and rename (0.114.0).
    bool references_open_ = false;
    std::vector<symbols::Reference> references_rows_;
    std::string references_status_;
    bool symbol_rename_open_ = false;
    bool symbol_rename_focus_ = false;
    std::string symbol_rename_buffer_;
    std::string symbol_rename_status_;
    symbols::Declaration symbol_rename_target_;
    int symbol_rename_tab_ = -1;

    // Workspace symbols (0.120.0): every symbol of every open tab, the rows
    // after the query filter, and the search box state.
    bool workspace_symbols_open_ = false;
    std::vector<wsym::Symbol> workspace_symbols_all_;
    std::vector<wsym::Symbol> workspace_symbols_rows_;
    char workspace_symbols_query_[128] = {};
    bool workspace_symbols_focus_ = true;
    int workspace_symbols_cursor_ = -1;
    std::string workspace_symbols_status_;

    // Call hierarchy (0.120.0): callers and calls of the symbol under the
    // cursor.
    bool call_hierarchy_open_ = false;
    callhier::Result call_hierarchy_;
    std::string call_hierarchy_status_;

    // Block headers above the cursor, drawn as a clickable bar over the editor.
    std::vector<breadcrumb::Crumb> breadcrumbs_;

    // Encoding and BOM inspection/conversion (UTF-8 BOM, UTF-16 decode).
    bool encoding_open_ = false;
    encoding::Info encoding_info_;
    std::string encoding_status_;
    void open_encoding();
    void encoding_current(encoding::Action action);

    // Autosave: saves a changed file that has a path after 1.5 s without edits.
    bool autosave_enabled_ = false;
    ULONGLONG last_autosave_try_ = 0;
    std::string autosave_snapshot_;

    // Idle auto-save (0.90.0): the persisted "auto_save" switch (default on)
    // backs a second autosave path on the backup-reminder frame — the active
    // tab with a path saves itself once the edit is old enough and the user
    // idle. The tick of the last fire keeps it from re-firing in a burst.
    bool auto_save_enabled_ = true;
    unsigned long long last_autosave_tick_ = 0;

    // Crash recovery snapshots (0.92.0): one shared tick gates the per-frame
    // snapshot pass — when it opens, every dirty tab with content gets its
    // recovery-*.lua file written in the same frame, so the burst costs one
    // pass per interval instead of one per tab.
    unsigned long long recovery_snap_tick_ = 0;

    // Workspace run queue: pending/running/done scripts with progress.
    cae::runqueue::Queue run_queue_;
    std::atomic<bool> queue_advance_pending_{false};
    std::atomic<bool> last_exec_ok_{true};
    std::vector<cae::qh::Entry> queue_history_;
    bool queue_history_open_ = false;
    std::string queue_history_status_;
    double queue_job_started_ms_ = 0.0;

    // Luau formatter: preview modal, indent width and format-on-save toggle.
    bool format_preview_open_ = false;
    bool format_preview_selection_ = false;
    int format_indent_width_ = 4;
    cae::luau_format::Preview format_preview_;
    std::string format_preview_status_;
    bool format_on_save_ = false;
};

} // namespace cae::ui
