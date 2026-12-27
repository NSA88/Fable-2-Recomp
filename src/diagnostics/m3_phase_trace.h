// Local measurement only. State semantics follow @delta4o's tracker (#318,
// 3385e2d). Use the same monotonic clock as the existing Vulkan present log.
#pragma once

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <rex/cvar.h>
#include <windows.h>

namespace fable2::measure {
inline int64_t NowUs() {
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

// A new file per run, two independent append areas. The world and render
// threads never wait on one another or flush a file per frame. A complete
// record ends with a newline so an interrupted last write can be ignored.
inline constexpr size_t kArea = 4 * 1024 * 1024;
inline char* Mapping() {
  static char* const view = []() -> char* {
    wchar_t path[1024]{};
    const DWORD n = GetEnvironmentVariableW(L"FABLE2_M3_PHASES", path, 1024);
    if (n < 4 || n >= 1024 || (path[0] != L'D' && path[0] != L'd') || path[1] != L':' ||
        path[2] != L'\\') return nullptr;
    HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return nullptr;
    HANDLE map = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, 2 * kArea, nullptr);
    CloseHandle(file);
    if (!map) return nullptr;
    auto* p = static_cast<char*>(MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 2 * kArea));
    CloseHandle(map);
    return p;  // Process lifetime, including the title's hard exit.
  }();
  return view;
}

inline void Append(char* area, size_t& used, const char* line, int n) {
  if (n <= 0 || used + n >= kArea - 1) {
    area[kArea - 1] = '!';
    return;
  }
  std::memcpy(area + used, line, n);
  used += n;
}

inline void World(bool top, bool photo) {
  static size_t offset = 0;
  char row[48];
  const int n = std::snprintf(row, sizeof(row), "%lld,%c\n", static_cast<long long>(NowUs()),
                              photo ? 'P' : (top ? 'G' : 'M'));
  Append(Mapping(), offset, row, n);
}

inline void Settings() {
  char* data = Mapping();
  if (!data) return;
  static int64_t next = 0;
  const auto now = NowUs();
  if (now < next) return;
  static constexpr const char* keys[] = {
      "gpu_plugin", "resolution_scale", "window_width", "window_height", "fullscreen",
      "vsync", "frame_limit", "host_frame_limit", "swap_post_effect", "anisotropic_override",
      "frame_recorder", "audio_stereo_boost_percent"};
  static std::string last[sizeof(keys) / sizeof(*keys)];
  static size_t offset = 0;
  for (size_t i = 0; i < sizeof(keys) / sizeof(*keys); ++i) {
    auto value = rex::cvar::GetFlagByName(keys[i]);
    if (next && last[i] == value) continue;
    if (value.size() > 96 || value.find_first_of("\r\n,") != std::string::npos) value = "?";
    char row[192];
    const int n = std::snprintf(row, sizeof(row), "%lld,%s,%s\n",
                                static_cast<long long>(now), keys[i], value.c_str());
    Append(data + kArea, offset, row, n);
    last[i] = value;
  }
  next = now + 1000000;
}
}  // namespace fable2::measure
