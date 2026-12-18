#include "common/color.hpp"

#include <algorithm>
#include <cmath>

namespace cae {

namespace {

float clamp01(float value) { return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value); }

uint32_t channel(float value) {
    const float scaled = clamp01(value) * 255.0f + 0.5f;
    return static_cast<uint32_t>(scaled);
}

} // namespace

uint32_t hsl_to_rgb(float hue_degrees, float saturation, float lightness) {
    float hue = std::fmod(hue_degrees, 360.0f);
    if (hue < 0.0f) hue += 360.0f;
    const float s = clamp01(saturation);
    const float l = clamp01(lightness);
    const float c = (1.0f - std::fabs(2.0f * l - 1.0f)) * s;
    const float h = hue / 60.0f;
    const float x = c * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f));
    float r = 0.0f, g = 0.0f, b = 0.0f;
    int sector = static_cast<int>(h) % 6;
    switch (sector) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    const float m = l - c / 2.0f;
    return (channel(r + m) << 16) | (channel(g + m) << 8) | channel(b + m);
}

float rgb_hue_at(double ms, double period_ms) {
    if (!(period_ms > 0.0)) return 0.0f;
    double phase = std::fmod(ms, period_ms);
    if (phase < 0.0) phase += period_ms;
    return static_cast<float>(phase * 360.0 / period_ms);
}

} // namespace cae
