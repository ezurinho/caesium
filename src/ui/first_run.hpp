#pragma once

// First-run tips: on the very first launch (no marker file in the data dir
// yet) the workspace opens a short three-tips strip pointing at the chords a
// new user needs first. Pressing "got it" writes the marker so the strip is
// never shown again; if the marker write fails the in-session dismissal
// still keeps it quiet for this run. Header-only and free of windows.h /
// ImGui so the unit tests can drive the state machine and the tip list
// without a window or a GPU.

#include <vector>

namespace cae::ui::fx {

// Name of the marker file in the data directory (next to settings.json).
inline constexpr const char* kFirstRunMarkerName = "tips_seen.txt";

// True only on a genuine first run: no marker on disk and not dismissed
// earlier in this session. A failed marker write (dismissed, no marker) is
// still a dismissal — the strip must never nag twice in one session.
inline bool should_show_tips(bool marker_present, bool dismissed_this_session) {
    return !marker_present && !dismissed_this_session;
}

// The three tips, chord first. The modal renders them and the tests pin the
// chord list so a renamed chord cannot drift away from the shortcuts sheet.
struct FirstRunTip {
    const char* chord;
    const char* text;
};

inline std::vector<FirstRunTip> first_run_tips() {
    return {
        {"Ctrl+P", "command palette: files, recent, symbols, commands"},
        {"Ctrl+K", "command palette: commands, themes, tabs"},
        {"Ctrl+Alt+T", "cycle the theme"},
    };
}

} // namespace cae::ui::fx
