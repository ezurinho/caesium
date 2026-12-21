#pragma once

// 0.82.0: attach preflight. One readable line that names the loader that owns
// the picked copy (roblox, bloxstrap, fishstrap, rbxstrap, voidstrap), which
// signal calls it a loaded place, the pid and what to do next. Pure over the
// target list so the UI and the tests read the same text.

#include "inject/inject.hpp"

#include <string>
#include <vector>

namespace cae::inject {

// Loader name shown in the UI: the bootstrapper tag, or "roblox" for the
// classic launcher. An empty tag reads as "roblox".
inline std::string loader_label(const Target& target) {
    return target.bootstrapper.empty() ? "roblox" : target.bootstrapper;
}

// What makes this copy a loaded place, in order of strength: the client log
// (Fishstrap/Bloxstrap can keep the title as "Roblox"), the experience name in
// the window caption, a join command line, or nothing (home screen).
inline std::string game_signal(const Target& target) {
    if (target.in_game_log) return "client log";
    if (target.game_window) return "window title";
    if (!target.home) return "join command line";
    return "home screen";
}

// One line for the attach status bar and the activity log. self_elevated is
// is_elevated() of this process: when the client refuses access and Caesium is
// not elevated, the line names the likely fix (restart as administrator)
// instead of repeating "access denied" alone.
inline std::string preflight_line(const std::vector<Target>& targets, bool self_elevated) {
    // pick_target also ranks a home-screen copy, so the stage decides first: a
    // home-only list must read "join a game", never "attach ready".
    const AttachStage stage = attach_stage(targets);
    const int pick = pick_target(targets);
    if (stage == AttachStage::Ready && pick >= 0) {
        const Target& t = targets[static_cast<size_t>(pick)];
        return "preflight \xc2\xb7 " + loader_label(t) + " \xc2\xb7 " + game_signal(t) +
               " \xc2\xb7 pid " + std::to_string(t.pid) + " \xc2\xb7 attach ready";
    }
    switch (stage) {
        case AttachStage::NoProcess:
            return "preflight \xc2\xb7 no Roblox Player process";
        case AttachStage::SecondaryOnly:
            return "preflight \xc2\xb7 only helper copies \xc2\xb7 join a game first";
        case AttachStage::HomeOnly:
            return "preflight \xc2\xb7 home screen \xc2\xb7 join a game to attach";
        case AttachStage::AccessDenied: {
            for (const auto& t : targets) {
                if (t.kind != RobloxKind::Player || t.tray || t.secondary || t.accessible) continue;
                std::string line = "preflight \xc2\xb7 " + loader_label(t) + " \xc2\xb7 pid " +
                                   std::to_string(t.pid) + " \xc2\xb7 access denied";
                line += self_elevated ? " \xc2\xb7 the client is protected"
                                      : " \xc2\xb7 restart Caesium as administrator";
                return line;
            }
            return "preflight \xc2\xb7 access denied";
        }
        case AttachStage::Ready:
            break;
    }
    return "preflight \xc2\xb7 attach ready";
}

// Short label for the status bar when a loaded place is detected and nobody is
// attached: "game detected · fishstrap · pid 4820 - press attach".
inline std::string game_detected_label(const std::vector<Target>& targets) {
    const int pick = pick_target(targets);
    if (pick < 0 || attach_stage(targets) != AttachStage::Ready) return "game detected - press attach";
    const Target& t = targets[static_cast<size_t>(pick)];
    return "game detected \xc2\xb7 " + loader_label(t) + " \xc2\xb7 pid " + std::to_string(t.pid) +
           " - press attach";
}

// 0.84.0: one text block for a bug report, from the target card's copy diag
// button. Version, the same preflight line the card prints, elevation and how
// many player copies and helper copies are alive. No paths, no serials.
inline std::string diagnostics_text(std::string_view version, const std::vector<Target>& targets,
                                    bool self_elevated) {
    size_t players = 0;
    size_t helpers = 0;
    for (const auto& t : targets) {
        if (t.kind == RobloxKind::Player && !t.tray && !t.secondary) ++players;
        else ++helpers;
    }
    std::string text = "Caesium " + std::string(version) + " diagnostics\n";
    text += preflight_line(targets, self_elevated) + "\n";
    text += "elevated: " + std::string(self_elevated ? "yes" : "no") + "\n";
    text += "targets: " + std::to_string(players) + (players == 1 ? " player" : " players") +
            ", " + std::to_string(helpers) + (helpers == 1 ? " helper" : " helpers") + "\n";
    return text;
}

} // namespace cae::inject
