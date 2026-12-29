// Editor actions: find and replace, bookmarks, line tools, goto, tab search, encoding, format and completion.

#include "ui/app.hpp"
#include "ui/app_util.hpp"
#include "ui/fonts.hpp"
#include "ui/search_scope.hpp"

#include "common/api_hover.hpp"
#include "common/bookmarks.hpp"
#include "common/caseops.hpp"
#include "common/color.hpp"
#include "common/complete.hpp"
#include "common/require_links.hpp"
#include "common/roblox_api.hpp"
#include "common/type_defs.hpp"
#include "common/todos.hpp"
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

// Find bar

void App::find_next(bool backwards) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size()) || find_buffer_.empty()) return;
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    const replace::Hit hit = replace::find_next(text, cursor, find_buffer_, find_match_case_,
                                                find_whole_word_, find_regex_, backwards);
    if (!hit.found) {
        std::string error;
        if (find_regex_ && !rx::valid(find_buffer_, error)) {
            find_status_ = "bad pattern: " + error;
        } else {
            find_status_ = "no matches";
        }
        return;
    }
    const TextEditor::Coordinates start = coordinates_for_offset(text, hit.start);
    const TextEditor::Coordinates end = coordinates_for_offset(text, hit.start + hit.length);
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
        std::string error;
        if (find_regex_ && !rx::valid(find_buffer_, error)) {
            find_status_ = "bad pattern: " + error;
            return;
        }
        const size_t count = replace::count_matches(editor_at(idx).GetText(), find_buffer_,
                                                    find_match_case_, find_whole_word_,
                                                    find_regex_);
        find_status_ = count == 0 ? "no matches"
                                  : std::to_string(count) + (count == 1 ? " match" : " matches");
    };

    ImGui::SetNextItemWidth(width - 278.0f);
    if (find_focus_) {
        ImGui::SetKeyboardFocusHere();
        find_focus_ = false;
    }
    const bool submitted =
        ImGui::InputTextWithHint("##find-input", "find in file", &find_buffer_,
                                 ImGuiInputTextFlags_EnterReturnsTrue);
    draw_focus_ring(theme, ImGui::IsItemActive());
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
    if (ui_button(theme, "##find-word", "W", 34.0f, 28.0f, find_whole_word_ ? 4 : 0, false,
                  reduce_motion_)) {
        find_whole_word_ = !find_whole_word_;
        refresh_count();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match whole word");
    ImGui::SameLine(0.0f, 4.0f);
    if (ui_button(theme, "##find-regex", ".*", 34.0f, 28.0f, find_regex_ ? 4 : 0, false,
                  reduce_motion_)) {
        find_regex_ = !find_regex_;
        refresh_count();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Regular expression");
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
    draw_focus_ring(theme, ImGui::IsItemActive());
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
    if (find_regex_) {
        std::string error;
        if (!rx::valid(find_buffer_, error)) {
            find_status_ = "bad pattern: " + error;
            return;
        }
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    size_t search_from = cursor;
    if (editor.HasSelection() && !find_regex_) {
        const std::string selected = editor.GetSelectedText();
        const bool same = find_match_case_ ? selected == find_buffer_
                                           : lower_ascii(selected) == lower_ascii(find_buffer_);
        if (same && cursor >= selected.size()) search_from = cursor - selected.size();
    }
    const replace::Result result = replace::replace_next(text, search_from, find_buffer_,
                                                         replace_buffer_, find_match_case_,
                                                         find_whole_word_, find_regex_);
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
    if (find_regex_) {
        std::string error;
        if (!rx::valid(find_buffer_, error)) {
            find_status_ = "bad pattern: " + error;
            return;
        }
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const replace::Result result = replace::replace_all(text, find_buffer_, replace_buffer_,
                                                        find_match_case_, find_whole_word_,
                                                        find_regex_);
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
                              (find_match_case_ ? "1" : "0") + (find_whole_word_ ? "w" : "") +
                              (find_regex_ ? "r" : "");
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
        draw_focus_ring(theme, ImGui::IsItemActive());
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

void App::load_workspace_search_files() {
    if (workspace_scripts_.empty()) refresh_workspace_scripts();
    tab_search_files_.clear();
    tab_search_paths_.clear();
    tab_search_files_.reserve(workspace_scripts_.size());
    tab_search_paths_.reserve(workspace_scripts_.size());
    for (const auto& script : workspace_scripts_) {
        const auto text = paths::read_text(script.path);
        if (!text) continue;
        tab_search_files_.push_back({script.relative, *text});
        tab_search_paths_.push_back(utf8(script.path));
    }
    tab_search_files_loaded_ = true;
}

std::vector<cae::search::Source> App::tab_search_sources() {
    std::vector<cae::search::Source> sources;
    tab_search_names_.clear();
    if (tab_search_workspace_) {
        if (!tab_search_files_loaded_) load_workspace_search_files();
        sources.reserve(tab_search_files_.size());
        for (const auto& file : tab_search_files_) {
            sources.push_back({file.name, file.text});
            tab_search_names_.push_back(file.name);
        }
        return sources;
    }
    tab_search_paths_.clear();
    const int count = std::min<int>(static_cast<int>(tabs_.items().size()),
                                    static_cast<int>(editors_.size()));
    sources.reserve(static_cast<size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        tab_search_names_.push_back(tab.name + (tab.dirty ? " *" : ""));
        sources.push_back({tab.name, editor_at(i).GetText()});
    }
    return sources;
}

void App::refresh_tab_search() {
    const scope::SearchLabels& labels = scope::labels_for(tab_search_workspace_);
    std::string pattern_error;
    if (tab_search_regex_ && !tab_search_query_.empty() &&
        !rx::valid(tab_search_query_, pattern_error)) {
        tab_search_result_ = search::Result{};
        tab_search_status_ = "bad pattern: " + pattern_error;
        tab_search_selected_ = 0;
        return;
    }
    tab_search_result_ = search::find_all(tab_search_sources(), tab_search_query_,
                                          tab_search_match_case_, 300, tab_search_whole_word_,
                                          tab_search_regex_);
    if (tab_search_query_.empty()) {
        tab_search_status_ = labels.empty_status;
    } else if (tab_search_workspace_ && tab_search_result_.sources_scanned == 0) {
        tab_search_status_ = labels.no_files;
    } else if (tab_search_workspace_) {
        tab_search_status_ = wsearch::summarize(tab_search_result_);
    } else {
        tab_search_status_ = search::summarize(tab_search_result_);
    }
    const int shown = static_cast<int>(tab_search_result_.matches.size());
    if (tab_search_selected_ >= shown) tab_search_selected_ = std::max(0, shown - 1);
}

void App::open_tab_search() {
    tab_search_open_ = true;
    tab_search_workspace_ = false;
    tab_search_focus_ = true;
    tab_search_replace_focus_ = false;
    refresh_tab_search();
}

void App::open_tab_replace() {
    tab_search_open_ = true;
    tab_search_workspace_ = false;
    tab_search_focus_ = false;
    tab_search_replace_focus_ = true;
    refresh_tab_search();
}

void App::open_workspace_search() {
    tab_search_open_ = true;
    tab_search_workspace_ = true;
    tab_search_focus_ = true;
    tab_search_replace_focus_ = false;
    tab_search_files_loaded_ = false;
    refresh_tab_search();
}

void App::open_workspace_replace() {
    tab_search_open_ = true;
    tab_search_workspace_ = true;
    tab_search_focus_ = false;
    tab_search_replace_focus_ = true;
    tab_search_files_loaded_ = false;
    refresh_tab_search();
}

void App::open_tab_replace_preview() {
    if (tab_search_query_.empty()) {
        toast("enter text to find", fx::ToastKind::Error);
        return;
    }
    if (tab_search_regex_) {
        std::string error;
        if (!rx::valid(tab_search_query_, error)) {
            toast("bad pattern: " + error, fx::ToastKind::Error);
            return;
        }
    }
    tab_replace_preview_ = search::preview_replace(tab_search_sources(), tab_search_query_,
                                                   tab_search_replace_, tab_search_match_case_, 6,
                                                   tab_search_whole_word_, tab_search_regex_);
    tab_replace_query_ = "\"" + tab_search_query_ + "\" → \"" + tab_search_replace_ + "\" \xc2\xb7 " +
                         (tab_search_match_case_ ? "case on" : "case off") +
                         (tab_search_whole_word_ ? " \xc2\xb7 whole word" : "") +
                         (tab_search_regex_ ? " \xc2\xb7 regex" : "") +
                         (tab_search_workspace_ ? " \xc2\xb7 workspace" : "");
    tab_replace_preview_open_ = true;
}

void App::apply_tab_replace() {
    if (tab_search_query_.empty()) return;
    if (tab_search_workspace_) {
        if (!tab_search_files_loaded_) load_workspace_search_files();
        const std::vector<wsearch::FileText>& files = tab_search_files_;
        const std::vector<std::string>& paths_utf8 = tab_search_paths_;
        size_t before_total = 0;
        for (const auto& file : files) before_total += file.text.size();
        const double t0 = now_ms();
        const wsearch::ApplyResult result =
            wsearch::replace_all(files, tab_search_query_, tab_search_replace_,
                                 tab_search_match_case_, tab_search_whole_word_,
                                 tab_search_regex_);
        if (result.total == 0) {
            toast("no matches");
            return;
        }
        int written = 0;
        int failed = 0;
        for (const wsearch::Change& change : result.changes) {
            if (change.file >= paths_utf8.size()) continue;
            std::string error;
            if (!paths::write_text(wide(paths_utf8[change.file]), change.text, error)) {
                ++failed;
                push("error", "could not write " + files[change.file].name + ": " + error);
                continue;
            }
            ++written;
            // An open tab follows the disk file; unsaved edits in it get the
            // same replacement and stay dirty.
            const int open = tabs_.find_path(paths_utf8[change.file]);
            if (open >= 0 && open < static_cast<int>(editors_.size())) {
                TextEditor& editor = editor_at(open);
                EditorTab& tab = tabs_.items()[static_cast<size_t>(open)];
                const std::string current = editor.GetText();
                const replace::Result tab_result =
                    replace::replace_all(current, tab_search_query_, tab_search_replace_,
                                         tab_search_match_case_, tab_search_whole_word_,
                                         tab_search_regex_);
                if (tab_result.ok) {
                    const size_t cursor = offset_for_coordinates(current, editor.GetCursorPosition());
                    editor.SetText(tab_result.text);
                    editor.SetCursorPosition(coordinates_for_offset(
                        tab_result.text, std::min(cursor, tab_result.text.size())));
                    tab.text = normalize_text(tab_result.text);
                    if (tab.dirty && tab.dirty_since_ms == 0) tab.dirty_since_ms = GetTickCount64();
                }
            }
        }
        touch_state();
        problems_sig_ = 0;
        rebuild_problems();
        const std::string message = "replaced " + std::to_string(result.total) +
                                    (result.total == 1 ? " match" : " matches") + " in " +
                                    std::to_string(written) + (written == 1 ? " file" : " files");
        push("app", message);
        toast(message, failed == 0 ? fx::ToastKind::Success : fx::ToastKind::Error);
        const std::string param = tab_search_query_ + '\x1f' + tab_search_replace_ + '\x1f' +
                                  (tab_search_match_case_ ? "1" : "0") +
                                  (tab_search_whole_word_ ? "w" : "") +
                                  (tab_search_regex_ ? "r" : "");
        record_transform("replace_all_workspace", "replace in workspace files", param, before_total,
                         now_ms() - t0);
        tab_replace_preview_open_ = false;
        tab_search_open_ = false;
        return;
    }
    const int count = std::min<int>(static_cast<int>(tabs_.items().size()),
                                    static_cast<int>(editors_.size()));
    const double t0 = now_ms();
    size_t before_total = 0;
    size_t total = 0;
    int changed_tabs = 0;
    for (int i = 0; i < count; ++i) {
        TextEditor& editor = editor_at(i);
        const std::string text = editor.GetText();
        before_total += text.size();
        const replace::Result result = replace::replace_all(text, tab_search_query_,
                                                            tab_search_replace_,
                                                            tab_search_match_case_,
                                                            tab_search_whole_word_,
                                                            tab_search_regex_);
        if (!result.ok || result.count == 0) continue;
        const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
        editor.SetText(result.text);
        editor.SetCursorPosition(coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
        EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        tab.text = normalize_text(result.text);
        tab.dirty = true;
        if (tab.dirty_since_ms == 0) tab.dirty_since_ms = GetTickCount64();
        total += result.count;
        ++changed_tabs;
    }
    if (total == 0) {
        toast("no matches");
        return;
    }
    touch_state();
    problems_sig_ = 0;
    rebuild_problems();
    const std::string message = "replaced " + std::to_string(total) +
                                (total == 1 ? " match" : " matches") + " in " +
                                std::to_string(changed_tabs) + (changed_tabs == 1 ? " tab" : " tabs");
    push("app", message);
    toast(message, fx::ToastKind::Success);
    const std::string param = tab_search_query_ + '\x1f' + tab_search_replace_ + '\x1f' +
                              (tab_search_match_case_ ? "1" : "0") +
                              (tab_search_whole_word_ ? "w" : "") +
                              (tab_search_regex_ ? "r" : "");
    record_transform("replace_all_tabs", "replace in all tabs", param, before_total, now_ms() - t0);
    tab_replace_preview_open_ = false;
    tab_search_open_ = false;
}

void App::jump_to_tab_match(int match_index) {
    if (match_index < 0 || match_index >= static_cast<int>(tab_search_result_.matches.size())) return;
    const search::Match match = tab_search_result_.matches[static_cast<size_t>(match_index)];
    const std::string name = match.source < tab_search_names_.size()
                                 ? tab_search_names_[match.source]
                                 : std::string("tab");
    if (tab_search_workspace_) {
        if (match.source >= tab_search_paths_.size()) return;
        const std::string path = tab_search_paths_[match.source];
        open_path(wide(path));
        const int index = tabs_.find_path(path);
        if (index < 0 || index >= static_cast<int>(editors_.size())) return;
        select_tab(index);
        TextEditor& editor = editor_at(index);
        editor.SetCursorPosition(TextEditor::Coordinates(match.line, match.column));
        tab_search_open_ = false;
        toast(name + ":" + std::to_string(match.line + 1));
        return;
    }
    if (match.source >= tabs_.count() || match.source >= editors_.size()) return;
    select_tab(static_cast<int>(match.source));
    TextEditor& editor = editor_at(static_cast<int>(match.source));
    editor.SetCursorPosition(TextEditor::Coordinates(match.line, match.column));
    tab_search_open_ = false;
    const std::string where = name + ":" + std::to_string(match.line + 1);
    toast(where);
}

void App::draw_tab_search() {
    if (!tab_search_open_ || tab_replace_preview_open_) return;
    const Theme& theme = active_theme_;
    const scope::SearchLabels& labels = scope::labels_for(tab_search_workspace_);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const float width = std::min(660.0f, viewport->WorkSize.x - 24.0f);
    const float height = std::min(480.0f, viewport->WorkSize.y - 140.0f);
    const ModalSpec spec{"##tab-search", labels.title, "Enter jumps · Esc closes", width, height,
                         &tab_search_open_, false, false, 96.0f};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    // 0.121.0: scope chips. Open tabs or the .lua and .luau files in the
    // workspace folder on disk.
    if (ui_button(theme, "##tab-search-scope-tabs", "open tabs", 104.0f, 26.0f,
                  tab_search_workspace_ ? 0 : 4, false, reduce_motion_)) {
        if (tab_search_workspace_) {
            tab_search_workspace_ = false;
            tab_search_selected_ = 0;
            refresh_tab_search();
        }
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-scope-workspace", "workspace files", 132.0f, 26.0f,
                  tab_search_workspace_ ? 4 : 0, false, reduce_motion_)) {
        if (!tab_search_workspace_) {
            tab_search_workspace_ = true;
            tab_search_files_loaded_ = false;
            tab_search_selected_ = 0;
            refresh_tab_search();
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("every .lua and .luau file in the workspace folder");
    ImGui::Dummy(ImVec2(avail, 2.0f));
    if (tab_search_focus_) {
        ImGui::SetKeyboardFocusHere();
        tab_search_focus_ = false;
    }
    ImGui::SetNextItemWidth(avail - 160.0f);
    const bool edited = ImGui::InputTextWithHint("##tab-search-input", labels.input_hint,
                                                 &tab_search_query_);
    draw_focus_ring(theme, ImGui::IsItemActive());
    if (edited) refresh_tab_search();
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-case", "Aa", 46.0f, 28.0f, tab_search_match_case_ ? 4 : 0, false, reduce_motion_)) {
        tab_search_match_case_ = !tab_search_match_case_;
        refresh_tab_search();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match case");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-word", "W", 46.0f, 28.0f, tab_search_whole_word_ ? 4 : 0, false, reduce_motion_)) {
        tab_search_whole_word_ = !tab_search_whole_word_;
        refresh_tab_search();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Match whole word");
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-regex", ".*", 46.0f, 28.0f, tab_search_regex_ ? 4 : 0, false, reduce_motion_)) {
        tab_search_regex_ = !tab_search_regex_;
        refresh_tab_search();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Regular expression");
    // 0.117.0: replace row. Replace all previews every open tab first.
    ImGui::SetNextItemWidth(avail - 116.0f);
    if (tab_search_replace_focus_) {
        ImGui::SetKeyboardFocusHere();
        tab_search_replace_focus_ = false;
    }
    const bool replace_submitted =
        ImGui::InputTextWithHint("##tab-search-replace", labels.replace_hint,
                                 &tab_search_replace_, ImGuiInputTextFlags_EnterReturnsTrue);
    draw_focus_ring(theme, ImGui::IsItemActive());
    if (replace_submitted) open_tab_replace_preview();
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##tab-search-replace-all", "replace all", 110.0f, 28.0f, 1,
                  tab_search_result_.matches.empty(), reduce_motion_)) {
        open_tab_replace_preview();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(labels.replace_tip);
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
                 tab_search_query_.empty() ? labels.empty_title : "no matches",
                 tab_search_query_.empty() ? labels.empty_sub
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
    modal_footer_hint(theme, labels.footer);
    end_modal();
}

void App::preview_search() {
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    goto_open_ = false;
    tab_replace_preview_open_ = false;
    tab_search_open_ = true;
    tab_search_workspace_ = false;
    tab_search_focus_ = false;
    tab_search_match_case_ = false;
    tab_search_whole_word_ = false;
    // The earlier previews have already run replace-all on the demo, so the
    // query is a word the demo still holds after that pass.
    tab_search_query_ = "warn";
    tab_search_selected_ = 0;
    refresh_tab_search();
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

void App::preview_caseops() {
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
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
    colors_open_ = false;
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
    colors_open_ = false;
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

void App::fix_deprecated_current() {
    fix_deprecated_tab(tabs_.active_index());
}

void App::fix_deprecated_tab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_deprecated(text);
    if (!result.changed) {
        toast("no deprecated calls");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "fixed " + std::to_string(result.count) +
                                (result.count == 1 ? " deprecated call" : " deprecated calls");
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_deprecated", "fix deprecated calls", {}, before, now_ms() - t0);
}

void App::fix_unused_name_tab(int index, int line, const std::string& name) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_unused_name(text, line, name);
    if (!result.changed) {
        toast("could not rename '" + name + "'");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "renamed '" + name + "' to '_" + name + "'";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_unused", "prefix unused name with _", name, before, now_ms() - t0);
}


void App::fix_comparison_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_comparison_precedence(text, line, column);
    if (!result.changed) {
        toast("could not wrap the comparison");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "wrapped the comparison in parentheses";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_comparison", "wrap comparison in parentheses", {}, before, now_ms() - t0);
}

void App::fix_chained_comparison_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_chained_comparison(text, line, column);
    if (!result.changed) {
        toast("could not wrap the comparison");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "wrapped the left comparison in parentheses";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_chain", "wrap chained comparison in parentheses", {}, before, now_ms() - t0);
}

void App::fix_misleading_and_or_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_misleading_and_or(text, line, column);
    if (!result.changed) {
        toast("could not remove the dead branch");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "removed the dead 'and false or' part";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_and_or", "remove the dead and false or part", {}, before, now_ms() - t0);
}

void App::fix_duplicate_condition_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_duplicate_condition(text, line, column);
    if (!result.changed) {
        toast("could not remove the duplicate branch");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "removed the duplicate elseif branch";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_branch", "remove the duplicate elseif branch", {}, before, now_ms() - t0);
}

void App::fix_same_line_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_same_line_statement(text, line, column);
    if (!result.changed) {
        toast("could not split the line");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "moved the statement to its own line";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_same_line", "move statement to its own line", {}, before, now_ms() - t0);
}

void App::fix_table_operation_tab(int index, int line, int column, const std::string& token) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_table_operation(text, line, column, token);
    if (!result.changed) {
        toast("could not fix the table operation");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "fixed the table operation";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_table_op", "fix table operation", {}, before, now_ms() - t0);
}

void App::fix_api_name_tab(int index, int line, int column, int length, const std::string& replacement) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_replace_span(text, line, column, length, replacement);
    if (!result.changed) {
        toast("could not fix the API name");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "fixed the API name";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_api_name", "fix API name", {}, before, now_ms() - t0);
}

void App::fix_dot_method_tab(int index, int line, int column) {
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const double t0 = now_ms();
    const size_t before = text.size();
    const FixResult result = fix_replace_span(text, line, column, 1, ":");
    if (!result.changed) {
        toast("could not fix the method call");
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "changed '.' to ':'";
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_dot_method", "call method with ':'", {}, before, now_ms() - t0);
}

void App::fix_all_problems() {
    const int count = std::min<int>(static_cast<int>(tabs_.items().size()),
                                    static_cast<int>(editors_.size()));
    const double t0 = now_ms();
    size_t before_total = 0;
    int fixed = 0;
    int changed_tabs = 0;
    for (int i = 0; i < count; ++i) {
        TextEditor& editor = editor_at(i);
        std::string text = editor.GetText();
        before_total += text.size();
        int tab_fixed = 0;
        const FixResult dep = fix_deprecated(text);
        if (dep.changed) {
            text = dep.text;
            tab_fixed += dep.count;
        }
        const LintResult lint = lint_luau(text);
        std::vector<LintFinding> findings = lint.findings;
        std::stable_sort(findings.begin(), findings.end(), [](const LintFinding& a, const LintFinding& b) {
            if (a.line != b.line) return a.line > b.line;
            return a.column > b.column;
        });
        for (const LintFinding& f : findings) {
            FixResult r;
            if (f.kind == LintKind::UnusedLocal || f.kind == LintKind::ImportUnused) {
                r = fix_unused_name(text, f.line, f.token);
            } else if (f.kind == LintKind::ComparisonPrecedence && f.token == "not") {
                r = fix_comparison_precedence(text, f.line, f.column);
            } else if (f.kind == LintKind::ComparisonPrecedence &&
                       (f.token == "==" || f.token == "~=")) {
                r = fix_chained_comparison(text, f.line, f.column);
            } else if (f.kind == LintKind::MisleadingAndOr) {
                r = fix_misleading_and_or(text, f.line, f.column);
            } else if (f.kind == LintKind::DuplicateCondition) {
                r = fix_duplicate_condition(text, f.line, f.column);
            } else if (f.kind == LintKind::SameLineStatement) {
                r = fix_same_line_statement(text, f.line, f.column);
            } else if (f.kind == LintKind::TableOperations) {
                r = fix_table_operation(text, f.line, f.column, f.token);
            } else if (f.kind == LintKind::DotMethodCall) {
                r = fix_replace_span(text, f.line, f.column, f.length, ":");
            } else if ((f.kind == LintKind::UnknownMember || f.kind == LintKind::UnknownEnum ||
                        f.kind == LintKind::UnknownType) &&
                       !f.suggestion.empty() && lower_ascii(f.suggestion) == lower_ascii(f.token)) {
                r = fix_replace_span(text, f.line, f.column, f.length, api_fix_text(text, f));
            }
            if (r.changed) {
                text = r.text;
                tab_fixed += r.count;
            }
        }
        if (tab_fixed == 0) continue;
        const size_t cursor = offset_for_coordinates(editor.GetText(), editor.GetCursorPosition());
        editor.SetText(text);
        editor.SetCursorPosition(coordinates_for_offset(text, std::min(cursor, text.size())));
        EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        tab.text = normalize_text(text);
        tab.dirty = true;
        if (tab.dirty_since_ms == 0) tab.dirty_since_ms = GetTickCount64();
        fixed += tab_fixed;
        ++changed_tabs;
    }
    if (fixed == 0) {
        toast("nothing to fix");
        return;
    }
    touch_state();
    problems_sig_ = 0;
    rebuild_problems();
    const std::string message = "fixed " + std::to_string(fixed) + (fixed == 1 ? " problem" : " problems") +
                                " in " + std::to_string(changed_tabs) + (changed_tabs == 1 ? " tab" : " tabs");
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("fix_all", "fix all problems", {}, before_total, now_ms() - t0);
}

// ---------------------------------------------------------------------------
// Symbol navigation (0.114.0): go to declaration, find references, rename.

bool App::editor_offset_at_mouse(TextEditor& editor, const std::string& text, size_t& offset) {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return false;
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    ImGuiWindow* child = nullptr;
    for (ImGuiWindow* win : ctx->Windows) {
        if (win && win->ParentWindow == parent && win->Name && std::strstr(win->Name, "/##text_")) {
            child = win;
            break;
        }
    }
    if (!child) return false;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (mouse.x < child->Pos.x || mouse.x > child->Pos.x + child->Size.x ||
        mouse.y < child->Pos.y || mouse.y > child->Pos.y + child->Size.y) {
        return false;
    }
    ImFont* font = ImGui::GetFont();
    const float font_size = ImGui::GetFontSize();
    if (!font || font_size <= 0.0f) return false;
    const float row_h = ImGui::GetTextLineHeight();
    const float ch_w = font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, "#", nullptr, nullptr).x;
    if (row_h <= 0.0f || ch_w <= 0.0f) return false;
    const std::string label = " " + std::to_string(std::max(1, editor.GetTotalLines())) + " ";
    const float text_start =
        font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, label.c_str(), nullptr, nullptr).x + 10.0f;
    const float origin_x = child->Pos.x - child->Scroll.x + child->WindowPadding.x;
    const float origin_y = child->Pos.y - child->Scroll.y + child->WindowPadding.y;
    const float text_x = origin_x + text_start;
    const int line0 = static_cast<int>((mouse.y - origin_y) / row_h);
    if (line0 < 0 || line0 >= std::max(1, editor.GetTotalLines())) return false;
    size_t line_start = 0;
    for (int l = 0; l < line0; ++l) {
        const size_t nl = text.find('\n', line_start);
        if (nl == std::string::npos) {
            line_start = text.size();
            break;
        }
        line_start = nl + 1;
    }
    size_t line_end = text.find('\n', line_start);
    if (line_end == std::string::npos) line_end = text.size();
    std::string line = text.substr(line_start, line_end - line_start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const int visual = static_cast<int>((mouse.x - text_x) / ch_w);
    const int byte = fx::problem_byte_at_column(line, std::max(0, visual),
                                                std::max(1, editor.GetTabSize()));
    offset = line_start + static_cast<size_t>(byte);
    return true;
}

void App::goto_declaration_at(size_t offset) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const symbols::Declaration decl = symbols::declaration_at(text, offset);
    if (!decl.valid()) {
        toast("no declaration found");
        return;
    }
    const int line = std::clamp(decl.line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
    editor.SetCursorPosition(TextEditor::Coordinates(line, decl.column));
    ImGui::SetWindowFocus("##text");
    toast("declaration · line " + std::to_string(decl.line), fx::ToastKind::Info, 1600);
}

void App::goto_declaration() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    goto_declaration_at(offset_for_coordinates(text, editor.GetCursorPosition()));
}

void App::find_references() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    const symbols::Declaration decl = symbols::declaration_at(text, offset);
    if (!decl.valid()) {
        toast("no symbol under the cursor");
        return;
    }
    references_rows_ = symbols::references_of(text, decl);
    if (references_rows_.empty()) {
        toast("no references for '" + decl.name + "'");
        return;
    }
    references_status_ = decl.name + " · " + std::to_string(references_rows_.size()) +
                         (references_rows_.size() == 1 ? " reference" : " references");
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
    references_open_ = true;
}

void App::open_symbol_rename() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    const symbols::Declaration decl = symbols::declaration_at(text, offset);
    if (!decl.valid()) {
        toast("no symbol under the cursor");
        return;
    }
    symbol_rename_target_ = decl;
    symbol_rename_tab_ = index;
    symbol_rename_buffer_ = decl.name;
    symbol_rename_status_.clear();
    symbol_rename_focus_ = true;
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
    references_open_ = false;
    symbol_rename_open_ = true;
}

void App::draw_references_modal() {
    if (!references_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##references", "References", references_status_.c_str(), 620.0f, 460.0f,
                         &references_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    int jump_line = -1;
    int jump_column = 0;
    ImGui::BeginChild("##references-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (references_rows_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no references",
                 "put the cursor on a local, a function or a parameter");
    }
    for (size_t i = 0; i < references_rows_.size(); ++i) {
        const symbols::Reference& ref = references_rows_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 38.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        const ImU32 dot = ref.declaration ? theme.color(ThemeField::Accent)
                                          : theme.color(ThemeField::TextFaint);
        dl->AddCircleFilled(ImVec2(row_pos.x + 14.0f, row_pos.y + 19.0f), 3.4f, dot, 12);
        std::string where = "line " + std::to_string(ref.line) + " · col " +
                            std::to_string(ref.column + 1);
        if (ref.declaration) where += " · declaration";
        const float loc_w = 168.0f;
        const std::string shown_where = ellipsize_text(where, loc_w - 6.0f, false);
        dl->AddText(ImVec2(row_pos.x + 26.0f, row_pos.y + 10.0f), theme.color(ThemeField::TextDim),
                    shown_where.c_str());
        const float text_x = row_pos.x + 26.0f + loc_w;
        const float text_max = row_pos.x + row_w - 12.0f - text_x;
        if (text_max > 40.0f) {
            const std::string shown = ellipsize_text(ref.preview, text_max, false);
            dl->AddText(ImVec2(text_x, row_pos.y + 10.0f), theme.color(ThemeField::Text),
                        shown.c_str());
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##reference-row", ImVec2(row_w, row_h));
        if (ImGui::IsItemClicked()) {
            jump_line = ref.line;
            jump_column = ref.column;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("jump to line %d", ref.line);
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · click a row to jump to that line · Shift+F12 opens this list");
    end_modal();
    if (jump_line > 0) {
        references_open_ = false;
        const int active = tabs_.active_index();
        if (active >= 0 && active < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(active);
            const int target = std::clamp(jump_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
            editor.SetCursorPosition(TextEditor::Coordinates(target, jump_column));
            ImGui::SetWindowFocus("##text");
        }
    }
}

void App::draw_symbol_rename_modal() {
    if (!symbol_rename_open_) return;
    const Theme& theme = active_theme_;
    const std::string subtitle =
        "renames every use of '" + symbol_rename_target_.name + "' in this tab";
    const ModalSpec spec{"##symbol-rename", "Rename symbol", subtitle.c_str(), 460.0f, 0.0f,
                         &symbol_rename_open_, false, true};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(avail);
    if (symbol_rename_focus_) {
        ImGui::SetKeyboardFocusHere();
        symbol_rename_focus_ = false;
    }
    const bool submitted = ImGui::InputTextWithHint("##symbol-rename-input", "new name",
                                                    &symbol_rename_buffer_,
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
    draw_focus_ring(theme, ImGui::IsItemActive());
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) symbol_rename_open_ = false;
    bool apply = submitted && symbol_rename_open_;
    if (!symbol_rename_status_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
        ImGui::TextWrapped("%s", symbol_rename_status_.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    if (ui_button(theme, "##symbol-rename-apply", "rename", 96.0f, 32.0f, 1, false, reduce_motion_)) {
        apply = true;
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##symbol-rename-cancel", "cancel", 96.0f, 32.0f, 2, false, reduce_motion_)) {
        symbol_rename_open_ = false;
    }
    ImGui::Dummy(ImVec2(avail, 14.0f));
    end_modal();
    if (!apply || !symbol_rename_open_) return;
    const int index = symbol_rename_tab_;
    if (index < 0 || index >= static_cast<int>(tabs_.count()) ||
        index >= static_cast<int>(editors_.size())) {
        symbol_rename_status_ = "that tab is gone";
        return;
    }
    select_tab(index);
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const symbols::Declaration decl = symbols::declaration_at(text, symbol_rename_target_.offset);
    if (!decl.valid() || decl.name != symbol_rename_target_.name) {
        symbol_rename_status_ = "the code changed, put the cursor on the name again";
        return;
    }
    const double t0 = now_ms();
    const size_t before = text.size();
    const symbols::RenameResult result = symbols::rename_symbol(text, decl, symbol_rename_buffer_);
    if (!result.ok()) {
        symbol_rename_status_ = result.error;
        return;
    }
    if (result.count == 0) {
        symbol_rename_status_ = "that is already the name";
        return;
    }
    const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
    editor.SetText(result.text);
    editor.SetCursorPosition(
        coordinates_for_offset(result.text, std::min(cursor, result.text.size())));
    sync_active_tab();
    touch_state();
    const std::string message = "renamed '" + decl.name + "' to '" + symbol_rename_buffer_ +
                                "' in " + std::to_string(result.count) +
                                (result.count == 1 ? " place" : " places");
    push("app", message);
    toast(message, fx::ToastKind::Success);
    record_transform("rename_symbol", "rename symbol", decl.name + " → " + symbol_rename_buffer_,
                     before, now_ms() - t0);
    symbol_rename_open_ = false;
    symbol_rename_status_.clear();
}

void App::open_colors() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    colors_hits_ = colors::scan(editor_at(index).GetText());
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    palette_is_open_ = false;
    complete_open_ = false;
    find_open_ = false;
    tab_search_open_ = false;
    goto_open_ = false;
    colors_open_ = true;
    const EditorTab* tab = tabs_.active();
    const std::string name = tab ? tab->name : std::string("untitled");
    if (colors_hits_.empty()) {
        colors_status_ = name + " · no Color3 literals";
    } else {
        colors_status_ = name + " · " + std::to_string(colors_hits_.size()) +
                         (colors_hits_.size() == 1 ? " color" : " colors");
    }
}

void App::draw_colors_modal() {
    if (!colors_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##colors", "Colors in file", colors_status_.c_str(), 580.0f, 460.0f,
                         &colors_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 42.0f);
    int jump_line = -1;
    std::string copy_hex;
    ImGui::BeginChild("##colors-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (colors_hits_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no Color3 literals",
                 "use Color3.fromRGB, Color3.new, Color3.fromHSV or Color3.fromHex");
    }
    for (size_t i = 0; i < colors_hits_.size(); ++i) {
        const colors::Hit& hit = colors_hits_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 46.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        const ImVec2 sw(row_pos.x + 12.0f, row_pos.y + 11.0f);
        dl->AddRectFilled(sw, ImVec2(sw.x + 24.0f, sw.y + 24.0f),
                          IM_COL32(hit.r, hit.g, hit.b, 255), 6.0f);
        dl->AddRect(sw, ImVec2(sw.x + 24.0f, sw.y + 24.0f),
                    with_alpha(theme.color(ThemeField::BorderStrong), 0.9f), 6.0f);
        dl->AddText(ImVec2(row_pos.x + 46.0f, row_pos.y + 6.0f), theme.color(ThemeField::Text),
                    hit.hex.c_str());
        const std::string where =
            "line " + std::to_string(hit.line) + " · col " + std::to_string(hit.column + 1);
        dl->AddText(ImVec2(row_pos.x + 46.0f, row_pos.y + 24.0f), theme.color(ThemeField::TextFaint),
                    where.c_str());
        const float copy_w = 58.0f;
        const float text_x = row_pos.x + 46.0f +
                             std::max(ImGui::CalcTextSize(hit.hex.c_str()).x,
                                      ImGui::CalcTextSize(where.c_str()).x) +
                             14.0f;
        const float text_max = row_pos.x + row_w - copy_w - 16.0f - text_x;
        if (text_max > 40.0f) {
            const std::string literal = ellipsize_text(hit.text, text_max, false);
            dl->AddText(ImVec2(text_x, row_pos.y + 14.0f), theme.color(ThemeField::TextDim),
                        literal.c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x + row_w - copy_w - 10.0f, row_pos.y + 9.0f));
        if (ui_button(theme, "##copy-hex", "copy", copy_w, 28.0f, 0, false, reduce_motion_)) {
            copy_hex = hit.hex;
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##color-row", ImVec2(row_w - copy_w - 14.0f, row_h));
        if (ImGui::IsItemClicked()) jump_line = hit.line;
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes · click a row to jump · copy puts the hex on the clipboard");
    end_modal();
    if (!copy_hex.empty()) {
        ImGui::SetClipboardText(copy_hex.c_str());
        toast("copied " + copy_hex, fx::ToastKind::Success);
    }
    if (jump_line > 0) {
        colors_open_ = false;
        const int active = tabs_.active_index();
        if (active >= 0 && active < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(active);
            const int target =
                std::clamp(jump_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
            editor.SetCursorPosition(TextEditor::Coordinates(target, 0));
            ImGui::SetWindowFocus("##text");
        }
    }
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
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Danger));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextWrapped("- %s", row.before.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_Text, color_of(theme, ThemeField::Success));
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
    colors_open_ = false;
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
        const bool complete_edited = ImGui::InputTextWithHint(
            "##complete-query", "filter · enter inserts · esc closes", &complete_query_);
        draw_focus_ring(theme, ImGui::IsItemActive());
        if (complete_edited) {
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

// Minimap: a thin code preview on the right of the editor. Each line is a
// small bar colored by its kind; the viewport box shows the visible lines and
// a click or drag jumps to that line.
void App::draw_minimap(TextEditor& editor, const std::string& text, float width, float line_height) {
    const Theme& theme = active_theme_;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, with_alpha(theme.color(ThemeField::Surface), 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::BeginChild("##minimap", ImVec2(width, 0.0f), false,
                                       ImGuiWindowFlags_NoScrollbar |
                                           ImGuiWindowFlags_NoScrollWithMouse |
                                           ImGuiWindowFlags_NoMove);
    bool jump = false;
    int jump_line = 0;
    ImGuiWindow* editor_window = nullptr;
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 org = ImGui::GetWindowPos();
        const float w = ImGui::GetWindowWidth();
        const float h = ImGui::GetWindowHeight();
        std::vector<std::string> lines;
        lines.reserve(64);
        size_t start = 0;
        while (start <= text.size()) {
            const size_t nl = text.find('\n', start);
            if (nl == std::string::npos) {
                lines.push_back(text.substr(start));
                break;
            }
            lines.push_back(text.substr(start, nl - start));
            start = nl + 1;
        }
        const int line_count = static_cast<int>(lines.size());
        const minimap::Layout lay = minimap::layout(line_count, h, 6.0f * scale);
        const float char_w = 1.0f * scale;
        const float pad = 4.0f * scale;
        const float inner_w = std::max(4.0f, w - pad * 2.0f);
        const ImU32 plain = with_alpha(theme.color(ThemeField::TextDim), 0.55f);
        const ImU32 comment = with_alpha(theme.color(ThemeField::TextFaint), 0.45f);
        const ImU32 string_ink =
            with_alpha(theme.syntax[static_cast<size_t>(TextEditor::PaletteIndex::String)], 0.75f);
        const ImU32 keyword_ink =
            with_alpha(theme.syntax[static_cast<size_t>(TextEditor::PaletteIndex::Keyword)], 0.8f);
        for (int row = 0; row < lay.rows; ++row) {
            const int line_index = std::min(line_count - 1, row * lay.step);
            const std::string& line = lines[static_cast<size_t>(line_index)];
            const minimap::Bar b = minimap::bar(line, inner_w, char_w);
            if (b.width <= 0.0f) continue;
            const int cls = minimap::line_class(line);
            const ImU32 ink =
                cls == 1 ? comment : cls == 2 ? string_ink : cls == 3 ? keyword_ink : plain;
            const float y = org.y + static_cast<float>(row) * lay.row_height;
            const float bar_h = std::max(1.0f, lay.row_height - 0.6f);
            dl->AddRectFilled(ImVec2(org.x + pad + b.offset, y),
                              ImVec2(org.x + pad + b.offset + b.width, y + bar_h), ink, 0.5f);
        }
        float scroll_y = 0.0f;
        float view_h = h;
        if (ImGuiContext* ctx = ImGui::GetCurrentContext()) {
            ImGuiWindow* parent = ImGui::GetCurrentWindow()->ParentWindow;
            for (ImGuiWindow* win : ctx->Windows) {
                if (win && win->ParentWindow == parent && win->Name &&
                    std::strstr(win->Name, "/##text_")) {
                    editor_window = win;
                    break;
                }
            }
        }
        if (editor_window) {
            scroll_y = editor_window->Scroll.y;
            view_h = editor_window->InnerRect.GetHeight();
        }
        const minimap::Viewport vp = minimap::viewport(scroll_y, view_h, line_height, line_count);
        if (vp.count > 0 && line_count > 0) {
            const float total_h = static_cast<float>(lay.rows) * lay.row_height;
            const float y0 =
                org.y + static_cast<float>(vp.first) / static_cast<float>(line_count) * total_h;
            const float y1 = org.y + static_cast<float>(vp.first + vp.count) /
                                       static_cast<float>(line_count) * total_h;
            const float top = std::max(org.y, y0);
            const float bottom = std::min(org.y + h, std::max(y1, top + 6.0f * scale));
            dl->AddRectFilled(ImVec2(org.x + 1.0f, top), ImVec2(org.x + w - 1.0f, bottom),
                              with_alpha(theme.color(ThemeField::Accent), 0.14f), 2.0f);
            dl->AddRect(ImVec2(org.x + 1.0f, top), ImVec2(org.x + w - 1.0f, bottom),
                        with_alpha(theme.color(ThemeField::Accent), 0.45f), 2.0f, 0, 1.0f);
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            minimap_drag_ = true;
        }
        if (minimap_drag_ && ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsWindowHovered()) {
            const float my = ImGui::GetIO().MousePos.y - org.y;
            jump = true;
            jump_line = minimap::line_at(my, lay, line_count);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) minimap_drag_ = false;
    if (jump) {
        editor.SetCursorPosition(TextEditor::Coordinates(jump_line, 0));
        if (editor_window) ImGui::FocusWindow(editor_window);
    }
}

// Live lint underlines over the active editor (0.113.0): a gutter bar, a soft
// wash and a zigzag under the token, and the message on hover. Drawn on the
// parent window after the editor child so it sits over the code without
// touching the editor widget.
void App::draw_editor_diags(TextEditor& editor, const std::string& text) {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    ImGuiWindow* child = nullptr;
    for (ImGuiWindow* win : ctx->Windows) {
        if (win && win->ParentWindow == parent && win->Name && std::strstr(win->Name, "/##text_")) {
            child = win;
            break;
        }
    }
    if (!child) return;
    const Theme& theme = active_theme_;
    ImFont* font = ImGui::GetFont();
    const float font_size = ImGui::GetFontSize();
    if (!font || font_size <= 0.0f) return;
    const float row_h = ImGui::GetTextLineHeight();
    const float ch_w = font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, "#", nullptr, nullptr).x;
    if (row_h <= 0.0f || ch_w <= 0.0f) return;
    // Same line-number column width as the editor: the widest " N " label plus
    // its 10 px left margin.
    const std::string label = " " + std::to_string(std::max(1, editor.GetTotalLines())) + " ";
    const float text_start = font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, label.c_str(), nullptr, nullptr).x + 10.0f;
    std::vector<std::string> lines;
    lines.reserve(static_cast<size_t>(std::max(1, editor.GetTotalLines())));
    {
        size_t at = 0;
        while (at <= text.size()) {
            const size_t nl = text.find('\n', at);
            if (nl == std::string::npos) {
                lines.push_back(text.substr(at));
                break;
            }
            lines.push_back(text.substr(at, nl - at));
            at = nl + 1;
        }
    }
    const int tab_size = std::max(1, editor.GetTabSize());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin(child->Pos.x - child->Scroll.x + child->WindowPadding.x,
                        child->Pos.y - child->Scroll.y + child->WindowPadding.y);
    const float text_x = origin.x + text_start;
    const ImU32 ink = theme.color(ThemeField::Warning);
    std::string hover_text;
    if (!live_diag_rows_.empty()) {
        dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
        for (const fx::ProblemRow& row : live_diag_rows_) {
            const int line0 = row.line - 1;
            if (line0 < 0 || line0 >= static_cast<int>(lines.size())) continue;
            const float y = origin.y + static_cast<float>(line0) * row_h;
            if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
            const float gx = child->Pos.x + 2.0f;
            dl->AddRectFilled(ImVec2(gx, y + 4.0f), ImVec2(gx + 2.5f, y + row_h - 5.0f), ink, 1.2f);
            const std::string& line_text = lines[static_cast<size_t>(line0)];
            int byte_start = row.column;
            int byte_len = row.length;
            if (byte_len <= 0) {
                const fx::TextSpan span = fx::problem_line_span(line_text);
                byte_start = span.start;
                byte_len = span.length;
            }
            if (byte_len > 0 && byte_start >= 0) {
                const int col_start = fx::problem_visual_column(line_text, byte_start, tab_size);
                const int col_end = fx::problem_visual_column(line_text, byte_start + byte_len, tab_size);
                float x0 = text_x + static_cast<float>(col_start) * ch_w;
                float x1 = text_x + static_cast<float>(std::max(col_end, col_start + 1)) * ch_w;
                x0 = std::max(x0, child->ClipRect.Min.x + 2.0f);
                x1 = std::min(x1, child->ClipRect.Max.x - 4.0f);
                if (x1 > x0) {
                    dl->AddRectFilled(ImVec2(x0, y + 2.0f), ImVec2(x1, y + row_h - 3.0f),
                                      with_alpha(ink, 0.10f), 2.0f);
                    const float y_wave = y + row_h - 3.5f;
                    float prev_x = x0;
                    float prev_y = y_wave;
                    int step = 0;
                    for (float px = x0 + 2.0f; px <= x1 + 0.01f; px += 2.0f) {
                        const float py = y_wave + ((step % 2 == 0) ? -1.4f : 1.2f);
                        dl->AddLine(ImVec2(prev_x, prev_y), ImVec2(px, py), ink, 1.1f);
                        prev_x = px;
                        prev_y = py;
                        ++step;
                    }
                    if (prev_x < x1) dl->AddLine(ImVec2(prev_x, prev_y), ImVec2(x1, y_wave), ink, 1.1f);
                }
            }
            if (hover_text.empty()) {
                const ImVec2 rmin(child->Pos.x, y);
                const ImVec2 rmax(child->Pos.x + std::max(40.0f, child->Size.x - 16.0f), y + row_h);
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                if (mouse.x >= rmin.x && mouse.x <= rmax.x && mouse.y >= rmin.y && mouse.y <= rmax.y) {
                    hover_text = "line " + std::to_string(row.line) + ": " + row.text;
                }
            }
        }
        dl->PopClipRect();
    }
    // Indent guides (0.121.0): faint vertical lines in the leading whitespace
    // of every indented line, one per indent level.
    if (indent_guides_) {
        const std::vector<guides::LineGuide> rows = guides::for_text(text, tab_size, tab_size);
        if (!rows.empty()) {
            dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
            const ImU32 guide_ink = with_alpha(theme.color(ThemeField::TextFaint), 0.38f);
            for (const guides::LineGuide& row : rows) {
                if (row.line < 0 || row.line >= static_cast<int>(lines.size())) continue;
                const float y = origin.y + static_cast<float>(row.line) * row_h;
                if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
                for (int level = 0; level < row.columns; ++level) {
                    const float x = text_x + (static_cast<float>(level * tab_size) + 0.5f) * ch_w;
                    dl->AddLine(ImVec2(x, y), ImVec2(x, y + row_h), guide_ink, 1.0f);
                }
            }
            dl->PopClipRect();
        }
    }
    // Occurrence highlight (0.123.0): every use of the symbol under the cursor
    // gets a soft accent wash, like the editor highlight in VS Code.
    if (occurrence_highlight_) {
        const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
        size_t hash = static_cast<size_t>(1469598103934665603ull);
        for (unsigned char c : text) {
            hash ^= c;
            hash *= static_cast<size_t>(1099511628211ull);
        }
        if (hash != occurrence_hash_ || cursor != occurrence_cursor_) {
            occurrence_hash_ = hash;
            occurrence_cursor_ = cursor;
            occurrence_cache_ = occurrences::at(text, cursor);
        }
        if (!occurrence_cache_.empty()) {
            dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
            const ImU32 wash = with_alpha(theme.color(ThemeField::Accent), 0.16f);
            for (const occurrences::Span& span : occurrence_cache_) {
                const int line0 = span.line - 1;
                if (line0 < 0 || line0 >= static_cast<int>(lines.size())) continue;
                const float y = origin.y + static_cast<float>(line0) * row_h;
                if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
                const int c0 = fx::problem_visual_column(lines[static_cast<size_t>(line0)],
                                                         span.column, tab_size);
                const int c1 = fx::problem_visual_column(lines[static_cast<size_t>(line0)],
                                                         span.column + span.length, tab_size);
                const float x0 = text_x + static_cast<float>(c0) * ch_w;
                const float x1 = text_x + static_cast<float>(std::max(c1, c0 + 1)) * ch_w;
                dl->AddRectFilled(ImVec2(x0 - 1.0f, y + 1.0f), ImVec2(x1 + 1.0f, y + row_h - 1.0f),
                                  wash, 3.0f);
            }
            dl->PopClipRect();
        }
    }
    // Matching bracket highlight (0.121.0): the bracket at the cursor and its
    // partner get a soft accent box; a bracket with no partner gets a warning
    // box so an unbalanced pair stands out.
    {
        const size_t cursor = offset_for_coordinates(text, editor.GetCursorPosition());
        const brackets::Highlight hl = brackets::highlight(text, cursor);
        if (hl.found) {
            dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
            const ImU32 box = hl.matched ? theme.color(ThemeField::Accent) : theme.color(ThemeField::Warning);
            const size_t offsets[2] = {hl.from, hl.to};
            const int count = hl.matched && hl.to != hl.from ? 2 : 1;
            for (int i = 0; i < count; ++i) {
                const TextEditor::Coordinates at = coordinates_for_offset(text, offsets[i]);
                const int line0 = at.mLine;
                if (line0 < 0 || line0 >= static_cast<int>(lines.size())) continue;
                const float y = origin.y + static_cast<float>(line0) * row_h;
                if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
                const int visual = fx::problem_visual_column(lines[static_cast<size_t>(line0)],
                                                             at.mColumn, tab_size);
                const float x = text_x + static_cast<float>(visual) * ch_w;
                dl->AddRectFilled(ImVec2(x, y + 1.0f), ImVec2(x + ch_w, y + row_h - 1.0f),
                                  with_alpha(box, 0.22f), 2.0f);
                dl->AddRect(ImVec2(x, y + 1.0f), ImVec2(x + ch_w, y + row_h - 1.0f),
                            with_alpha(box, 0.85f), 2.0f, 0, 1.2f);
            }
            dl->PopClipRect();
        }
    }
    // Require links (0.122.0): a thin underline under every require("...")
    // string; accent when the target file exists, warning when it is missing.
    {
        const int active = tabs_.active_index();
        const std::string file =
            active >= 0 && active < static_cast<int>(tabs_.count())
                ? workspace_relative_path(tabs_.items()[static_cast<size_t>(active)].path)
                : std::string();
        refresh_require_links_cache(text, file);
        if (!require_links_cache_.empty()) {
            dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
            for (const reqlinks::Link& link : require_links_cache_) {
                const TextEditor::Coordinates a = coordinates_for_offset(text, link.start);
                const TextEditor::Coordinates b = coordinates_for_offset(text, link.end);
                if (a.mLine != b.mLine) continue;
                const int line0 = a.mLine;
                if (line0 < 0 || line0 >= static_cast<int>(lines.size())) continue;
                const float y = origin.y + static_cast<float>(line0) * row_h;
                if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
                const int c0 = fx::problem_visual_column(lines[static_cast<size_t>(line0)],
                                                         a.mColumn, tab_size);
                const int c1 = fx::problem_visual_column(lines[static_cast<size_t>(line0)],
                                                         b.mColumn, tab_size);
                const float x0 = text_x + static_cast<float>(c0) * ch_w;
                const float x1 = text_x + static_cast<float>(std::max(c1, c0 + 1)) * ch_w;
                const ImU32 link_ink = link.exists ? with_alpha(theme.color(ThemeField::Accent), 0.75f)
                                                   : with_alpha(theme.color(ThemeField::Warning), 0.65f);
                dl->AddLine(ImVec2(x0, y + row_h - 2.0f), ImVec2(x1, y + row_h - 2.0f), link_ink, 1.4f);
            }
            dl->PopClipRect();
        }
    }
    // Inlay hints (0.119.0): the inferred type after local declarations that
    // have no type annotation, drawn in a faint color after the code.
    if (inlay_hints_) {
        size_t hash = static_cast<size_t>(1469598103934665603ull);
        for (unsigned char c : text) {
            hash ^= c;
            hash *= static_cast<size_t>(1099511628211ull);
        }
        if (hash != inlay_hash_) {
            inlay_hash_ = hash;
            inlay_cache_ = inlay::hints_for(text);
        }
        if (!inlay_cache_.empty()) {
            dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
            const ImU32 hint_ink = theme.color(ThemeField::TextFaint);
            for (const inlay::Hint& hint : inlay_cache_) {
                const int line0 = hint.line - 1;
                if (line0 < 0 || line0 >= static_cast<int>(lines.size())) continue;
                const float y = origin.y + static_cast<float>(line0) * row_h;
                if (y + row_h < child->ClipRect.Min.y || y > child->ClipRect.Max.y) continue;
                const int visual =
                    fx::problem_visual_column(lines[static_cast<size_t>(line0)], hint.column, tab_size);
                const float x = text_x + static_cast<float>(visual) * ch_w + 6.0f;
                dl->AddText(ImVec2(x, y), hint_ink, hint.text.c_str());
            }
            dl->PopClipRect();
        }
    }
    // 0.116.0: hover info for the symbol under the mouse: kind, name, line,
    // declaration preview and doc comment. The render capture forces the
    // offset and moves the mouse onto the symbol so the tooltip sits there.
    if (hover_text.empty()) {
        size_t offset = 0;
        bool have = false;
        if (hover_force_offset_ >= 0) {
            offset = static_cast<size_t>(hover_force_offset_);
            have = true;
            int line0 = 0;
            size_t line_start = 0;
            for (size_t k = 0; k < offset && k < text.size(); ++k) {
                if (text[k] == '\n') {
                    ++line0;
                    line_start = k + 1;
                }
            }
            const size_t line_end = text.find('\n', line_start);
            const std::string line_text =
                text.substr(line_start, (line_end == std::string::npos ? text.size() : line_end) - line_start);
            const int visual = fx::problem_visual_column(line_text, static_cast<int>(offset - line_start), tab_size);
            ImGui::GetIO().MousePos = ImVec2(text_x + (static_cast<float>(visual) + 0.5f) * ch_w,
                                             origin.y + (static_cast<float>(line0) + 0.5f) * row_h);
        } else {
            if (!render_mode_ && editor_offset_at_mouse(editor, text, offset)) have = true;
        }
        if (have) {
            size_t hash = static_cast<size_t>(1469598103934665603ull);
            for (unsigned char c : text) {
                hash ^= c;
                hash *= static_cast<size_t>(1099511628211ull);
            }
            if (hash != hover_hash_ || offset != hover_offset_) {
                hover_hash_ = hash;
                hover_offset_ = offset;
                hover_cache_ = symbols::hover_text(text, offset);
                if (hover_cache_.empty()) hover_cache_ = api_hover_text(text, offset);
            }
            hover_text = hover_cache_;
        }
    }
    if (!hover_text.empty() && !any_modal_open()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(hover_text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

// --render: minimap on the right of a long script, scrolled to the middle so
// the viewport box sits in the center of the map.
void App::preview_minimap() {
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
    hub_open_ = false;
    explorer_open_ = false;
    problems_open_ = false;
    env_open_ = false;
    diag_open_ = false;
    log_open_ = false;
    updates_open_ = false;
    settings_open_ = false;
    shortcuts_open_ = false;
    tips_open_ = false;
    theme_panel_open_ = false;
    focus_mode_ = false;
    editor_focused_ = false;
    clear_session_banner();
    minimap_ = true;
    const int active = tabs_.active_index();
    if (active < 0 || active >= static_cast<int>(editors_.size())) return;
    TextEditor& editor = editor_at(active);
    std::string script;
    for (int i = 1; i <= 12; ++i) {
        script += "local function step" + std::to_string(i) + "(value)\n";
        script += "    if value > " + std::to_string(i * 10) + " then\n";
        script += "        print(\"step " + std::to_string(i) + "\", value)\n";
        script += "    else\n";
        script += "        value = value + " + std::to_string(i) + "\n";
        script += "    end\n";
        script += "    return value\n";
        script += "end\n\n";
    }
    script += "-- run every step in order\n";
    script += "local total = 0\n";
    script += "for i = 1, 12 do\n";
    script += "    total = total + step1(i)\n";
    script += "end\n";
    script += "print(\"total\", total)\n";
    editor.SetText(script);
    editor.SetCursorPosition(TextEditor::Coordinates(52, 0));
    sync_active_tab();
    toasts_.clear();
}

// Signature help (0.118.0): while the cursor is inside a call, a small popup
// under the line shows the callee signature with the active parameter in the
// accent colour. Drawn on the parent window after the editor child so it sits
// over the code without touching the editor widget.
void App::draw_signature_help(TextEditor& editor, const std::string& text) {
    if (!signature_help_ && sig_force_offset_ < 0) return;
    if (any_modal_open() || complete_open_) return;
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;
    ImGuiWindow* parent = ImGui::GetCurrentWindow();
    ImGuiWindow* child = nullptr;
    for (ImGuiWindow* win : ctx->Windows) {
        if (win && win->ParentWindow == parent && win->Name && std::strstr(win->Name, "/##text_")) {
            child = win;
            break;
        }
    }
    if (!child) return;
    size_t offset = 0;
    if (sig_force_offset_ >= 0) {
        offset = static_cast<size_t>(sig_force_offset_);
    } else {
        if (!editor_focused_ || render_mode_) return;
        offset = offset_for_coordinates(text, editor.GetCursorPosition());
    }
    size_t hash = static_cast<size_t>(1469598103934665603ull);
    for (unsigned char c : text) {
        hash ^= c;
        hash *= static_cast<size_t>(1099511628211ull);
    }
    if (hash != sig_hash_ || offset != sig_offset_) {
        sig_hash_ = hash;
        sig_offset_ = offset;
        sig_cache_ = sighelp::signature_at(text, offset);
    }
    const sighelp::Result& sig = sig_cache_;
    if (!sig.ok) return;
    const Theme& theme = active_theme_;
    ImFont* font = ImGui::GetFont();
    const float font_size = ImGui::GetFontSize();
    if (!font || font_size <= 0.0f) return;
    const float row_h = ImGui::GetTextLineHeight();
    const float ch_w = font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, "#", nullptr, nullptr).x;
    if (row_h <= 0.0f || ch_w <= 0.0f) return;
    const std::string label = " " + std::to_string(std::max(1, editor.GetTotalLines())) + " ";
    const float text_start =
        font->CalcTextSizeA(font_size, 1.0e9f, -1.0f, label.c_str(), nullptr, nullptr).x + 10.0f;
    const int tab_size = std::max(1, editor.GetTabSize());
    const ImVec2 origin(child->Pos.x - child->Scroll.x + child->WindowPadding.x,
                        child->Pos.y - child->Scroll.y + child->WindowPadding.y);
    const float text_x = origin.x + text_start;
    int line0 = 0;
    size_t line_start = 0;
    for (size_t k = 0; k < offset && k < text.size(); ++k) {
        if (text[k] == '\n') {
            ++line0;
            line_start = k + 1;
        }
    }
    const size_t line_end = text.find('\n', line_start);
    const std::string line_text =
        text.substr(line_start, (line_end == std::string::npos ? text.size() : line_end) - line_start);
    const int visual =
        fx::problem_visual_column(line_text, static_cast<int>(offset - line_start), tab_size);
    struct Piece {
        std::string text;
        ImU32 ink;
    };
    std::vector<Piece> pieces;
    pieces.push_back({sig.name + "(", theme.color(ThemeField::Text)});
    for (size_t i = 0; i < sig.params.size(); ++i) {
        if (i > 0) pieces.push_back({", ", theme.color(ThemeField::TextFaint)});
        const bool active = static_cast<int>(i) == sig.active;
        pieces.push_back({sig.params[i],
                          active ? theme.color(ThemeField::Accent) : theme.color(ThemeField::TextDim)});
    }
    pieces.push_back({")", theme.color(ThemeField::Text)});
    if (!sig.returns.empty()) {
        pieces.push_back({": " + sig.returns, theme.color(ThemeField::TextFaint)});
    }
    float content_w = 0.0f;
    for (const Piece& piece : pieces) content_w += ImGui::CalcTextSize(piece.text.c_str()).x;
    const float pad_x = 10.0f;
    const float box_w =
        std::min(content_w + pad_x * 2.0f + 4.0f, std::max(80.0f, child->Size.x - 16.0f));
    const float box_h = row_h + 8.0f;
    float x = text_x + static_cast<float>(visual) * ch_w;
    x = std::max(child->Pos.x + 6.0f, std::min(x, child->Pos.x + child->Size.x - box_w - 6.0f));
    float y = origin.y + static_cast<float>(line0 + 1) * row_h + 4.0f;
    if (y + box_h > child->Pos.y + child->Size.y - 4.0f) {
        y = origin.y + static_cast<float>(line0) * row_h - box_h - 4.0f;
    }
    y = std::max(child->Pos.y + 4.0f, y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(child->ClipRect.Min, child->ClipRect.Max, true);
    const ImVec2 p0(x, y);
    const ImVec2 p1(x + box_w, y + box_h);
    dl->AddRectFilled(p0, p1, with_alpha(theme.color(ThemeField::Surface), 0.98f), 6.0f);
    dl->AddRect(p0, p1, with_alpha(theme.color(ThemeField::BorderStrong), 0.9f), 6.0f, 0, 1.0f);
    dl->AddRectFilled(ImVec2(p0.x + 3.0f, p0.y + 4.0f), ImVec2(p0.x + 5.5f, p1.y - 4.0f),
                      theme.color(ThemeField::Accent), 1.2f);
    float tx = p0.x + pad_x + 2.0f;
    const float ty = p0.y + 4.0f;
    dl->PushClipRect(ImVec2(p0.x + 4.0f, p0.y), ImVec2(p1.x - 4.0f, p1.y), true);
    for (const Piece& piece : pieces) {
        dl->AddText(ImVec2(tx, ty), piece.ink, piece.text.c_str());
        tx += ImGui::CalcTextSize(piece.text.c_str()).x;
    }
    dl->PopClipRect();
    dl->PopClipRect();
}

// --render: signature help over a local function call with the third
// parameter active (0.118.0).
void App::preview_signature() {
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
    sig_force_offset_ = -1;
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        const std::string script =
            "local function give_item(player, itemName, amount)\n"
            "    print(player.Name, itemName, amount)\n"
            "end\n"
            "\n"
            "local player = game:GetService(\"Players\").LocalPlayer\n"
            "give_item(player, \"coins\", 10)\n";
        editor.SetText(script);
        tabs_.items()[static_cast<size_t>(index)].name = "shop.lua";
        sync_active_tab();
        const size_t at = script.find("10)");
        if (at != std::string::npos) {
            sig_force_offset_ = static_cast<int>(at);
            int line = 0;
            size_t ls = 0;
            for (size_t k = 0; k < at; ++k) {
                if (script[k] == '\n') {
                    ++line;
                    ls = k + 1;
                }
            }
            editor.SetCursorPosition(
                TextEditor::Coordinates(line, static_cast<int>(at - ls)));
        }
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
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

// --render: signature help over a Roblox API call, with the return type
// (0.118.0).
void App::preview_signature_api() {
    preview_signature();
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        const std::string script =
            "local Players = game:GetService(\"Players\")\n"
            "local list = Players:GetPlayers()\n"
            "local first = Players:GetPlayerByUserId(1)\n"
            "print(list, first)\n";
        editor.SetText(script);
        tabs_.items()[static_cast<size_t>(index)].name = "players.lua";
        sync_active_tab();
        const size_t at = script.find("1)");
        if (at != std::string::npos) {
            sig_force_offset_ = static_cast<int>(at);
            int line = 0;
            size_t ls = 0;
            for (size_t k = 0; k < at; ++k) {
                if (script[k] == '\n') {
                    ++line;
                    ls = k + 1;
                }
            }
            editor.SetCursorPosition(
                TextEditor::Coordinates(line, static_cast<int>(at - ls)));
        }
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
    }
    toasts_.clear();
}

// --render: the problems view with the 0.118.0 lints and the two new quick
// fixes (0.118.0).
void App::preview_lints2() {
    format_preview_open_ = false;
    clear_session_banner();
    close_confirm_active_ = false;
    env_open_ = false;
    diag_open_ = false;
    hub_open_ = false;
    explorer_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    problems_filter_ = 0;
    problems_query_[0] = '\0';
    problems_cursor_ = -1;
    while (tabs_.count() > 1) {
        const int active = tabs_.active_index();
        close_tab(active == 0 ? 1 : 0);
    }
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local score = 1\n"
            "local bonus\n"
            "local pick = score and false or bonus\n"
            "if score == 1 then\n"
            "    print(\"one\")\n"
            "elseif score == 1 then\n"
            "    print(\"again\")\n"
            "end\n"
            "local cfg = { a = 1, a = 2 }\n"
            "local part = Instance.new(\"Partt\")\n"
            "local ok = ypcall(function() return part end)\n"
            "print(pick, cfg, ok, bonus)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(2, 4));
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

// --render: inlay hints after local declarations without a type (0.119.0).
void App::preview_inlay() {
    preview_signature();
    while (tabs_.count() > 1) {
        const int active = tabs_.active_index();
        close_tab(active == 0 ? 1 : 0);
    }
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        const std::string script =
            "local Players = game:GetService(\"Players\")\n"
            "local player = Players.LocalPlayer\n"
            "local part = Instance.new(\"Part\")\n"
            "local camera = workspace.CurrentCamera\n"
            "local count: number = 3\n"
            "print(player, part, camera, count)\n";
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "hints.lua";
        sync_active_tab();
    }
    inlay_hints_ = true;
    toasts_.clear();
}

// --render: the problems view with the 0.119.0 lints and the two new quick
// fixes (0.119.0).
void App::preview_lints3() {
    preview_lints2();
    const int index = tabs_.active_index();
    if (index >= 0 && index < static_cast<int>(editors_.size())) {
        TextEditor& editor = editor_at(index);
        editor.SetText(
            "local items = { 1, 2 }\n"
            "local function add(v)\n"
            "    table.insert(items, #items + 1, v)\n"
            "end\n"
            "local function add(v)\n"
            "    print(v)\n"
            "end\n"
            "local function pick(flag)\n"
            "    if flag then\n"
            "        return 1\n"
            "    end\n"
            "end\n"
            "print(1) print(2)\n"
            "local label = string.format(\"%z\", 1)\n"
            "print(items, add, pick, label, missing)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(2, 4));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[static_cast<size_t>(index)].name = "script.lua";
        sync_active_tab();
    }
    problems_sig_ = 0;
    problems_open_ = true;
    rebuild_problems();
    toasts_.clear();
}

// ---------------------------------------------------------------------------
// Go to type definition (0.122.0) and require links (0.122.0)

void App::goto_type_definition() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    const typedefs::TypeInfo info = typedefs::resolve(text, offset);
    if (!info.found) {
        toast("no symbol under the cursor");
        return;
    }
    if (info.type_name.empty()) {
        toast("no type found for '" + info.symbol + "'");
        return;
    }
    if (info.alias) {
        const int line = std::clamp(info.alias_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
        editor.SetCursorPosition(TextEditor::Coordinates(line, info.alias_column));
        ImGui::SetWindowFocus("##text");
        toast("type " + info.type_name + " \xc2\xb7 line " + std::to_string(info.alias_line),
              fx::ToastKind::Info, 1600);
        return;
    }
    if (info.builtin) {
        toast("type \xc2\xb7 " + info.type_name, fx::ToastKind::Info, 1600);
        return;
    }
    for (int i = 0; i < static_cast<int>(tabs_.count()) && i < static_cast<int>(editors_.size());
         ++i) {
        if (i == index) continue;
        const std::vector<typedefs::Alias> found = typedefs::aliases(editor_at(i).GetText());
        for (const typedefs::Alias& a : found) {
            if (a.name != info.type_name) continue;
            select_tab(i);
            TextEditor& other = editor_at(i);
            const int line = std::clamp(a.line - 1, 0, std::max(0, other.GetTotalLines() - 1));
            other.SetCursorPosition(TextEditor::Coordinates(line, a.column));
            ImGui::SetWindowFocus("##text");
            toast("type " + a.name + " \xc2\xb7 line " + std::to_string(a.line), fx::ToastKind::Info,
                  1600);
            return;
        }
    }
    if (roblox_api::is_class(info.type_name) || roblox_api::is_enum(info.type_name)) {
        open_type_defs(info.type_name);
        return;
    }
    toast("type \xc2\xb7 " + info.type_name, fx::ToastKind::Info, 1600);
}

void App::open_type_defs(const std::string& type_name) {
    type_defs_rows_.clear();
    type_defs_filter_.clear();
    type_defs_focus_ = true;
    type_defs_title_ = "Type definition";
    if (roblox_api::is_enum(type_name)) {
        const std::vector<std::string>& items = roblox_api::enum_items(type_name);
        for (const std::string& item : items) type_defs_rows_.push_back({"item", item, ""});
        type_defs_subtitle_ = type_name + " \xc2\xb7 enum \xc2\xb7 " + std::to_string(items.size()) +
                              (items.size() == 1 ? " item" : " items");
    } else {
        const std::vector<roblox_api::Member>& members = roblox_api::members_of(type_name);
        for (const roblox_api::Member& m : members) {
            const char* kind = m.kind == 'F' ? "function" : m.kind == 'E' ? "event" : "property";
            type_defs_rows_.push_back({kind, m.name, m.detail});
        }
        type_defs_subtitle_ = type_name + " \xc2\xb7 class \xc2\xb7 " + std::to_string(members.size()) +
                              (members.size() == 1 ? " member" : " members");
    }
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
    tab_replace_preview_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    format_preview_open_ = false;
    replace_preview_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    workspace_symbols_open_ = false;
    call_hierarchy_open_ = false;
    require_links_open_ = false;
    type_defs_open_ = true;
}

void App::draw_type_defs_modal() {
    if (!type_defs_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##type-defs", type_defs_title_.c_str(), type_defs_subtitle_.c_str(), 620.0f,
                         480.0f, &type_defs_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(avail);
    if (type_defs_focus_) {
        ImGui::SetKeyboardFocusHere();
        type_defs_focus_ = false;
    }
    ImGui::InputTextWithHint("##type-defs-filter", "filter members...", &type_defs_filter_);
    draw_focus_ring(theme, ImGui::IsItemActive());
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    ImGui::BeginChild("##type-defs-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    const std::string needle = lower_ascii(type_defs_filter_);
    int shown = 0;
    for (size_t i = 0; i < type_defs_rows_.size(); ++i) {
        const TypeDefRow& row = type_defs_rows_[i];
        if (!needle.empty()) {
            const std::string hay = lower_ascii(row.name + " " + row.kind + " " + row.detail);
            if (hay.find(needle) == std::string::npos) continue;
        }
        ++shown;
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 30.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 8.0f);
        const ImU32 kind_ink = row.kind == "function" ? theme.color(ThemeField::Accent)
                               : row.kind == "event" ? theme.color(ThemeField::Warning)
                                                     : theme.color(ThemeField::TextFaint);
        const std::string kind_shown = ellipsize_text(row.kind, 80.0f, false);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 7.0f), kind_ink, kind_shown.c_str());
        const float name_x = row_pos.x + 96.0f;
        dl->AddText(ImVec2(name_x, row_pos.y + 7.0f), theme.color(ThemeField::Text), row.name.c_str());
        if (!row.detail.empty()) {
            const float detail_x = name_x + ImGui::CalcTextSize(row.name.c_str()).x + 14.0f;
            const float max_w = row_pos.x + row_w - 12.0f - detail_x;
            if (max_w > 40.0f) {
                const std::string shown_detail = ellipsize_text(row.detail, max_w, false);
                dl->AddText(ImVec2(detail_x, row_pos.y + 7.0f), theme.color(ThemeField::TextFaint),
                            shown_detail.c_str());
            }
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 4.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    if (shown == 0) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 80.0f), row_w,
                 type_defs_rows_.empty() ? "no members" : "no members match",
                 type_defs_rows_.empty() ? "this type has no members in the API dump"
                                         : "try a shorter word");
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xc2\xb7 Alt+F12 opens the type of the symbol under the cursor");
    end_modal();
}

std::string App::workspace_relative_path(const std::string& path_utf8) const {
    if (path_utf8.empty()) return {};
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::string folder = lower_ascii(utf8(paths::join(root, L"workspace")));
    const std::string path = lower_ascii(path_utf8);
    if (folder.empty() || path.size() <= folder.size() + 1) return {};
    if (path.compare(0, folder.size(), folder) != 0) return {};
    const char sep = path[folder.size()];
    if (sep != '/' && sep != '\\') return {};
    std::string rel = path_utf8.substr(folder.size() + 1);
    for (char& c : rel) {
        if (c == '\\') c = '/';
    }
    return rel;
}

std::wstring App::workspace_script_path(const std::string& relative) {
    if (workspace_scripts_.empty()) refresh_workspace_scripts();
    const std::string lower = lower_ascii(relative);
    for (const auto& script : workspace_scripts_) {
        if (script.relative == relative || lower_ascii(script.relative) == lower) return script.path;
    }
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    return paths::join(paths::join(root, L"workspace"), wide(relative));
}

std::vector<std::string> App::workspace_relative_files() {
    std::vector<std::string> files;
    files.reserve(workspace_scripts_.size());
    for (const auto& script : workspace_scripts_) files.push_back(script.relative);
    return files;
}

void App::refresh_require_links_cache(const std::string& text, const std::string& file) {
    size_t hash = static_cast<size_t>(1469598103934665603ull);
    for (unsigned char c : text) {
        hash ^= c;
        hash *= static_cast<size_t>(1099511628211ull);
    }
    for (unsigned char c : file) {
        hash ^= c;
        hash *= static_cast<size_t>(1099511628211ull);
    }
    hash ^= workspace_scripts_.size();
    if (hash == require_links_hash_ && file == require_links_cache_file_) return;
    require_links_hash_ = hash;
    require_links_cache_file_ = file;
    require_links_cache_ = reqlinks::scan(text, file, workspace_relative_files());
}

bool App::open_require_at(size_t offset) {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) return false;
    if (workspace_scripts_.empty()) refresh_workspace_scripts();
    const EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    const std::string text = editor_at(index).GetText();
    const std::string file = workspace_relative_path(tab.path);
    refresh_require_links_cache(text, file);
    for (const reqlinks::Link& link : require_links_cache_) {
        if (offset < link.start || offset > link.end) continue;
        if (!link.exists) {
            toast("file not found: " + (link.target.empty() ? link.raw : link.target),
                  fx::ToastKind::Error);
            return true;
        }
        open_path(workspace_script_path(link.target));
        toast("opened " + link.target, fx::ToastKind::Info, 1600);
        return true;
    }
    return false;
}

void App::open_require_links() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    if (workspace_scripts_.empty()) refresh_workspace_scripts();
    const EditorTab& tab = tabs_.items()[static_cast<size_t>(index)];
    const std::string text = editor_at(index).GetText();
    require_links_file_ = workspace_relative_path(tab.path);
    require_links_rows_ = reqlinks::scan(text, require_links_file_, workspace_relative_files());
    if (require_links_rows_.empty()) {
        toast("no require(\"...\") calls in this tab");
        return;
    }
    size_t found = 0;
    for (const reqlinks::Link& link : require_links_rows_) {
        if (link.exists) ++found;
    }
    const std::string name = require_links_file_.empty() ? tab.name : require_links_file_;
    require_links_subtitle_ = name + " \xc2\xb7 " + std::to_string(require_links_rows_.size()) +
                              (require_links_rows_.size() == 1 ? " link \xc2\xb7 " : " links \xc2\xb7 ") +
                              std::to_string(found) + " found";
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
    tab_replace_preview_open_ = false;
    presets_open_ = false;
    history_open_ = false;
    stats_open_ = false;
    colors_open_ = false;
    encoding_open_ = false;
    format_preview_open_ = false;
    replace_preview_open_ = false;
    references_open_ = false;
    symbol_rename_open_ = false;
    workspace_symbols_open_ = false;
    call_hierarchy_open_ = false;
    type_defs_open_ = false;
    require_links_open_ = true;
}

void App::draw_require_links_modal() {
    if (!require_links_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##require-links", "Require links", require_links_subtitle_.c_str(), 620.0f,
                         460.0f, &require_links_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    int open_index = -1;
    ImGui::BeginChild("##require-links-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (require_links_rows_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no require links",
                 "write require(\"./module\") to link a file");
    }
    for (size_t i = 0; i < require_links_rows_.size(); ++i) {
        const reqlinks::Link& link = require_links_rows_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 34.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 8.0f);
        const std::string where = std::to_string(link.line) + ":" + std::to_string(link.column + 1);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 9.0f), theme.color(ThemeField::TextFaint),
                    where.c_str());
        const std::string raw = "\"" + link.raw + "\"";
        dl->AddText(ImVec2(row_pos.x + 76.0f, row_pos.y + 9.0f), theme.color(ThemeField::Text),
                    raw.c_str());
        const float raw_w = ImGui::CalcTextSize(raw.c_str()).x;
        const float arrow_x = row_pos.x + 76.0f + raw_w + 12.0f;
        dl->AddText(ImVec2(arrow_x, row_pos.y + 9.0f), theme.color(ThemeField::TextFaint), "→");
        const std::string target =
            link.exists ? link.target
                        : (link.target.empty() ? std::string("unknown path")
                                               : link.target + " (not found)");
        const float target_x = arrow_x + 26.0f;
        const float max_w = row_pos.x + row_w - 12.0f - target_x;
        if (max_w > 40.0f) {
            const std::string shown = ellipsize_text(target, max_w, true);
            dl->AddText(ImVec2(target_x, row_pos.y + 9.0f),
                        link.exists ? theme.color(ThemeField::Accent)
                                    : theme.color(ThemeField::Warning),
                        shown.c_str());
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##require-link-row", ImVec2(row_w, row_h));
        if (ImGui::IsItemClicked()) open_index = static_cast<int>(i);
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("%s", link.exists ? "open the file" : "file not found");
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xc2\xb7 click a link to open the file \xc2\xb7 Ctrl+Click a require string in the editor");
    end_modal();
    if (open_index >= 0 && open_index < static_cast<int>(require_links_rows_.size())) {
        const reqlinks::Link link = require_links_rows_[static_cast<size_t>(open_index)];
        if (!link.exists) {
            toast("file not found: " + (link.target.empty() ? link.raw : link.target),
                  fx::ToastKind::Error);
        } else {
            require_links_open_ = false;
            open_path(workspace_script_path(link.target));
            toast("opened " + link.target, fx::ToastKind::Info, 1600);
        }
    }
}

// TODOs (0.123.0): TODO, FIXME, HACK, NOTE, BUG and XXX comments in the open
// tabs or the workspace files.
std::vector<cae::search::Source> App::todo_sources() {
    std::vector<search::Source> sources;
    if (todos_workspace_) {
        if (!tab_search_files_loaded_) load_workspace_search_files();
        sources.reserve(tab_search_files_.size());
        for (const auto& file : tab_search_files_) sources.push_back({file.name, file.text});
        return sources;
    }
    const int count = std::min<int>(static_cast<int>(tabs_.items().size()),
                                    static_cast<int>(editors_.size()));
    sources.reserve(static_cast<size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        const EditorTab& tab = tabs_.items()[static_cast<size_t>(i)];
        sources.push_back({tab.name, editor_at(i).GetText()});
    }
    return sources;
}

void App::refresh_todos() {
    todos_all_.clear();
    const std::vector<search::Source> sources = todo_sources();
    for (const search::Source& source : sources) {
        const std::vector<todos::Item> found = todos::scan(source.text, source.name);
        for (const todos::Item& item : found) {
            if (todos_all_.size() >= todos::kMaxItems) break;
            todos_all_.push_back(item);
        }
        if (todos_all_.size() >= todos::kMaxItems) break;
    }
    todos_rows_ = todos::filter(todos_all_, todos_query_);
    todos_status_ = todos::summarize(todos_rows_, sources.size());
    if (todos_selected_ >= static_cast<int>(todos_rows_.size())) {
        todos_selected_ = std::max(0, static_cast<int>(todos_rows_.size()) - 1);
    }
}

void App::open_todos() {
    sync_active_tab();
    todos_open_ = true;
    todos_workspace_ = false;
    todos_focus_ = true;
    todos_query_.clear();
    todos_selected_ = 0;
    refresh_todos();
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
}

void App::jump_to_todo(int index) {
    if (index < 0 || index >= static_cast<int>(todos_rows_.size())) return;
    const todos::Item item = todos_rows_[static_cast<size_t>(index)];
    todos_open_ = false;
    if (todos_workspace_) {
        const std::wstring path = workspace_script_path(item.file);
        open_path(path);
        const int open = tabs_.find_path(utf8(path));
        if (open < 0 || open >= static_cast<int>(editors_.size())) return;
        select_tab(open);
        editor_at(open).SetCursorPosition(TextEditor::Coordinates(item.line - 1, item.column));
        toast(item.file + ":" + std::to_string(item.line));
        return;
    }
    int target = -1;
    for (size_t i = 0; i < tabs_.count(); ++i) {
        if (tabs_.items()[i].name == item.file) {
            target = static_cast<int>(i);
            break;
        }
    }
    if (target < 0 || target >= static_cast<int>(editors_.size())) return;
    select_tab(target);
    editor_at(target).SetCursorPosition(TextEditor::Coordinates(item.line - 1, item.column));
    toast(item.file + ":" + std::to_string(item.line));
}

void App::draw_todos_modal() {
    if (!todos_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##todos", "Todos", todos_status_.c_str(), 620.0f, 460.0f, &todos_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    if (ui_button(theme, "##todos-scope-tabs", "open tabs", 104.0f, 26.0f,
                  todos_workspace_ ? 0 : 4, false, reduce_motion_)) {
        if (todos_workspace_) {
            todos_workspace_ = false;
            todos_selected_ = 0;
            refresh_todos();
        }
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ui_button(theme, "##todos-scope-workspace", "workspace files", 132.0f, 26.0f,
                  todos_workspace_ ? 4 : 0, false, reduce_motion_)) {
        if (!todos_workspace_) {
            todos_workspace_ = true;
            tab_search_files_loaded_ = false;
            todos_selected_ = 0;
            refresh_todos();
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("every .lua and .luau file in the workspace folder");
    ImGui::Dummy(ImVec2(avail, 2.0f));
    ImGui::SetNextItemWidth(avail);
    if (todos_focus_) {
        ImGui::SetKeyboardFocusHere();
        todos_focus_ = false;
    }
    if (ImGui::InputTextWithHint("##todos-filter", "filter by tag, file or text...", &todos_query_)) {
        todos_rows_ = todos::filter(todos_all_, todos_query_);
        todos_status_ = todos::summarize(todos_rows_, 0);
        todos_selected_ = 0;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) && !todos_rows_.empty()) {
        todos_selected_ = (todos_selected_ + 1) % static_cast<int>(todos_rows_.size());
    } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) && !todos_rows_.empty()) {
        todos_selected_ = (todos_selected_ + static_cast<int>(todos_rows_.size()) - 1) %
                          static_cast<int>(todos_rows_.size());
    } else if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) &&
               !todos_rows_.empty()) {
        jump_to_todo(todos_selected_);
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    int jump_index = -1;
    ImGui::BeginChild("##todos-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    if (todos_rows_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w,
                 todos_all_.empty() ? "no todos" : "no matches",
                 todos_all_.empty() ? "write -- TODO: something to do in a comment"
                                    : "try a shorter filter");
    }
    for (size_t i = 0; i < todos_rows_.size(); ++i) {
        const todos::Item& item = todos_rows_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 34.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool selected = static_cast<int>(i) == todos_selected_;
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          selected ? with_alpha(theme.color(ThemeField::Accent), 0.14f)
                                   : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f),
                          8.0f);
        if (selected) {
            dl->AddRectFilled(ImVec2(row_pos.x, row_pos.y + 6.0f),
                              ImVec2(row_pos.x + 3.0f, row_pos.y + row_h - 6.0f),
                              theme.color(ThemeField::Accent), 1.5f);
        }
        const ImU32 tag_ink = item.tag == "FIXME" || item.tag == "BUG"
                                  ? theme.color(ThemeField::Warning)
                                  : item.tag == "TODO" ? theme.color(ThemeField::Accent)
                                                       : theme.color(ThemeField::TextDim);
        dl->AddText(ImVec2(row_pos.x + 12.0f, row_pos.y + 9.0f), tag_ink, item.tag.c_str());
        const std::string where = item.file + ":" + std::to_string(item.line);
        const float where_x = row_pos.x + 76.0f;
        const float where_w = ImGui::CalcTextSize(where.c_str()).x;
        dl->AddText(ImVec2(where_x, row_pos.y + 9.0f), theme.color(ThemeField::TextFaint),
                    where.c_str());
        const float text_x = where_x + where_w + 14.0f;
        const float max_w = row_pos.x + row_w - 12.0f - text_x;
        if (max_w > 40.0f) {
            const std::string shown = ellipsize_text(item.text, max_w, false);
            dl->AddText(ImVec2(text_x, row_pos.y + 9.0f), theme.color(ThemeField::Text),
                        shown.c_str());
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##todo-row", ImVec2(row_w, row_h));
        if (ImGui::IsItemClicked()) {
            todos_selected_ = static_cast<int>(i);
            jump_index = static_cast<int>(i);
        }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xc2\xb7 click a row to jump \xc2\xb7 TODO, FIXME, HACK, NOTE, BUG and XXX comments");
    end_modal();
    if (jump_index >= 0) jump_to_todo(jump_index);
}

// Workspace symbols (0.120.0): every function, method, local and for loop
// name from the open tabs, searched from one box.
void App::open_workspace_symbols() {
    sync_active_tab();
    std::vector<wsym::TabText> tabs;
    tabs.reserve(static_cast<size_t>(tabs_.count()));
    for (size_t i = 0; i < tabs_.count(); ++i) {
        tabs.push_back({tabs_.items()[i].name, tabs_.items()[i].text});
    }
    workspace_symbols_all_ = wsym::collect(tabs);
    workspace_symbols_query_[0] = '\0';
    workspace_symbols_rows_ = wsym::filter(workspace_symbols_all_, "");
    workspace_symbols_status_ = wsym::status_line(workspace_symbols_rows_.size(),
                                                  workspace_symbols_all_.size(), tabs.size());
    workspace_symbols_cursor_ = workspace_symbols_rows_.empty() ? -1 : 0;
    workspace_symbols_focus_ = true;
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
    workspace_symbols_open_ = true;
}

void App::draw_workspace_symbols_modal() {
    if (!workspace_symbols_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##workspace-symbols", "Workspace symbols",
                         workspace_symbols_status_.c_str(), 620.0f, 480.0f,
                         &workspace_symbols_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(avail);
    if (workspace_symbols_focus_) {
        ImGui::SetKeyboardFocusHere();
        workspace_symbols_focus_ = false;
    }
    if (ImGui::InputTextWithHint("##wsym-query", "search functions, locals and for names...",
                                 workspace_symbols_query_, sizeof(workspace_symbols_query_))) {
        workspace_symbols_rows_ = wsym::filter(workspace_symbols_all_, workspace_symbols_query_);
        workspace_symbols_status_ = wsym::status_line(
            workspace_symbols_rows_.size(), workspace_symbols_all_.size(),
            static_cast<size_t>(tabs_.count()));
        workspace_symbols_cursor_ = workspace_symbols_rows_.empty() ? -1 : 0;
    }
    draw_focus_ring(theme, ImGui::IsItemActive());
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                       ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    const bool up = ImGui::IsKeyPressed(ImGuiKey_UpArrow, false);
    const bool down = ImGui::IsKeyPressed(ImGuiKey_DownArrow, false);
    if (up && !workspace_symbols_rows_.empty()) {
        workspace_symbols_cursor_ =
            workspace_symbols_cursor_ <= 0
                ? static_cast<int>(workspace_symbols_rows_.size()) - 1
                : workspace_symbols_cursor_ - 1;
    }
    if (down && !workspace_symbols_rows_.empty()) {
        workspace_symbols_cursor_ =
            (workspace_symbols_cursor_ + 1) % static_cast<int>(workspace_symbols_rows_.size());
    }
    ImGui::Dummy(ImVec2(avail, 4.0f));
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    int jump_tab = -1;
    int jump_line = 0;
    int jump_column = 0;
    ImGui::BeginChild("##wsym-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (workspace_symbols_rows_.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 90.0f), row_w, "no symbols match",
                 "try another name or open more tabs");
    }
    for (size_t i = 0; i < workspace_symbols_rows_.size(); ++i) {
        const wsym::Symbol& sym = workspace_symbols_rows_[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 38.0f;
        const bool selected = static_cast<int>(i) == workspace_symbols_cursor_;
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          selected ? with_alpha(theme.color(ThemeField::Accent), 0.16f)
                                   : with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f),
                          10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    selected ? with_alpha(theme.color(ThemeField::Accent), 0.7f)
                             : with_alpha(theme.color(ThemeField::Border), 0.8f),
                    10.0f);
        const bool is_fn = sym.kind != "local" && sym.kind != "for";
        dl->AddCircleFilled(ImVec2(row_pos.x + 14.0f, row_pos.y + 19.0f), 3.4f,
                            is_fn ? theme.color(ThemeField::Accent)
                                  : theme.color(ThemeField::TextFaint),
                            12);
        const std::string tab_name =
            sym.tab >= 0 && sym.tab < static_cast<int>(tabs_.count())
                ? tabs_.items()[static_cast<size_t>(sym.tab)].name
                : std::string("?");
        const std::string where = tab_name + " \xc2\xb7 " + sym.kind + " \xc2\xb7 line " +
                                  std::to_string(sym.line);
        const float loc_w = 190.0f;
        const std::string shown_where = ellipsize_text(where, loc_w - 6.0f, false);
        dl->AddText(ImVec2(row_pos.x + 26.0f, row_pos.y + 10.0f),
                    theme.color(ThemeField::TextDim), shown_where.c_str());
        const float text_x = row_pos.x + 26.0f + loc_w;
        const float text_max = row_pos.x + row_w - 12.0f - text_x;
        if (text_max > 40.0f) {
            const std::string shown = ellipsize_text(sym.name + "  " + sym.preview, text_max, false);
            dl->AddText(ImVec2(text_x, row_pos.y + 10.0f), theme.color(ThemeField::Text),
                        shown.c_str());
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##wsym-row", ImVec2(row_w, row_h));
        if (ImGui::IsItemClicked()) {
            workspace_symbols_cursor_ = static_cast<int>(i);
            jump_tab = sym.tab;
            jump_line = sym.line;
            jump_column = sym.column;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("jump to %s line %d", tab_name.c_str(), sym.line);
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (enter && workspace_symbols_cursor_ >= 0 &&
        workspace_symbols_cursor_ < static_cast<int>(workspace_symbols_rows_.size())) {
        const wsym::Symbol& sym = workspace_symbols_rows_[static_cast<size_t>(workspace_symbols_cursor_)];
        jump_tab = sym.tab;
        jump_line = sym.line;
        jump_column = sym.column;
    }
    modal_footer_hint(theme, "Esc closes \xc2\xb7 Up/Down move \xc2\xb7 Enter jumps \xc2\xb7 Ctrl+Shift+P opens this list");
    end_modal();
    if (jump_tab >= 0 && jump_line > 0 && jump_tab < static_cast<int>(tabs_.count())) {
        workspace_symbols_open_ = false;
        select_tab(jump_tab);
        if (jump_tab < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(jump_tab);
            const int target = std::clamp(jump_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
            editor.SetCursorPosition(TextEditor::Coordinates(target, jump_column));
            ImGui::SetWindowFocus("##text");
        }
    }
}

// Call hierarchy (0.120.0): callers and calls of the symbol under the cursor.
void App::open_call_hierarchy() {
    const int index = tabs_.active_index();
    if (index < 0 || index >= static_cast<int>(editors_.size())) {
        toast("no active tab", fx::ToastKind::Error);
        return;
    }
    sync_active_tab();
    TextEditor& editor = editor_at(index);
    const std::string text = editor.GetText();
    const size_t offset = offset_for_coordinates(text, editor.GetCursorPosition());
    std::vector<callhier::TabText> tabs;
    tabs.reserve(static_cast<size_t>(tabs_.count()));
    for (size_t i = 0; i < tabs_.count(); ++i) {
        tabs.push_back({tabs_.items()[i].name, tabs_.items()[i].text});
    }
    call_hierarchy_ = callhier::for_symbol(tabs, index, offset);
    if (!call_hierarchy_.found) {
        toast("no symbol under the cursor");
        return;
    }
    const size_t callers = call_hierarchy_.callers.size();
    const size_t callees = call_hierarchy_.callees.size();
    call_hierarchy_status_ = call_hierarchy_.name + " \xc2\xb7 " + std::to_string(callers) +
                             (callers == 1 ? " caller" : " callers") + " \xc2\xb7 " +
                             std::to_string(callees) + (callees == 1 ? " call" : " calls");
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
    workspace_symbols_open_ = false;
    call_hierarchy_open_ = true;
}

void App::draw_call_hierarchy_modal() {
    if (!call_hierarchy_open_) return;
    const Theme& theme = active_theme_;
    const ModalSpec spec{"##call-hierarchy", "Call hierarchy", call_hierarchy_status_.c_str(),
                         620.0f, 480.0f, &call_hierarchy_open_};
    if (!begin_modal(theme, spec)) return;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_h = std::max(80.0f, ImGui::GetContentRegionAvail().y - 34.0f);
    int jump_tab = -1;
    int jump_line = 0;
    int jump_column = 0;
    ImGui::BeginChild("##callhier-list", ImVec2(avail, list_h), false);
    const float row_w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto section = [&](const std::string& title) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddText(ImVec2(p.x + 4.0f, p.y + 4.0f), theme.color(ThemeField::TextFaint),
                    title.c_str());
        ImGui::Dummy(ImVec2(row_w, 24.0f));
    };
    auto row = [&](const callhier::Call& call, const std::string& where) {
        ImGui::PushID(&call);
        const ImVec2 row_pos = ImGui::GetCursorScreenPos();
        const float row_h = 38.0f;
        dl->AddRectFilled(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                          with_alpha(theme.color(ThemeField::SurfaceRaised), 0.55f), 10.0f);
        dl->AddRect(row_pos, ImVec2(row_pos.x + row_w, row_pos.y + row_h),
                    with_alpha(theme.color(ThemeField::Border), 0.8f), 10.0f);
        dl->AddCircleFilled(ImVec2(row_pos.x + 14.0f, row_pos.y + 19.0f), 3.4f,
                            theme.color(ThemeField::Accent), 12);
        const float loc_w = 190.0f;
        const std::string shown_where = ellipsize_text(where, loc_w - 6.0f, false);
        dl->AddText(ImVec2(row_pos.x + 26.0f, row_pos.y + 10.0f),
                    theme.color(ThemeField::TextDim), shown_where.c_str());
        const float text_x = row_pos.x + 26.0f + loc_w;
        const float text_max = row_pos.x + row_w - 12.0f - text_x;
        if (text_max > 40.0f) {
            const std::string shown = ellipsize_text(call.preview, text_max, false);
            dl->AddText(ImVec2(text_x, row_pos.y + 10.0f), theme.color(ThemeField::Text),
                        shown.c_str());
        }
        ImGui::SetCursorScreenPos(row_pos);
        ImGui::InvisibleButton("##call-row", ImVec2(row_w, row_h));
        if (ImGui::IsItemClicked()) {
            jump_tab = call.tab;
            jump_line = call.line;
            jump_column = call.column;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("jump to line %d", call.line);
        }
        ImGui::SetCursorScreenPos(ImVec2(row_pos.x, row_pos.y + row_h + 6.0f));
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        ImGui::PopID();
    };
    section("callers (" + std::to_string(call_hierarchy_.callers.size()) + ")");
    if (call_hierarchy_.callers.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 40.0f), row_w, "no callers in open tabs",
                 "open more tabs or check the name");
    }
    for (const callhier::Call& call : call_hierarchy_.callers) {
        const std::string tab_name =
            call.tab >= 0 && call.tab < static_cast<int>(tabs_.count())
                ? tabs_.items()[static_cast<size_t>(call.tab)].name
                : std::string("?");
        const std::string where = tab_name + " \xc2\xb7 line " + std::to_string(call.line) +
                                  " \xc2\xb7 " + call.caller;
        row(call, where);
    }
    ImGui::Dummy(ImVec2(row_w, 6.0f));
    section("calls (" + std::to_string(call_hierarchy_.callees.size()) + ")");
    if (call_hierarchy_.callees.empty()) {
        const ImVec2 c = ImGui::GetCursorScreenPos();
        ui_empty(theme, ImVec2(c.x + row_w * 0.5f, c.y + 40.0f), row_w,
                 "no calls found in this function", "the body may be empty or call only builtins");
    }
    for (const callhier::Call& call : call_hierarchy_.callees) {
        row(call, "line " + std::to_string(call.line));
    }
    ImGui::EndChild();
    modal_footer_hint(theme, "Esc closes \xc2\xb7 click a row to jump \xc2\xb7 Shift+Alt+H opens this list");
    end_modal();
    if (jump_tab >= 0 && jump_line > 0 && jump_tab < static_cast<int>(tabs_.count())) {
        call_hierarchy_open_ = false;
        select_tab(jump_tab);
        if (jump_tab < static_cast<int>(editors_.size())) {
            TextEditor& editor = editor_at(jump_tab);
            const int target = std::clamp(jump_line - 1, 0, std::max(0, editor.GetTotalLines() - 1));
            editor.SetCursorPosition(TextEditor::Coordinates(target, jump_column));
            ImGui::SetWindowFocus("##text");
        }
    }
}

// --render: workspace symbols across two tabs with a query typed (0.120.0).
void App::preview_workspace_symbols() {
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
    call_hierarchy_open_ = false;
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 2) close_tab(static_cast<int>(tabs_.count()) - 1);
    while (tabs_.count() < 2) new_tab();
    if (tabs_.count() >= 2 && editors_.size() >= 2) {
        TextEditor& first = editor_at(0);
        first.SetText(
            "local items = {}\n"
            "local function getCoins(player)\n"
            "    return player.coins\n"
            "end\n"
            "local function buyItem(player, id)\n"
            "    local price = 10\n"
            "    if getCoins(player) < price then\n"
            "        return false\n"
            "    end\n"
            "    table.insert(items, id)\n"
            "    return true\n"
            "end\n"
            "print(buyItem)\n");
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].text = normalize_text(first.GetText());
        tabs_.items()[0].dirty = false;
        TextEditor& second = editor_at(1);
        second.SetText(
            "local function formatCoins(n)\n"
            "    return tostring(n)\n"
            "end\n"
            "local total = 0\n"
            "print(formatCoins(total))\n");
        tabs_.items()[1].name = "util.lua";
        tabs_.items()[1].text = normalize_text(second.GetText());
        tabs_.items()[1].dirty = false;
    }
    select_tab(0);
    open_workspace_symbols();
    std::snprintf(workspace_symbols_query_, sizeof(workspace_symbols_query_), "co");
    workspace_symbols_rows_ = wsym::filter(workspace_symbols_all_, workspace_symbols_query_);
    workspace_symbols_status_ = wsym::status_line(workspace_symbols_rows_.size(),
                                                  workspace_symbols_all_.size(),
                                                  static_cast<size_t>(tabs_.count()));
    workspace_symbols_cursor_ = 0;
    workspace_symbols_focus_ = false;
    toasts_.clear();
}

// --render: call hierarchy of a function with callers and calls (0.120.0).
void App::preview_call_hierarchy() {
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
    tab_search_open_ = false;
    tab_replace_preview_open_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 2) close_tab(static_cast<int>(tabs_.count()) - 1);
    while (tabs_.count() < 2) new_tab();
    const std::string script =
        "local function getCoins(player)\n"
        "    local stats = player:FindFirstChild(\"Stats\")\n"
        "    return stats and stats.Coins or 0\n"
        "end\n"
        "local function buyItem(player, id)\n"
        "    local price = 10\n"
        "    if getCoins(player) < price then\n"
        "        return false\n"
        "    end\n"
        "    print(\"bought\", id)\n"
        "    return true\n"
        "end\n"
        "function M.giveItem(player, id)\n"
        "    return buyItem(player, id)\n"
        "end\n"
        "print(getCoins, buyItem, M.giveItem)\n";
    if (tabs_.count() >= 2 && editors_.size() >= 2) {
        TextEditor& first = editor_at(0);
        first.SetText(script);
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].text = normalize_text(first.GetText());
        tabs_.items()[0].dirty = false;
        TextEditor& second = editor_at(1);
        second.SetText(
            "local function showBalance(player)\n"
            "    print(\"coins\", getCoins(player))\n"
            "end\n"
            "print(showBalance)\n");
        tabs_.items()[1].name = "util.lua";
        tabs_.items()[1].text = normalize_text(second.GetText());
        tabs_.items()[1].dirty = false;
    }
    select_tab(0);
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        const size_t at = script.find("getCoins(player)");
        if (at != std::string::npos) {
            editor.SetCursorPosition(coordinates_for_offset(script, at));
            editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        }
    }
    open_call_hierarchy();
    toasts_.clear();
}

