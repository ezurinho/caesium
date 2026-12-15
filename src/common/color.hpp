#pragma once

#include <cstdint>

namespace cae {

// Converts HSL (hue in degrees, saturation and lightness in 0..1) to 0xRRGGBB.
// Hue wraps at 360; out-of-range saturation and lightness are clamped.
uint32_t hsl_to_rgb(float hue_degrees, float saturation, float lightness);

} // namespace cae
