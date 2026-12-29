// Quick open palette, command palette and workspace presets.

#include "ui/app.hpp"
#include "ui/app_util.hpp"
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
    palette_entries_.push_back({"replace in all tabs", "Ctrl+Shift+H", {}, "replace_tabs"});
    palette_entries_.push_back({"find in workspace files", "every .lua and .luau file in the workspace folder", {}, "find_workspace"});
    palette_entries_.push_back({"replace in workspace files", "preview and replace across workspace files", {}, "replace_workspace"});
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
    palette_entries_.push_back({"go to declaration", "F12 · Ctrl+Click · local, function or parameter", {}, "goto_declaration"});
    palette_entries_.push_back({"go to type definition", "Alt+F12 · type alias, class or builtin type of the symbol", {}, "goto_type_definition"});
    palette_entries_.push_back({"require links...", "every require(\"...\") in this tab and its target file", {}, "require_links"});
    palette_entries_.push_back({"find references", "Shift+F12 · every use of the symbol under the cursor", {}, "find_references"});
    palette_entries_.push_back({"workspace symbols...", "Ctrl+Shift+P · functions, locals and for names in every open tab", {}, "workspace_symbols"});
    palette_entries_.push_back({"call hierarchy", "Shift+Alt+H · callers and calls of the symbol under the cursor", {}, "call_hierarchy"});
    palette_entries_.push_back({"rename symbol...", "Ctrl+F12 · renames every use in this tab", {}, "rename_symbol"});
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
    palette_entries_.push_back({"fix deprecated calls",
                                "wait/spawn/delay → task.wait/task.spawn/task.delay", {},
                                "fix_deprecated"});
    palette_entries_.push_back({"colors in file...", "Color3 swatches with hex and line", {}, "colors"});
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
    palette_entries_.push_back({"instance explorer...", "live tree of the game from the core", {}, "open_explorer"});
    palette_entries_.push_back({"problems...", "warnings in open tabs and errors from the output", {}, "open_problems"});
    palette_entries_.push_back({"repo agent...", "observe, decide, act, learn · checks, hit rate and memory", {}, "open_agent"});
    palette_entries_.push_back({"run repo agent cycle", "fix one failing repo check and learn from the outcome", {}, "run_agent"});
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
    palette_entries_.push_back({"toggle minimap " + std::string(minimap_ ? "on" : "off"),
                                "Ctrl+Alt+M · code preview on the right", {}, "toggle_minimap"});
    palette_entries_.push_back({"toggle signature help " + std::string(signature_help_ ? "on" : "off"),
                                "call signature popup while typing arguments", {}, "toggle_signature_help"});
    palette_entries_.push_back({"toggle inlay hints " + std::string(inlay_hints_ ? "on" : "off"),
                                "inferred type after local declarations", {}, "toggle_inlay_hints"});
    palette_entries_.push_back({"toggle indent guides " + std::string(indent_guides_ ? "on" : "off"),
                                "faint lines in the leading whitespace", {}, "toggle_indent_guides"});
    palette_entries_.push_back({"toggle occurrence highlight " + std::string(occurrence_highlight_ ? "on" : "off"),
                                "highlight every use of the symbol under the cursor", {}, "toggle_occurrence_highlight"});
    palette_entries_.push_back({"todos...", "TODO, FIXME, HACK, NOTE, BUG and XXX comments", {}, "todos"});
    palette_entries_.push_back({"toggle streamer mode " + std::string(streamer_mode_ ? "on" : "off"),
                                "hide your user name and file paths in the window", {}, "toggle_streamer_mode"});
    palette_entries_.push_back({"toggle always on top " + std::string(always_on_top_ ? "on" : "off"),
                                "keep the window above other windows", {}, "toggle_always_on_top"});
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
        palette_entries_.push_back({cae::recent::label(path), "recent · " + shown_path(path), wide(path), "recent"});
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
    } else if (chosen.command == "replace_tabs") {
        open_tab_replace();
    } else if (chosen.command == "find_workspace") {
        open_workspace_search();
    } else if (chosen.command == "replace_workspace") {
        open_workspace_replace();
    } else if (chosen.command == "replace") {
        find_open_ = true;
        replace_focus_ = true;
        find_focus_ = false;
        find_status_.clear();
    } else if (chosen.command == "goto") {
        open_goto();
    } else if (chosen.command == "goto_declaration") {
        goto_declaration();
    } else if (chosen.command == "goto_type_definition") {
        goto_type_definition();
    } else if (chosen.command == "require_links") {
        open_require_links();
    } else if (chosen.command == "find_references") {
        find_references();
    } else if (chosen.command == "workspace_symbols") {
        open_workspace_symbols();
    } else if (chosen.command == "call_hierarchy") {
        open_call_hierarchy();
    } else if (chosen.command == "rename_symbol") {
        open_symbol_rename();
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
    } else {
        palette_activate_more(chosen);
    }
}