// --render: streamer mode on with masked paths in the output and a toast (0.120.0).
void App::preview_streamer() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    streamer_mode_ = true;
    user_name_ = "Administrator";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(
            "local function saveShop()\n"
            "    print(\"shop saved\")\n"
            "end\n"
            "saveShop()\n");
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        sync_active_tab();
    }
    {
        std::lock_guard lock(console_mutex_);
        console_.clear();
        console_.push_back({"app", "opened C:\\Users\\Administrator\\scripts\\shop.lua", "16:24:30"});
        console_.push_back({"app", "saved C:\\Users\\Administrator\\scripts\\shop.lua", "16:24:31"});
        console_.push_back({"app", "autosaved C:\\Users\\Administrator\\scripts\\shop.lua", "16:24:32"});
        console_.push_back({"print", "shop saved", "16:24:33"});
        warn_count_ = 0;
        error_count_ = 0;
    }
    toasts_.clear();
    toast("backup saved \xc2\xb7 C:\\Users\\Administrator\\scripts\\shop.lua", fx::ToastKind::Success);
}

// --render: find in workspace files across the workspace folder on disk (0.121.0).
void App::preview_workspace_search() {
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
    tab_replace_preview_open_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    paths::write_text(paths::join(folder, L"shop.lua"),
                      "local function buyItem(player, id)\n"
                      "    local price = 10\n"
                      "    if player.coins < price then\n"
                      "        warn(\"not enough coins\")\n"
                      "        return false\n"
                      "    end\n"
                      "    player.coins = player.coins - price\n"
                      "    return true\n"
                      "end\n"
                      "print(buyItem)\n",
                      error);
    paths::write_text(paths::join(folder, L"util.lua"),
                      "local function formatCoins(n)\n"
                      "    return tostring(n) .. \" coins\"\n"
                      "end\n"
                      "local function warnLow(player)\n"
                      "    warn(\"low coins\", player.coins)\n"
                      "end\n"
                      "print(formatCoins, warnLow)\n",
                      error);
    paths::write_text(paths::join(folder, L"ui.lua"),
                      "local function showCoins(player)\n"
                      "    print(\"coins\", player.coins)\n"
                      "end\n"
                      "print(showCoins)\n",
                      error);
    refresh_workspace_scripts();
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(
            "local function buyItem(player, id)\n"
            "    local price = 10\n"
            "    if player.coins < price then\n"
            "        warn(\"not enough coins\")\n"
            "        return false\n"
            "    end\n"
            "    return true\n"
            "end\n"
            "print(buyItem)\n");
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        sync_active_tab();
    }
    tab_search_open_ = true;
    tab_search_workspace_ = true;
    tab_search_focus_ = false;
    tab_search_match_case_ = false;
    tab_search_whole_word_ = false;
    tab_search_query_ = "coins";
    tab_search_replace_ = "points";
    tab_search_selected_ = 0;
    tab_search_files_loaded_ = false;
    refresh_tab_search();
    toasts_.clear();
}

