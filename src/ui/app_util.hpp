#pragma once

#include "ui/theme.hpp"
#include "ui/updates.hpp"

#include <TextEditor.h>
#include <imgui.h>

#include <windows.h>

#include <string>
#include <vector>

namespace cae::ui {

// Small helpers shared by the workspace UI files (app.cpp, app_hub.cpp,
// app_palette.cpp, app_editor.cpp).
float rgb_hue_now(bool reduce_motion);
double now_ms();
std::string utf8(const std::wstring& text);
std::wstring wide(const std::string& text);
std::string ansi(const std::wstring& text);
std::vector<std::wstring> recovery_files_in_temp();
std::wstring current_executable();
ImVec4 v4(ImU32 value, float alpha = 1.0f);
ImVec4 color_of(const Theme& theme, ThemeField field, float alpha = 1.0f);
ImU32 with_alpha(ImU32 value, float alpha);
// Accent ring around the last ImGui item while it owns keyboard focus.
void draw_focus_ring(const Theme& theme, bool active);
ImU32 level_color(const Theme& theme, const std::string& level);
const char* phase_label(UpdateSnapshot::Phase phase);
ImU32 phase_color(const Theme& theme, UpdateSnapshot::Phase phase);
std::string now_text();
std::string file_name_utf8(const std::wstring& path);
std::string normalize_text(std::string text);
void draw_section_label(const Theme& theme, const char* text);
std::string lower_ascii(std::string text);
TextEditor::Coordinates coordinates_for_offset(const std::string& text, size_t offset);
size_t offset_for_coordinates(const std::string& text, const TextEditor::Coordinates& coordinates);
std::string ellipsize_text(const std::string& text, float max_width, bool keep_tail);

} // namespace cae::ui
