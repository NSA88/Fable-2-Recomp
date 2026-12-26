#pragma once

namespace fable2::lighting {

// The light update writes multipliers relative to 1. Apply this to its
// clamped brightness and variable reach only, before camera distance fade.
// Never scale the evolving random state or feed the result into the next tick.
constexpr float HalfModulation(double factor) noexcept {
  return static_cast<float>((1.0 + factor) * 0.5);
}

}  // namespace fable2::lighting