// --render: the replace-in-workspace-files preview before apply (0.121.0).
void App::preview_workspace_replace_preview() {
    preview_workspace_search();
    open_tab_replace_preview();
    toasts_.clear();
}

// --render: the matching bracket pair highlighted under the cursor (0.121.0).
void App::preview_brackets() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "local function giveItem(player, itemName, amount)\n"
        "    if amount > 0 and player:FindFirstChild(\"Backpack\") then\n"
        "        local bag = player.Backpack\n"
        "        bag:AddItem(itemName, amount)\n"
        "    end\n"
        "end\n"
        "print(giveItem)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        const size_t at = script.find("FindFirstChild(");
        if (at != std::string::npos) {
            editor.SetCursorPosition(coordinates_for_offset(
                script, at + std::string("FindFirstChild").size()));
            editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        }
        tabs_.items()[0].name = "shop.lua";
        sync_active_tab();
    }
    inlay_hints_ = false;
    toasts_.clear();
}

// --render: indent guides in a nested script (0.121.0).
void App::preview_indent_guides() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "local function updateShop(player, items)\n"
        "    local total = 0\n"
        "    for _, item in ipairs(items) do\n"
        "        if item.enabled then\n"
        "            for i = 1, item.count do\n"
        "                total = total + item.price\n"
        "            end\n"
        "        end\n"
        "    end\n"
        "    return total\n"
        "end\n"
        "print(updateShop)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        sync_active_tab();
    }
    indent_guides_ = true;
    inlay_hints_ = false;
    toasts_.clear();
}

