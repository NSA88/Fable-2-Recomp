#pragma once
#ifdef _WIN32
#include <windows.h>
#endif
#include "N7PadRouting.h"

namespace fable2::padmenu {
// An assigned keyboard isn't necessarily the active device. In combined
// mode the SDK remembers the last non-neutral device for guest user zero.
constexpr bool KeyboardPrompts(int choice, bool keyboard_active) {
  return choice == 0 || (Keyboard(choice) && keyboard_active);
}
constexpr int Cycle(int choice, int step) { return (choice + step + 5) % 5; }

#ifdef _WIN32
enum Action : unsigned {
  kToggle = 1, kCancel = 2, kApply = 4, kRow = 8, kPrev = 16, kNext = 32
};
inline std::atomic<unsigned> actions{0};
inline std::atomic<bool> capturing{false};
inline std::atomic<unsigned> previous_buttons{0};
inline std::atomic<unsigned long long> release_until{0};
inline void Post(unsigned action) { actions.fetch_or(action, std::memory_order_release); }
inline void BeginPanel() {
  previous_buttons.store(0xFFFF);
  capturing.store(true, std::memory_order_release);
}
inline bool Capturing() { return capturing.load(std::memory_order_acquire); }
inline void ReleasePanel() {
  // Do not leak the confirming key or mouse click into the game.
  release_until.store(GetTickCount64() + 160);
  capturing.store(false, std::memory_order_release);
}
inline bool Blocking() {
  if (Capturing()) return true;
  const auto until = release_until.load(std::memory_order_relaxed);
  if (!until) return false;
  if (GetTickCount64() < until) return true;
  auto expected = until;
  release_until.compare_exchange_strong(expected, 0);
  return false;
}
// The guest pad has already passed through XInput's assignment and deadzones.
constexpr unsigned PadAction(unsigned edge) {
  if (edge & 0x2000) return kCancel;  // B
  if (edge & 0x1000) return kApply;   // A
  if (edge & 3) return kRow;
  if (edge & 4) return kPrev;
  if (edge & 8) return kNext;
  return 0;
}
inline void ObservePad(unsigned buttons) {
  const unsigned edge = buttons & ~previous_buttons.exchange(buttons);
  if (unsigned action = PadAction(edge)) Post(action);
}
#else
inline bool Blocking() { return false; }
#endif
}  // namespace fable2::padmenu
