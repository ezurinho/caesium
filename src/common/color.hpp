#pragma once

#include <cstdint>

namespace cae {

// Converts HSL (hue in degrees, saturation and lightness in 0..1) to 0xRRGGBB.
// Hue wraps at 360; out-of-range saturation and lightness are clamped.
uint32_t hsl_to_rgb(float hue_degrees, float saturation, float lightness);

// Hue in degrees (0..360) for the animated RGB theme at `ms` milliseconds on a
// clock of `period_ms`. Wraps at the period; a non-positive period returns 0.
float rgb_hue_at(double ms, double period_ms);

} // namespace cae