// --render: the type definition modal of a Roblox class (0.122.0).
void App::preview_type_defs() {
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
    require_links_open_ = false;
    type_defs_open_ = false;
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "local Players = game:GetService(\"Players\")\n"
        "local player = Players.LocalPlayer\n"
        "local part = Instance.new(\"Part\")\n"
        "print(player, part)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        const size_t at = script.find("part =");
        editor.SetCursorPosition(coordinates_for_offset(script, at));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].path.clear();
        sync_active_tab();
    }
    inlay_hints_ = false;
    goto_type_definition();
    type_defs_filter_ = "size";
    type_defs_focus_ = false;
    toasts_.clear();
}

// --render: the require links modal with found and missing targets (0.122.0).
void App::preview_require_links() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::wstring root = data_root_.empty() ? paths::app_data_directory() : data_root_;
    const std::wstring folder = paths::join(root, L"workspace");
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(folder), code);
    std::string error;
    paths::write_text(paths::join(folder, L"util.lua"),
                      "local function formatCoins(n)\n"
                      "    return tostring(n) .. \" coins\"\n"
                      "end\n"
                      "return { formatCoins = formatCoins }\n",
                      error);
    paths::write_text(paths::join(folder, L"ui.lua"),
                      "local function showCoins(player)\n"
                      "    print(\"coins\", player.coins)\n"
                      "end\n"
                      "return { showCoins = showCoins }\n",
                      error);
    std::filesystem::create_directories(std::filesystem::path(paths::join(folder, L"shared")),
                                        code);
    paths::write_text(paths::join(folder, L"shared\\config.lua"),
                      "return { price = 10 }\n", error);
    refresh_workspace_scripts();
    const std::string script =
        "local util = require(\"./util\")\n"
        "local ui = require(\"./ui\")\n"
        "local missing = require(\"./missing\")\n"
        "local config = require(\"@game/shared/config\")\n"
        "print(util, ui, missing, config)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        const size_t at = script.find("./util");
        editor.SetCursorPosition(coordinates_for_offset(script, at));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].path = utf8(paths::join(folder, L"shop.lua"));
        sync_active_tab();
    }
    inlay_hints_ = false;
    open_require_links();
    toasts_.clear();
}

