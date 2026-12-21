#pragma once
#include <atomic>
#include <cstdint>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <filesystem>
#include <string>
#endif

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

#ifdef _WIN32
// The launcher supplies an absolute path. Keep it in UTF-16 from the process
// environment to the file APIs, including non-ASCII profile names.
inline const std::filesystem::path& SettingsFile() {
  static const auto file = []() -> std::filesystem::path {
    constexpr wchar_t name[] = L"FABLE_N7_PAD_FILE";
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const DWORD n = GetEnvironmentVariableW(name, value.data(), size);
    if (!n || n >= size) return {};
    value.resize(n);
    std::filesystem::path path(value);
    path.make_preferred();
    if (path.is_absolute() && path.native().size() >= MAX_PATH - 48 &&
        !path.native().starts_with(L"\\\\?\\") && !path.native().starts_with(L"\\\\.\\")) {
      auto full = path.lexically_normal().native();
      return full.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + full.substr(2) : L"\\\\?\\" + full;
    }
    return path;
  }();
  return file;
}

inline bool SettingsPathValid(const std::filesystem::path& file) {
  return file.is_absolute() && file.has_filename() && file.filename() != L"." &&
         file.filename() != L".." && !file.native().starts_with(L"\\\\.\\") &&
         file.filename().native().find(L':') == std::wstring::npos;
}

// Never truncate the active settings. Publish a complete replacement from
// the same directory, then and only then change the in-memory assignment.
inline bool SaveChoices(int p1, int p2) {
  const auto& file = SettingsFile();
  if (file.empty()) return true;  // In-memory controls without a launcher.
  if (!SettingsPathValid(file)) return false;
  const auto dir = file.parent_path();
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return false;
  const auto temp = dir / (L".n7-pads-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                           std::to_wstring(GetTickCount64()) + L".tmp");
  HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  const char data[]{char('0' + p1), char('0' + p2), '\n'};
  DWORD count = 0;
  bool ready = WriteFile(h, data, sizeof(data), &count, nullptr) && count == sizeof(data) &&
               FlushFileBuffers(h);
  if (!CloseHandle(h)) ready = false;
  if (ready && MoveFileExW(temp.c_str(), file.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(temp.c_str());
  return false;
}
#endif

inline uint32_t Initial() {
#ifdef _WIN32
  const auto& file = SettingsFile();
  if (SettingsPathValid(file)) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
      char data[5]{};
      DWORD n = 0;
      const bool read = ReadFile(h, data, sizeof(data), &n, nullptr) != FALSE;
      CloseHandle(h);
      const bool complete = n == 2 || (n == 3 && data[2] == '\n') ||
                            (n == 4 && data[2] == '\r' && data[3] == '\n');
      const int a = data[0] - '0', b = data[1] - '0';
      if (read && complete && Valid(a, b)) return Pack(a, b);
    }
  }
#endif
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
#ifdef _WIN32
  if (!SaveChoices(p1, p2)) return false;
#endif
  state.store(Pack(p1,p2), std::memory_order_release);
  return true;
}
}  // namespace fable2::padmenu
