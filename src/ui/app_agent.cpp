// Repo agent panel (0.128.0, learning rows 0.129.0, cycles and learned rate
// 0.130.0, anchor and release checks 0.131.0, doc paths and slowest check
// 0.132.0): the modal behind the sidebar row, the palette entry and the Ctrl+K
// command. It shows the real observation checks, the learned per-kind stats
// with the blended learned rate, confidence and streak, the per-context rates,
// blocked actions with their retry time, the last outcome and the last saved
// observation with its slowest check, and can run one real cycle or a dry run.

#include "ui/app.hpp"
#include "ui/agent_panel.hpp"
#include "ui/app_util.hpp"
#include "ui/fonts.hpp"

#include "common/paths.hpp"

#include <TextEditor.h>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

namespace cae::ui {

cae::agent::ActionOptions App::agent_options() const {
    cae::agent::ActionOptions options;
    std::string exe_dir;
    const std::wstring exe = current_executable();
    if (!exe.empty()) {
        std::error_code ec;
        const std::filesystem::path exe_path(exe);
        exe_dir = utf8(exe_path.parent_path().wstring());
    }
    options.repo_root = cae::agent::find_repo_root(exe_dir, ".");
    return options;
}

void App::refresh_agent_status() {
    const cae::agent::ActionOptions options = agent_options();
    agent_has_repo_ = !options.repo_root.empty();
    agent_status_ = cae::agent::status(options);
    agent_line_ = agent_has_repo_ ? agent_status_.report_line : "agent: no repo checkout";
}

void App::refresh_agent() {
    const cae::agent::ActionOptions options = agent_options();
    agent_has_repo_ = !options.repo_root.empty();
    agent_observation_ = cae::agent::observe(options);
    agent_status_ = cae::agent::status(options);
    agent_line_ = agent_has_repo_ ? agent_status_.report_line : "agent: no repo checkout";
    agent_candidates_.clear();
    agent_has_chosen_ = false;
    agent_chosen_ = {};
    agent_result_ = {};
    agent_result_note_.clear();
    agent_dry_run_ = false;
}

void App::open_agent() {
    sync_active_tab();
    agent_open_ = true;
    problems_open_ = false;
    explorer_open_ = false;
    diag_open_ = false;
    env_open_ = false;
    hub_open_ = false;
    log_open_ = false;
    settings_open_ = false;
    shortcuts_open_ = false;
    palette_is_open_ = false;
    command_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    goto_open_ = false;
    tab_search_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    format_preview_open_ = false;
    replace_preview_open_ = false;
    symbol_rename_open_ = false;
    references_open_ = false;
    call_hierarchy_open_ = false;
    workspace_symbols_open_ = false;
    type_defs_open_ = false;
    require_links_open_ = false;
    tab_replace_preview_open_ = false;
    todos_open_ = false;
    refresh_agent();
}

void App::run_agent_cycle(bool dry_run) {
    cae::agent::ActionOptions options = agent_options();
    options.dry_run = dry_run;
    const cae::agent::CycleReport report = cae::agent::run_cycle(options);
    agent_has_repo_ = !options.repo_root.empty();
    agent_observation_ = report.observation;
    agent_candidates_ = report.candidates;
    agent_has_chosen_ = report.chosen.has_value();
    if (report.chosen) agent_chosen_ = *report.chosen;
    agent_result_ = report.result;
    agent_dry_run_ = dry_run;
    agent_result_note_ = report.chosen ? report.result.detail : std::string("no action available");
    if (report.chosen && report.chosen->explore) {
        agent_result_note_ = "retry after cooldown: " + agent_result_note_;
    }
    agent_status_ = cae::agent::status(options);
    agent_line_ = agent_has_repo_ ? report.report_line : "agent: no repo checkout";
    const bool ok = report.chosen && report.result.ok;
    toast(report.report_line, ok ? fx::ToastKind::Success : fx::ToastKind::Info, 6000);
    log_action("agent", report.report_line);
}

void App::draw_agent_modal() {
    if (!agent_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle = agent_has_repo_
                                     ? "observe \xC2\xB7 decide \xC2\xB7 act \xC2\xB7 learn \xC2\xB7 agent-memory.json"
                                     : "no caesium checkout found from this window";
    const ModalSpec spec{"##agent", "Repo agent", subtitle.c_str(), 660.0f, 580.0f, &agent_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const ImVec2 strip = ImGui::GetCursorScreenPos();
    const float strip_h = 58.0f;
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(strip, ImVec2(strip.x + avail, strip.y + strip_h),
                          with_alpha(theme.color(ThemeField::Accent), theme.dark ? 0.10f : 0.08f),
                          10.0f);
        dl->AddRect(strip, ImVec2(strip.x + avail, strip.y + strip_h),
                    with_alpha(theme.color(ThemeField::Accent), 0.38f), 10.0f, 0, 1.0f);
        dl->AddRectFilled(ImVec2(strip.x + 1.0f, strip.y + 8.0f),
                          ImVec2(strip.x + 4.0f, strip.y + strip_h - 8.0f),
                          theme.color(ThemeField::Accent), 1.5f);
        if (bold) ImGui::PushFont(bold, 0.0f);
        dl->AddText(ImVec2(strip.x + 14.0f, strip.y + 10.0f), theme.color(ThemeField::Text),
                    agent_line_.c_str());
        if (bold) ImGui::PopFont();
        int passed = 0;
        for (const auto& check : agent_observation_.checks) {
            if (check.ok) ++passed;
        }
        const std::string meta =
            "memory: agent-memory.json \xC2\xB7 " +
            agent_panel::checks_summary(passed, static_cast<int>(agent_observation_.checks.size())) +
            " \xC2\xB7 " + std::to_string(agent_status_.cycles) + " cycles" +
            (agent_dry_run_ ? " \xC2\xB7 dry run" : "");
        dl->AddText(ImVec2(strip.x + 14.0f, strip.y + 33.0f), theme.color(ThemeField::TextDim),
                    meta.c_str());
    }
    ImGui::Dummy(ImVec2(avail, strip_h + 8.0f));
    if (ui_button(theme, "##agent-run", "run cycle", 104.0f, 30.0f, 1, !agent_has_repo_,
                  reduce_motion_)) {
        run_agent_cycle(false);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("observe, decide, act the best action and save the outcome");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##agent-dry", "dry run", 90.0f, 30.0f, 0, !agent_has_repo_,
                  reduce_motion_)) {
        run_agent_cycle(true);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("show what would change without writing files or memory");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##agent-refresh", "refresh", 88.0f, 30.0f, 0, false, reduce_motion_)) {
        refresh_agent();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("run the light repo checks again");
    if (!agent_result_note_.empty()) {
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text,
                              color_of(theme, agent_result_.ok || agent_dry_run_ ? ThemeField::TextDim
                                                                                : ThemeField::Danger));
        ImGui::TextUnformatted(ellipsize_text(agent_result_note_, std::max(60.0f, avail - 330.0f), false)
                                   .c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float body_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    ImGui::BeginChild("##agent-body", ImVec2(avail, body_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ui_section(theme, "Checks");
    for (const auto& check : agent_observation_.checks) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float h = 26.0f;
        const ImU32 ink = check.ok ? theme.color(ThemeField::Success) : theme.color(ThemeField::Danger);
        dl->AddCircleFilled(ImVec2(p.x + 8.0f, p.y + 12.0f), 3.5f, ink, 12);
        dl->AddText(ImVec2(p.x + 18.0f, p.y + 4.0f), theme.color(ThemeField::Text), check.name.c_str());
        const float name_w = ImGui::CalcTextSize(check.name.c_str()).x;
        const std::string detail =
            ellipsize_text(check.detail, std::max(40.0f, row_w - name_w - 38.0f), false);
        dl->AddText(ImVec2(p.x + 28.0f + name_w, p.y + 4.0f),
                    check.ok ? theme.color(ThemeField::TextDim) : theme.color(ThemeField::Danger),
                    detail.c_str());
        ImGui::Dummy(ImVec2(row_w, h));
    }

    ui_section(theme, "Learning");
    if (agent_status_.per_kind.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted("no outcomes yet \xC2\xB7 run cycle records the first one");
        ImGui::PopStyleColor();
    } else {
        for (const auto& [kind, stat] : agent_status_.per_kind) {
            const auto learned_it = agent_status_.learned.find(kind);
            const std::string line = agent_panel::stat_line(
                kind, stat, learned_it == agent_status_.learned.end() ? -1.0 : learned_it->second);
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopStyleColor();
        }
        const auto context_rows = agent_panel::context_lines(agent_status_.contexts);
        for (const auto& row : context_rows) {
            const std::string line = "  " + row;
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
            ImGui::TextUnformatted(ellipsize_text(line, std::max(60.0f, row_w - 12.0f), false).c_str());
            ImGui::PopStyleColor();
        }
    }
    if (!agent_status_.blocked.empty()) {
        ImGui::Dummy(ImVec2(row_w, 2.0f));
        for (const auto& entry : agent_status_.blocked) {
            const std::string line = "blocked \xC2\xB7 " + agent_panel::blocked_line(entry);
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopStyleColor();
        }
    }
    if (agent_status_.last) {
        ImGui::Dummy(ImVec2(row_w, 4.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted("last outcome");
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text,
                              color_of(theme, agent_status_.last->ok ? ThemeField::TextDim
                                                                     : ThemeField::Danger));
        ImGui::TextWrapped("%s", agent_panel::history_line(*agent_status_.last).c_str());
        ImGui::PopStyleColor();
    }
    if (!agent_status_.last_observation.ts.empty()) {
        ImGui::Dummy(ImVec2(row_w, 4.0f));
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextFaint));
        ImGui::TextUnformatted("last observation");
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::TextDim));
        ImGui::TextWrapped("%s",
                           agent_panel::observation_line(agent_status_.last_observation).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xC2\xB7 the cycle runs real repo checks only \xC2\xB7 no LLM");
    end_modal(false);
}

void App::preview_agent() {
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
    workspace_symbols_open_ = false;
    call_hierarchy_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    type_defs_open_ = false;
    require_links_open_ = false;
    todos_open_ = false;
    find_open_ = false;
    settings_open_ = false;
    shortcuts_open_ = false;
    tips_open_ = false;
    focus_mode_ = false;
    editor_focused_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    simple_mode_ = false;
    agent_open_ = true;
    refresh_agent();
    toasts_.clear();
}

} // namespace cae::ui
