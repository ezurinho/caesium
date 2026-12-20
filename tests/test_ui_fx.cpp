#include "harness.hpp"

#include "ui/toast_fx.hpp"

using namespace cae::ui::fx;

TEST(toast_full_opacity_for_most_of_the_life) {
    CHECK(toast_opacity(0, 100, 4000, false) == 1.0f);
    CHECK(toast_opacity(100, 100, 4000, false) == 1.0f);
    // Halfway through the life, and one millisecond before the fade window.
    CHECK(toast_opacity(2100, 100, 4000, false) == 1.0f);
    CHECK(toast_opacity(100 + 4000 - 351, 100, 4000, false) == 1.0f);
}

TEST(toast_fades_only_over_the_final_window) {
    // Start of the fade window: still fully opaque.
    CHECK(toast_opacity(100 + 4000 - 350, 100, 4000, false) == 1.0f);
    // Inside the window the opacity falls monotonically from 1 to 0.
    float previous = 1.0f;
    for (unsigned long long i = 1; i < 350; ++i) {
        const float value = toast_opacity(100 + 4000 - 350 + i, 100, 4000, false);
        CHECK(value <= previous);
        CHECK(value > 0.0f);
        previous = value;
    }
    // At expiry it is gone.
    CHECK(toast_opacity(100 + 4000, 100, 4000, false) == 0.0f);
    CHECK(toast_opacity(100 + 4000 + 999, 100, 4000, false) == 0.0f);
}

TEST(toast_reduce_motion_skips_the_fade) {
    CHECK(toast_opacity(100, 100, 4000, true) == 1.0f);
    CHECK(toast_opacity(100 + 4000 - 1, 100, 4000, true) == 1.0f);
    // Reduce motion never holds a dead toast alive: expiry still clears it.
    CHECK(toast_opacity(100 + 4000, 100, 4000, true) == 1.0f);
}

TEST(toast_zero_ttl_is_never_visible) {
    CHECK(toast_opacity(0, 0, 0, false) == 0.0f);
    CHECK(toast_opacity(10, 0, 0, true) == 1.0f);
}

TEST(toast_fade_respects_short_ttl) {
    // A ttl shorter than the fade window fades over its whole life: it starts
    // easing down immediately and is gone at expiry.
    CHECK(toast_opacity(0, 0, 100, false) == 1.0f);
    const float half = toast_opacity(50, 0, 100, false);
    CHECK(half > 0.0f && half < 1.0f);
    CHECK(toast_opacity(100, 0, 100, false) == 0.0f);
}

#include <limits>

TEST(overlay_opacity_clamps) {
    CHECK(clamp_overlay_opacity(0.75f) == 0.75f);
    CHECK(clamp_overlay_opacity(0.40f) == kOverlayOpacityMin);
    CHECK(clamp_overlay_opacity(1.20f) == kOverlayOpacityMax);
    CHECK(clamp_overlay_opacity(kOverlayOpacityMin) == kOverlayOpacityMin);
    // Junk snaps to the normal opaque menu.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(clamp_overlay_opacity(nan) == kOverlayOpacityMax);
}

TEST(overlay_opacity_percent_round_trips) {
    CHECK(overlay_opacity_percent(1.0f) == 100);
    CHECK(overlay_opacity_percent(0.50f) == 50);
    CHECK(overlay_opacity_percent(0.4f) == 50);
    CHECK(overlay_opacity_percent(1.5f) == 100);
    for (int percent = 50; percent <= 100; ++percent) {
        CHECK(overlay_opacity_percent(overlay_opacity_from_percent(percent)) == percent);
    }
}

TEST(accent_preset_cycle_wraps_through_default) {
    CHECK(accent_preset_next(-1, 8) == 0);
    CHECK(accent_preset_next(0, 8) == 1);
    CHECK(accent_preset_next(6, 8) == 7);
    CHECK(accent_preset_next(7, 8) == -1);
    CHECK(accent_preset_next(-1, 1) == 0);
    CHECK(accent_preset_next(0, 1) == -1);
    // Corrupted state snaps to the default; no presets pins to the default.
    CHECK(accent_preset_next(9, 8) == -1);
    CHECK(accent_preset_next(-3, 8) == -1);
    CHECK(accent_preset_next(0, 0) == -1);
}