void App::palette_activate_more(const PaletteEntry& chosen) {
    if (chosen.command == "clear_console") {
        std::lock_guard lock(console_mutex_);
        console_.clear();
    } else if (chosen.command == "copy_output") {
        std::vector<std::pair<std::string, std::string>> lines;
        {
            std::lock_guard lock(console_mutex_);
            for (const auto& line : console_) lines.emplace_back(line.level, shown_text(line.text));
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
    } else if (chosen.command == "open_explorer") {
        open_explorer();
    } else if (chosen.command == "open_problems") {
        open_problems();
    } else if (chosen.command == "open_agent") {
        open_agent();
    } else if (chosen.command == "run_agent") {
        run_agent_cycle(false);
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
    } else if (chosen.command == "toggle_minimap") {
        toggle_minimap();
    } else if (chosen.command == "toggle_signature_help") {
        toggle_signature_help();
    } else if (chosen.command == "toggle_inlay_hints") {
        toggle_inlay_hints();
    } else if (chosen.command == "toggle_indent_guides") {
        toggle_indent_guides();
    } else if (chosen.command == "toggle_occurrence_highlight") {
        toggle_occurrence_highlight();
    } else if (chosen.command == "todos") {
        open_todos();
    } else if (chosen.command == "toggle_streamer_mode") {
        toggle_streamer_mode();
    } else if (chosen.command == "toggle_always_on_top") {
        toggle_always_on_top();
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
    } else if (chosen.command == "fix_deprecated") {
        fix_deprecated_current();
    } else if (chosen.command == "colors") {
        open_colors();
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
                                    current ? "current theme" : "theme",
                                    "theme:" + skin.id});
    }
    command_entries_.push_back({"cycle accent preset", "Ctrl+T", "cycle_accent"});
    command_entries_.push_back({"cycle theme", "Ctrl+Alt+T", "cycle_theme"});
    command_entries_.push_back({"toggle rgb cycling", "Ctrl+Shift+R", "toggle_rgb"});
    command_entries_.push_back({"toggle focus mode", "Ctrl+Alt+F", "toggle_focus"});
    command_entries_.push_back({"duplicate tab", "Ctrl+Shift+D", "duplicate_tab"});
    command_entries_.push_back({"toggle word wrap", "Ctrl+Alt+W", "toggle_word_wrap"});
    command_entries_.push_back({"toggle minimap", "Ctrl+Alt+M", "toggle_minimap"});
    command_entries_.push_back({"toggle signature help", "call signature while typing arguments", "toggle_signature_help"});
    command_entries_.push_back({"toggle inlay hints", "inferred type after local declarations", "toggle_inlay_hints"});
    command_entries_.push_back({"toggle indent guides", "faint lines in the leading whitespace", "toggle_indent_guides"});
    command_entries_.push_back({"toggle occurrence highlight", "highlight every use of the symbol under the cursor", "toggle_occurrence_highlight"});
    command_entries_.push_back({"todos...", "TODO, FIXME, HACK, NOTE, BUG and XXX comments", "todos"});
    command_entries_.push_back({"toggle streamer mode", "hide your user name and file paths in the window", "toggle_streamer_mode"});
    command_entries_.push_back({"toggle always on top", "keep the window above other windows", "toggle_always_on_top"});
    command_entries_.push_back(
        {"open themes panel...", "themes, accent presets and rgb", "open_theme_panel"});
    command_entries_.push_back({"find in all tabs", "Ctrl+Shift+F", "find_tabs"});
    command_entries_.push_back({"replace in all tabs", "Ctrl+Shift+H", "replace_tabs"});
    command_entries_.push_back({"find in workspace files", "every .lua and .luau file in the workspace folder", "find_workspace"});
    command_entries_.push_back({"replace in workspace files", "preview and replace across workspace files", "replace_workspace"});
    command_entries_.push_back({"go to line", "Ctrl+G", "goto"});
    command_entries_.push_back({"go to declaration", "F12 · Ctrl+Click", "goto_declaration"});
    command_entries_.push_back({"go to type definition", "Alt+F12", "goto_type_definition"});
    command_entries_.push_back({"require links", "every require in this tab and its target file", "require_links"});
    command_entries_.push_back({"find references", "Shift+F12", "find_references"});
    command_entries_.push_back({"workspace symbols", "Ctrl+Shift+P", "workspace_symbols"});
    command_entries_.push_back({"call hierarchy", "Shift+Alt+H", "call_hierarchy"});
    command_entries_.push_back({"rename symbol...", "Ctrl+F12", "rename_symbol"});
    command_entries_.push_back(
        {"fix deprecated calls", "wait/spawn/delay → task.wait/task.spawn/task.delay", "fix_deprecated"});
    command_entries_.push_back({"colors in file...", "Color3 swatches with hex and line", "colors"});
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
        {"open instance explorer...", "live tree of the game from the core", "open_explorer"});
    command_entries_.push_back(
        {"open problems...", "warnings in open tabs and errors from the output", "open_problems"});
    command_entries_.push_back(
        {"repo agent...", "observe, decide, act, learn · checks, hit rate and memory", "open_agent"});
    command_entries_.push_back(
        {"run repo agent cycle", "fix one failing repo check and learn from the outcome", "run_agent"});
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
    } else if (chosen.command == "toggle_minimap") {
        toggle_minimap();
    } else if (chosen.command == "toggle_signature_help") {
        toggle_signature_help();
    } else if (chosen.command == "toggle_inlay_hints") {
        toggle_inlay_hints();
    } else if (chosen.command == "toggle_indent_guides") {
        toggle_indent_guides();
    } else if (chosen.command == "toggle_occurrence_highlight") {
        toggle_occurrence_highlight();
    } else if (chosen.command == "todos") {
        open_todos();
    } else if (chosen.command == "toggle_streamer_mode") {
        toggle_streamer_mode();
    } else if (chosen.command == "toggle_always_on_top") {
        toggle_always_on_top();
    } else if (chosen.command == "open_theme_panel") {
        theme_panel_open_ = true;
    } else if (chosen.command == "goto") {
        open_goto();
    } else if (chosen.command == "find_tabs") {
        open_tab_search();
    } else if (chosen.command == "replace_tabs") {
        open_tab_replace();
    } else if (chosen.command == "find_workspace") {
        open_workspace_search();
    } else if (chosen.command == "replace_workspace") {
        open_workspace_replace();
    } else if (chosen.command == "goto_declaration") {
        goto_declaration();
    } else if (chosen.command == "goto_type_definition") {
        goto_type_definition();
    } else if (chosen.command == "require_links") {
        open_require_links();
    } else if (chosen.command == "find_references") {
        find_references();
    } else if (chosen.command == "workspace_symbols") {
        open_workspace_symbols();
    } else if (chosen.command == "call_hierarchy") {
        open_call_hierarchy();
    } else if (chosen.command == "rename_symbol") {
        open_symbol_rename();
    } else if (chosen.command == "fix_deprecated") {
        fix_deprecated_current();
    } else if (chosen.command == "colors") {
        open_colors();
    } else if (chosen.command.rfind("tab:", 0) == 0) {
        select_tab(std::atoi(chosen.command.c_str() + 4));
    } else if (chosen.command == "open_updates") {
        updates_open_ = true;
    } else if (chosen.command == "open_diag") {
        diag_open_ = true;
    } else if (chosen.command == "open_explorer") {
        open_explorer();
    } else if (chosen.command == "open_problems") {
        open_problems();
    } else if (chosen.command == "open_agent") {
        open_agent();
    } else if (chosen.command == "run_agent") {
        run_agent_cycle(false);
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
        draw->AddRectFilledMultiColor(ImVec2(org.x + 14.0f, org.y + 1.0f),
                                      ImVec2(org.x + ww - 14.0f, org.y + 3.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.55f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.55f));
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
            const std::string empty_line = "no commands match \"" + command_query_ + "\" · try \"theme\" or \"run\"";
            draw->AddText(ImVec2(org.x + 22.0f, org.y + y + 6.0f), theme.color(ThemeField::TextFaint),
                          empty_line.c_str());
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
                draw->AddRect(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::Accent), 0.35f), 8.0f, 0, 1.0f);
                draw->AddRectFilled(ImVec2(pos.x - 1.0f, pos.y + 4.0f),
                                    ImVec2(pos.x + 6.0f, pos.y + row_h - 4.0f),
                                    with_alpha(theme.color(ThemeField::Accent), 0.18f), 3.5f);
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
        draw->AddRectFilledMultiColor(ImVec2(org.x + 14.0f, org.y + 1.0f),
                                      ImVec2(org.x + ww - 14.0f, org.y + 3.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.55f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.0f),
                                      with_alpha(theme.color(ThemeField::Accent), 0.55f));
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
            const std::string empty_line = "no matches for \"" + palette_query_ + "\" · try a file name or \"theme\"";
            draw->AddText(ImVec2(org.x + 22.0f, org.y + y + 6.0f), theme.color(ThemeField::TextFaint),
                          empty_line.c_str());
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
                draw->AddRect(pos, ImVec2(pos.x + ww - 16.0f, pos.y + row_h),
                              with_alpha(theme.color(ThemeField::Accent), 0.35f), 8.0f, 0, 1.0f);
                draw->AddRectFilled(ImVec2(pos.x - 1.0f, pos.y + 4.0f),
                                    ImVec2(pos.x + 6.0f, pos.y + row_h - 4.0f),
                                    with_alpha(theme.color(ThemeField::Accent), 0.18f), 3.5f);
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
    tab_replace_preview_open_ = false;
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

} // namespace cae::ui
