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
