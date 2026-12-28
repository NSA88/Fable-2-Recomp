#include <array>
#include <limits>
#include "../../src/core/hotfunc/render/LocalFireHalo.h"
#include "catch_amalgamated.hpp"
#include "../../src/core/hotfunc/render/LightModulation.h"

TEST_CASE("Light flicker halves both excursions around the authored value") {
  using fable2::lighting::HalfModulation;
  CHECK(HalfModulation(1.0) == 1.0f);
  CHECK(HalfModulation(0.0) == 0.5f);
  CHECK(HalfModulation(2.0) == 1.5f);
  for (int step = -128; step <= 128; ++step) {
    const double state = step / 128.0;
    for (double strength : {0.0, 0.125, 0.5, 1.0}) {
      const auto scaled = HalfModulation(1.0 + strength * state);
      CHECK(2.0 * (scaled - 1.0) == strength * state);
    }
  }
}

TEST_CASE("Independent light targets use monotonic time and meet continuously") {
  namespace light = fable2::lighting;
  for (uint32_t id : {0x81000000u, 0x81000200u, 0xe0008400u}) {
    const auto key = light::detail::Mix(id);
    const auto phase = 2500 + key % 2500;
    for (uint64_t slot = 2; slot < 100; ++slot) {
      const auto a = light::detail::Target(key, slot);
      const auto b = light::detail::Target(key, slot + 1);
      const auto span = b.ms - a.ms;
      CHECK(span >= 2000);
      CHECK(span <= 3000);
      const auto at = a.ms - phase;
      CHECK(light::detail::Curve(id, at) == a.value);
      CHECK(std::abs(light::detail::Curve(id, at - 1) - a.value) < 0.000002);
      CHECK(std::abs(light::detail::Curve(id, at + 1) - a.value) < 0.000002);
      const auto mid = light::detail::Curve(id, at + span / 2);
      CHECK(std::abs(mid - (a.value + b.value) * 0.5) < 0.001);
    }
  }
  CHECK(light::detail::Curve(0x81000000u, 3000) != light::detail::Curve(0x81000200u, 3000));
  CHECK(light::RealtimeSample(1, -0.25, 0, 1, 1) == -0.25);
  CHECK(light::RealtimeSample(1, 0.125, 0.5, 0, 0) == 0.125);
  CHECK(std::abs(light::RealtimeSample(1, 0.5, 0.1, 1, 1)) <= std::sqrt(0.1 / 1.9));
}

TEST_CASE("Only the animated warm halo scales, independently for each view") {
  using fable2::lighting::LocalFireHalo;
  constexpr uint32_t light = 16, view = 512;
  std::array<float, 160> words{};
  auto set = [&](uint32_t addr, float v) { words.at(addr / 4) = v; };
  auto read = [&](uint32_t addr) { return std::bit_cast<uint32_t>(words.at(addr / 4)); };
  auto draw = [&] { return LocalFireHalo(light, view, read); };
  set(light + 208, 1.45f);
  set(light + 212, 1.45f * 147 / 255);
  set(light + 216, 1.45f * 35 / 255);
  set(light + 224, 0.23f);
  set(light + 228, 0.21f);
  set(light + 232, 0.21f);
  set(light + 288, 130.0f);
  set(light + 292, -44.0f);
  set(light + 296, 3.0f);
  set(view + 80, 124.0f);
  set(view + 84, -52.0f);
  set(view + 88, 3.0f);

  SECTION("Near and far endpoints, smooth midpoint and unchanged light data") {
    const auto before = words;
    CHECK(draw().size == 0.72f);
    CHECK(draw().brightness == 0.60f);
    CHECK(words == before);
    set(view + 80, 130.0f);
    set(view + 84, -44.0f);
    set(view + 88, 29.0f);
    CHECK(std::abs(draw().brightness - 0.30f) < 1e-6f);
    float previous = 0.6f;
    for (int i = 0; i <= 500; ++i) {
      set(view + 88, 3.0f + i * 0.1f);
      const auto now = draw();
      REQUIRE(now.brightness <= previous);
      REQUIRE(now.brightness >= 0.0f);
      if (i >= 420) REQUIRE(now.brightness == 0.0f);
      previous = now.brightness;
    }
  }
  SECTION("A warm tavern light also works without reach modulation") {
    set(light + 212, 83 / 255.0f);
    set(light + 216, 27 / 255.0f);
    set(light + 228, 0.0f);
    CHECK(draw().size == 0.72f);
    set(light + 224, 0.0f);
    CHECK(draw().size == 1.0f);
    CHECK(draw().brightness == 1.0f);
  }
  SECTION("Neutral, blue, static and invalid inputs stay on the original path") {
    auto unchanged = [&] {
      CHECK(draw().size == 1.0f);
      CHECK(draw().brightness == 1.0f);
    };
    set(light + 216, 1.45f);
    unchanged();
    set(light + 212, 1.45f);
    unchanged();
    set(light + 212, 0.5f);
    set(light + 216, 0.0f);
    set(light + 232, 0.0f);
    unchanged();
    set(light + 232, 0.1f);
    set(view + 80, std::numeric_limits<float>::quiet_NaN());
    unchanged();
    CHECK(LocalFireHalo(light, 0, read).size == 1.0f);
    CHECK(LocalFireHalo(0xffffffffu, view, read).brightness == 1.0f);
  }
}
