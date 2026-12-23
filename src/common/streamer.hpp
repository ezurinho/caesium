#pragma once

// Streamer mode (0.120.0): hides the Windows user name and the user profile
// folder in text shown on screen or copied to the clipboard. Pure logic, no
// ImGui or windows.h, so the tests drive it without a window.

#include <string>
#include <string_view>

namespace cae::streamer {

// Replaces the user profile folder with `~` and any remaining user name with
// `user`: "C:\Users\Administrator\scripts\a.lua" -> "~\scripts\a.lua",
// "hello Administrator" -> "hello user".
std::string mask_text(std::string_view text, std::string_view user);

// Same as mask_text, for a path shown in the UI.
std::string mask_path(std::string_view path, std::string_view user);

} // namespace cae::streamer
