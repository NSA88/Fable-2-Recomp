// Standalone C++20 test. No game files or GPU are needed.
#include "../../src/input/N7PanelState.h"
#include <cassert>
#include <initializer_list>
#include <rex/input/state_merge.h>

using namespace fable2::padmenu;

int main() {
  for (int p1 = 0; p1 <= 4; ++p1) {
    for (int p2 = 0; p2 <= 4; ++p2) {
      const auto pair = Pack(p1, p2);
      assert(At(pair, 0) == p1 && At(pair, 1) == p2);
      assert(Valid(p1, p2) == (!p1 || !p2 || (p1 % 2 != p2 % 2)));
      // P2's reservation never overrides the active P1 device.
      assert(KeyboardPrompts(At(pair, 0), false) == (p1 == 0));
      assert(KeyboardPrompts(At(pair, 0), true) == (!p1 || p1 > 2));
      assert(Cycle(Cycle(p1, -1), 1) == p1);
    }
  }
  // Use the real SDK's controller tracker to test both transitions, including
  // a held key, neutral polls and a second device assigned to the other user.
  using namespace rex::input;
  constexpr auto keyboard = DeviceId{1}, pad = DeviceId{2}, other = DeviceId{3};
  ActiveDeviceTracker tracker;
  X_INPUT_GAMEPAD input{};
  auto keyboard_icons = [&] { return KeyboardPrompts(3, tracker.Active(0) == keyboard); };
  assert(!keyboard_icons());
  input.thumb_ly = 32767;
  tracker.Observe(0, keyboard, input);
  assert(keyboard_icons());
  input.thumb_ly = 4100;
  tracker.Observe(0, pad, input);
  assert(keyboard_icons());
  input = {};
  input.buttons = X_INPUT_GAMEPAD_DPAD_DOWN;
  tracker.Observe(0, pad, input);
  tracker.Observe(0, keyboard, {});
  tracker.Observe(1, other, input);
  assert(!keyboard_icons());
  tracker.Observe(0, keyboard, input);
  assert(keyboard_icons());
  input = {};
  input.right_trigger = 180;
  tracker.Observe(0, pad, input);
  assert(!keyboard_icons());
  assert(!Valid(-1, 0) && !Valid(0, 5));
  assert(Cycle(0, -1) == 4 && Cycle(4, 1) == 0);
#ifdef _WIN32
  assert(!Blocking());
  BeginPanel();
  assert(Capturing() && Blocking());
  ObservePad(0x1000);  // opening with A held must not immediately save
  assert(actions.exchange(0) == 0);
  for (unsigned button : {1u, 2u, 4u, 8u, 0x1000u, 0x2000u}) {
    ObservePad(0);
    ObservePad(button);
    const auto expected = button <= 2 ? kRow : button == 4 ? kPrev :
                          button == 8 ? kNext : button == 0x1000 ? kApply : kCancel;
    assert(actions.exchange(0) == expected);
    ObservePad(button);
    assert(actions.exchange(0) == 0);
  }
  ReleasePanel();
  assert(!Capturing());
  release_until.store(1);
  assert(!Blocking());
#endif
  return 0;
}
