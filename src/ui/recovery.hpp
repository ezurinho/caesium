#pragma once

// Crash recovery snapshots (0.92.0): a dirty tab's text lands in a
// recovery-*.lua file in the temp directory at most once per interval, so a
// crash or a killed process leaves the unsaved edits readable on the next
// start. Pure decision here — the file name sanitising and the interval gate
// — with the wiring in app.cpp's editor frame path next to the idle
// auto-save. Header-only and free of windows.h / ImGui so the unit tests can
// drive both without a window or a GPU.

#include <cctype>
#include <string>

namespace cae::ui::fx {

// How long a tab waits between snapshots, in ms ticks.
inline constexpr unsigned long long kRecoveryIntervalMs = 10000ull;

// The recovery file for a tab name: "recovery-demo.lua" for "demo.lua". An
// empty tab name has nothing to anchor a file on and returns empty. The
// characters Windows refuses in a file name (\ / : * ? " < > |) become '-';
// everything else, spaces included, rides along unchanged. One ".lua" at
// most: a tab that already ends in ".lua" (any case) does not earn a second
// one, so "demo.lua" snapshots as "recovery-demo.lua", not .lua.lua.
inline std::string recovery_file_name(const std::string& tab_name) {
    if (tab_name.empty()) return {};
    std::string safe = tab_name;
    for (char& ch : safe) {
        switch (ch) {
            case '\\':
            case '/':
            case ':':
            case '*':
            case '?':
            case '"':
            case '<':
            case '>':
            case '|':
                ch = '-';
                break;
            default:
                break;
        }
    }
    if (safe.size() >= 4) {
        std::string tail = safe.substr(safe.size() - 4);
        for (char& ch : tail) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (tail == ".lua") safe.resize(safe.size() - 4);
    }
    return "recovery-" + safe + ".lua";
}

// Fires (1) when a dirty tab's snapshot is due: now_tick has moved at least
// interval_ms past the last snapshot. An interval of 0 disables the whole
// thing (0), and a clean tab never fires (0). Exactly at the boundary fires.
inline int recovery_should_snapshot(bool dirty, unsigned long long now_tick,
                                    unsigned long long last_snap_tick,
                                    unsigned long long interval_ms) {
    if (interval_ms == 0) return 0;
    if (!dirty) return 0;
    return (now_tick - last_snap_tick >= interval_ms) ? 1 : 0;
}

} // namespace cae::ui::fx
