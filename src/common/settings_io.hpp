#pragma once

#include <string>

namespace cae::settings_io {

constexpr int kMinFontSize = 12;
constexpr int kMaxFontSize = 28;
constexpr int kDefaultFontSize = 16;
constexpr double kMinConsoleHeight = 96.0;
constexpr double kMaxConsoleHeight = 520.0;

// The portable settings file written by "export settings" in the palette:
// theme, follow, console height, editor font size and autoexec.
struct Snapshot {
    std::string theme = "carbon";
    bool follow = true;
    double console_height = 210.0;
    int font_size = kDefaultFontSize;
    bool autoexec = false;
    bool reduce_motion = false;
    bool auto_save = true;
};

bool valid_theme(const std::string& id);
int clamp_font_size(int value);
int step_font_size(int current, int delta);

std::string to_json(const Snapshot& snapshot);

// Parses and validates out-of-range or wrongly typed fields. Returns false and
// fills `error` on corrupt or incomplete input; nothing is clamped silently
// here except integer font sizes, which are range-checked against kMin/kMax.
bool from_json(const std::string& text, Snapshot& out, std::string& error);

} // namespace cae::settings_io