// --render: regex search in the find bar with matches (0.123.0).
void App::preview_regex() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "local function buyItem(player, id)\n"
        "    local price = 10\n"
        "    local coins = player.coins\n"
        "    if coins < price then\n"
        "        warn(\"not enough coins\")\n"
        "        return false\n"
        "    end\n"
        "    player.coins = coins - price\n"
        "    return true\n"
        "end\n"
        "print(buyItem)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].path.clear();
        sync_active_tab();
    }
    inlay_hints_ = false;
    find_open_ = true;
    find_focus_ = false;
    replace_focus_ = false;
    find_match_case_ = false;
    find_whole_word_ = false;
    find_regex_ = true;
    find_buffer_ = "coins\\s*[<>=]";
    replace_buffer_ = "points";
    find_status_ = "3 matches";
    toasts_.clear();
}

// --render: every occurrence of the symbol under the cursor (0.123.0).
void App::preview_occurrences() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "local function giveCoins(player, amount)\n"
        "    local coins = player.coins\n"
        "    if coins <= 0 then\n"
        "        return 0\n"
        "    end\n"
        "    player.coins = coins + amount\n"
        "    return coins\n"
        "end\n"
        "print(giveCoins)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        const size_t at = script.find("coins =");
        editor.SetCursorPosition(coordinates_for_offset(script, at));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].path.clear();
        sync_active_tab();
    }
    occurrence_highlight_ = true;
    inlay_hints_ = false;
    toasts_.clear();
}

