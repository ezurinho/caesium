#pragma once

// Pure logic behind the degraded-core banner: the persistent warning strip at
// the top of the window shown while the attached core reports a non-empty
// init error from its diagnostics. Header-only and free of windows.h / ImGui
// so the unit tests can drive the dismiss state machine without a window.

#include <string>

namespace cae::ui::fx {

// Session-only banner state (never persisted to disk): `message` is what the
// core currently reports ("" = healthy), `seen` the last distinct message of
// the session and `dismissed` the X button press for the current message.
struct DegradedBanner {
    std::string message;
    std::string seen;
    bool dismissed = false;
};

// Visible while the core reports a degraded state and the user has not
// dismissed this message. A dismissed banner with a fresh message returns.
inline bool degraded_banner_visible(const DegradedBanner& banner) {
    return !banner.message.empty() && !banner.dismissed;
}

// Feeds a diagnostics init_error into the banner. An empty error means the
// core recovered: the strip disappears. A message different from the last one
// seen this session re-opens the strip even if the previous message was
// dismissed — the dismiss covers one message, not the whole session.
inline void degraded_banner_report(DegradedBanner& banner, const std::string& error) {
    if (error != banner.seen) {
        banner.seen = error;
        banner.dismissed = false;
    }
    banner.message = error;
}

// The X button: hides the current message until the core reports a different
// one. Nothing is written to disk, so a restart shows the strip again.
inline void degraded_banner_dismiss(DegradedBanner& banner) { banner.dismissed = true; }

// Appear animation: the strip eases in with a short opacity ramp (the
// transform part is the 8 px offset in the draw code). Reduce motion skips
// straight to settled.
inline constexpr unsigned long long kBannerAppearMs = 160;

inline float banner_appear(unsigned long long now, unsigned long long born,
                           bool reduce_motion) {
    if (reduce_motion) return 1.0f;
    if (now <= born) return 0.0f;
    const unsigned long long age = now - born;
    if (age >= kBannerAppearMs) return 1.0f;
    const float t = static_cast<float>(age) / static_cast<float>(kBannerAppearMs);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace cae::ui::fx
