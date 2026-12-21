#pragma once

// Pure decision behind the mandatory-update gate: when the attach and the
// sandbox stay locked. Header-only and free of windows.h / ImGui so the unit
// tests drive every case without a window.
//
// Two ways the gate closes:
//   1. The running build is below cae::kMinSupportedVersion: blocked always,
//      even with no cached update answer and no network. An old 0.4x exe can
//      never load the core or inject.
//   2. A newer release is known (latest newer than installed) or an update is
//      already downloading or staged: blocked until the app runs the new build.

#include "common/version.hpp"

#include <string>
#include <string_view>

namespace cae::ui::fx {

struct AttachGate {
    bool blocked = false;
    bool below_minimum = false;
    std::string reason;
};

// `installed` is the running version, `latest` the newest known release (empty
// when no check succeeded yet), `update_pending` true while an update is
// available, downloading or staged, and `state` a short phrase describing what
// the updater is doing ("downloading the update now"). A empty `state` falls
// back to a generic phrase per path.
inline AttachGate attach_gate(std::string_view installed, std::string_view latest,
                              bool update_pending, std::string_view state = {}) {
    AttachGate gate;
    if (cae::is_below_min_supported(installed)) {
        gate.blocked = true;
        gate.below_minimum = true;
        const std::string doing = state.empty() ? std::string("install the latest release from the update panel")
                                                : std::string(state);
        gate.reason = "update required \xc2\xb7 v" + std::string(installed) +
                      " is below the minimum supported v" + std::string(cae::kMinSupportedVersion) +
                      " \xc2\xb7 inject is locked until Caesium updates (" + doing + ")";
        return gate;
    }
    const bool newer = !latest.empty() && cae::is_newer(latest, installed);
    if (!newer && !update_pending) return gate;
    gate.blocked = true;
    const std::string target =
        latest.empty() ? std::string("a newer release") : "v" + std::string(latest);
    const std::string doing = state.empty() ? std::string("downloading the update now") : std::string(state);
    gate.reason = "update required \xc2\xb7 " + target + " is newer than v" + std::string(installed) +
                  " \xc2\xb7 inject is locked until Caesium updates (" + doing + ")";
    return gate;
}

// Short label for the top-bar chip when the gate is closed. Empty when open.
inline std::string gate_chip_label(const AttachGate& gate) {
    if (!gate.blocked) return {};
    return gate.below_minimum ? "update required" : "update";
}

} // namespace cae::ui::fx
