#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace fable2::padmenu {
// Choices are published in one word: an input poll never combines the old
// first slot with the new second slot. Keyboard + pad is a single choice.
inline bool Enabled() {
  static const bool result = [] {
    const char* flag = std::getenv("FABLE_N7_PADS");
    return flag && flag[0] == '1' && flag[1] == '\0';
  }();
  return result;
}
constexpr bool Keyboard(int choice) { return !choice || choice == 3 || choice == 4; }
constexpr int Controller(int choice) { return choice > 2 ? choice - 2 : choice; }
constexpr bool Valid(int p1, int p2) {
  return p1 >= 0 && p1 <= 4 && p2 >= 0 && p2 <= 4 &&
         (!Controller(p1) || Controller(p1) != Controller(p2));
}
constexpr uint32_t Pack(int p1, int p2) {
  return uint32_t(p1) | (uint32_t(p2) << 8);
}
constexpr int At(uint32_t pair, unsigned user) {
  return user < 2 ? int((pair >> (user * 8)) & 255) : 0;
}
inline const char* SettingsFile() {
  const char* path = std::getenv("FABLE_N7_PAD_FILE");
  return path && (path[0]=='D' || path[0]=='d') && path[1]==':' &&
         (path[2]=='\\' || path[2]=='/') ? path : nullptr;
}
inline uint32_t Initial() {
  if (const char* path = SettingsFile()) {
    if (FILE* f = std::fopen(path, "rb")) {
      int a = std::fgetc(f), b = std::fgetc(f);
      std::fclose(f);
      if (Valid(a-'0', b-'0')) return Pack(a-'0', b-'0');
    }
  }
  return Pack(3, 2);
}
inline std::atomic<uint32_t>& State() {
  static std::atomic<uint32_t> state{Initial()};
  return state;
}
inline uint32_t Choices() { return State().load(std::memory_order_acquire); }
inline int GetChoice(int user) { return At(Choices(), unsigned(user)); }
inline bool Apply(int p1, int p2) {
  if (!Valid(p1,p2)) return false;
  auto& state = State();
  if (const char* path = SettingsFile()) {
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    bool ok = std::fprintf(f, "%d%d\n", p1, p2) == 3;
    if (std::fclose(f) != 0 || !ok) return false;
  }
  state.store(Pack(p1,p2), std::memory_order_release);
  return true;
}
}  // namespace fable2::padmenu
