#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

namespace fable2::lighting {

// Draw-local values for the halo quad. Never edit the light instance, which
// is also used for deferred lighting, shadow projection and particle effects.
struct HaloScales {
  float size = 1.0f;
  float brightness = 1.0f;
};

// Both the lantern and tavern fire templates have warm, animated emission.
// There is no unique entity id at this draw. Use unmodulated light colour,
// never a texture page, instantaneous intensity or a particular draw order.
template <typename ReadWord>
inline HaloScales LocalFireHalo(uint32_t light, uint32_t view, ReadWord read) {
  if (!light || !view || light > UINT32_MAX - 299u || view > UINT32_MAX - 91u) return {};
  const auto scalar = [&](uint32_t address) { return std::bit_cast<float>(read(address)); };
  const float red = scalar(light + 208);
  const float green = scalar(light + 212);
  const float blue = scalar(light + 216);
  if (!(red > green && green > blue && blue >= 0.0f && std::isfinite(red))) return {};
  const float rate = scalar(light + 232);
  const float flicker = scalar(light + 224);
  const float reach = scalar(light + 228);
  if (!(rate > 0.0f && (flicker > 0.0f || reach > 0.0f)) ||
      !std::isfinite(rate) || !std::isfinite(flicker) || !std::isfinite(reach)) return {};

  // 821F0918 uses the light centre (+288) and the render eye (+80).
  // Its cached distance (+456) is not refreshed for every light. Compute
  // it per view here, including when the light's own fade is disabled.
  const float dx = scalar(light + 288) - scalar(view + 80);
  const float dy = scalar(light + 292) - scalar(view + 84);
  const float dz = scalar(light + 296) - scalar(view + 88);
  const float d2 = dx * dx + dy * dy + dz * dz;
  if (!std::isfinite(d2)) return {};

  constexpr float start = 10.0f, end = 42.0f;
  constexpr float size = 0.72f, intensity = 0.60f;
  if (d2 <= start * start) return {size, intensity};
  if (d2 >= end * end) return {size, 0.0f};
  // Keep the angular falloff of the world-space quad. Fade its additive
  // contribution with zero slope at both ends, preserving the guest fade.
  const float t = (end - std::sqrt(d2)) / (end - start);
  return {size, intensity * t * t * (3.0f - 2.0f * t)};
}

}  // namespace fable2::lighting
