#pragma once

// Idle auto-save (0.90.0): a dirty buffer with a real path saves itself once
// the edit has sat unchanged for the interval and the user has been idle for
// the idle window — no keystrokes mid-decision, so the write never races the
// typist. Pure decision here, wiring in app.cpp's editor frame path next to
// the backup reminder. Header-only and free of windows.h / ImGui so the unit
// tests can drive the timing without a window or a GPU.

#include <string>

namespace cae::ui::fx {

// How long the edit must have sat unchanged (interval) and how long the user
// must have been idle (idle) before the save may fire, in ms ticks.
inline constexpr unsigned long long kAutoSaveIntervalMs = 1500ull;
inline constexpr unsigned long long kAutoSaveIdleMs = 1500ull;

// Fires (1) only when the tab is dirty, the time since the last edit has
// reached the interval and the user has been idle for at least idleMs. An
// interval of 0 disables the whole thing (0). A zero last-edit tick reads as
// "not timed" (a freshly restored dirty tab before its first frame) and
// never fires; a clock reading behind the edit stamp is the same.
inline int auto_save_should_fire(bool dirty, unsigned long long last_edit_tick,
                                 unsigned long long now_tick, unsigned long long idle_ms,
                                 unsigned long long interval_ms) {
    if (interval_ms == 0) return 0;
    if (!dirty || last_edit_tick == 0 || now_tick <= last_edit_tick) return 0;
    const unsigned long long elapsed = now_tick - last_edit_tick;
    return (elapsed >= interval_ms && elapsed >= idle_ms) ? 1 : 0;
}

// The countdown label: "autosave in 12s" while the next fire is ahead,
// "autosave now" once it has arrived (or is in the past).
inline std::string auto_save_label(unsigned long long now_tick, unsigned long long next_fire_tick) {
    if (next_fire_tick <= now_tick) return "autosave now";
    return "autosave in " + std::to_string((next_fire_tick - now_tick) / 1000ull) + "s";
}

} // namespace cae::ui::fx