// --render: the todos modal with TODO and FIXME comments (0.123.0).
void App::preview_todos() {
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
    hover_force_offset_ = -1;
    sig_force_offset_ = -1;
    while (tabs_.count() > 1) close_tab(static_cast<int>(tabs_.count()) - 1);
    const std::string script =
        "-- TODO: add a cooldown for buying items\n"
        "local function buyItem(player, id)\n"
        "    local price = 10\n"
        "    -- FIXME: price should come from the shop config\n"
        "    if player.coins < price then\n"
        "        -- NOTE: show a toast instead of warn\n"
        "        warn(\"not enough coins\")\n"
        "        return false\n"
        "    end\n"
        "    -- HACK: remove this after the shop rewrite\n"
        "    player.coins = player.coins - price\n"
        "    return true\n"
        "end\n"
        "print(buyItem)\n";
    if (editors_.size() > 0) {
        TextEditor& editor = editor_at(0);
        editor.SetText(script);
        editor.SetCursorPosition(TextEditor::Coordinates(0, 0));
        editor.SetSelection(TextEditor::Coordinates(), TextEditor::Coordinates());
        tabs_.items()[0].name = "shop.lua";
        tabs_.items()[0].path.clear();
        sync_active_tab();
    }
    inlay_hints_ = false;
    open_todos();
    todos_focus_ = false;
    toasts_.clear();
}

} // namespace cae::ui
