#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

namespace fable2::console {

// The scenario runner publishes one complete file by rename and waits for
// removal before sending another one. Windows may briefly deny access to
// the published file. Leave it for the next poll on any incomplete read.
// Enqueue only after successful removal, so a failed removal cannot replay it.
inline std::optional<std::string> TakeInput(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) return std::nullopt;
  std::string text;
  {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return std::nullopt;
    const std::streamoff bytes = file.tellg();
    if (bytes < 0 || static_cast<std::uintmax_t>(bytes) > text.max_size()) return std::nullopt;
    text.resize(static_cast<size_t>(bytes));
    file.seekg(0);
    if (!file.read(text.data(), bytes)) return std::nullopt;
  }
  if (!std::filesystem::remove(path, ec)) return std::nullopt;
  return text;
}

}  // namespace fable2::console
