// Script hub: fetch, view, save, run, favorites, lists and the hub modal.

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

// Crash recovery (0.92.0): nothing to sum when no script has ever run.
size_t App::hub_runs_total() const {
    size_t total = 0;
    for (const auto& entry : hub_runs_) {
        if (entry.second > 0) total += static_cast<size_t>(entry.second);
    }
    return total;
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

void App::open_hub() {
    hub_load_meta();
    hub_open_ = true;
    hub_focus_ = true;
    if (hub_entries_.empty() && !hub_loading_) hub_fetch(std::string(), true);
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
    // Pair of exchange buttons: flush right on wide modals, wrapped in the
    // flow on narrow ones. Keeps the filter chips on the left and the file
    // actions on the right, so the two groups never read as one list.
    auto exchange = [&](const char* id_a, const char* label_a, const char* tip_a, void (App::*action_a)(),
                        const char* id_b, const char* label_b, const char* tip_b, void (App::*action_b)()) {
        const float bw = 104.0f;
        if (!narrow) {
            ImGui::SameLine(avail - (bw * 2.0f + 6.0f));
            if (ui_button(theme, id_a, label_a, bw, 28.0f, 2, false, reduce_motion_)) (this->*action_a)();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip_a);
            ImGui::SameLine(0.0f, 6.0f);
            if (ui_button(theme, id_b, label_b, bw, 28.0f, 2, false, reduce_motion_)) (this->*action_b)();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip_b);
            row_x = avail;
        } else {
            flow(bw);
            if (ui_button(theme, id_a, label_a, bw, 28.0f, 2, false, reduce_motion_)) (this->*action_a)();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip_a);
            flow(bw);
            if (ui_button(theme, id_b, label_b, bw, 28.0f, 2, false, reduce_motion_)) (this->*action_b)();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip_b);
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
        draw_focus_ring(theme, ImGui::IsItemActive());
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
        draw_focus_ring(theme, ImGui::IsItemActive());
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
        exchange("##hub-export", "export results", "write the saved search results to workspace/hub-saved.json",
                 &App::hub_export, "##hub-import", "import results",
                 "load saved search results from workspace/hub-saved.json", &App::hub_import);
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
        exchange("##hub-export-lists", "export stars",
                 "write stars, history and run counters to workspace/caesium-hub-lists.json",
                 &App::hub_export_lists, "##hub-import-lists", "import stars",
                 "merge stars and counters (max) from workspace/caesium-hub-lists.json",
                 &App::hub_import_lists);
        ImGui::Dummy(ImVec2(avail, 2.0f));
    } else {
        ImGui::SetNextItemWidth(avail);
        if (ImGui::InputTextWithHint("##hub-query", "search scripts (e.g. blox fruits)", &hub_query_,
                                     ImGuiInputTextFlags_EnterReturnsTrue)) {
            hub_fetch(hub_query_, hub_query_.empty());
        }
        draw_focus_ring(theme, ImGui::IsItemActive());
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
        draw_focus_ring(theme, ImGui::IsItemActive());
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
        exchange("##hub-export", "export results", "write the saved search results to workspace/hub-saved.json",
                 &App::hub_export, "##hub-import", "import results",
                 "load saved search results from workspace/hub-saved.json", &App::hub_import);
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
        exchange("##hub-export-lists", "export stars",
                 "write stars, history and run counters to workspace/caesium-hub-lists.json",
                 &App::hub_export_lists, "##hub-import-lists", "import stars",
                 "merge stars and counters (max) from workspace/caesium-hub-lists.json",
                 &App::hub_import_lists);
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

} // namespace cae::ui
