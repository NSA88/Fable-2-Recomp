// Finds where prompt textures sit in guest memory: one pass over memory for
// any number of textures, trying only 4 KB aligned addresses because Xenos
// texture base addresses are 4 KB aligned.
#ifndef FABLE2_CORE_KEYCAP_TEXTURE_SCAN_H
#define FABLE2_CORE_KEYCAP_TEXTURE_SCAN_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fable2::keycap {

struct ScanTarget {
  std::vector<uint8_t> bytes;  // the exact bytes to find
  int found = 0;
  uint64_t offsets[4] = {0, 0, 0, 0};  // byte offsets from the start of memory
};

inline constexpr uint64_t kTextureAlignment = 0x1000;

// Offset of the first 8-byte window that isn't one repeated byte, so the quick
// check rejects blank pages.
inline size_t DistinctiveWindow(const std::vector<uint8_t>& bytes) {
  for (size_t k = 0; k + 8 <= bytes.size(); ++k)
    if (std::memcmp(bytes.data() + k, bytes.data() + k + 1, 7) != 0) return k;
  return 0;
}

// A single shared probe per 4 KB page. Choose an offset where as many icons
// as possible contain actual artwork (their top-left corners are often blank).
// The probe and per-icon key are only filters, never sufficient for a match.
inline size_t ProbeOffset(const std::vector<ScanTarget>& targets) {
  size_t limit = kTextureAlignment;
  for (const auto& t : targets)
    if (t.bytes.size() >= 8) limit = std::min(limit, t.bytes.size());
  size_t best = 0, score = 0;
  for (size_t pos = 0; pos + 8 <= limit; pos += 64) {
    size_t n = 0;
    for (const auto& t : targets)
      if (t.bytes.size() >= 8 &&
          std::memcmp(t.bytes.data() + pos, t.bytes.data() + pos + 1, 7) != 0)
        ++n;
    if (n > score) best = pos, score = n;
    if (n == targets.size()) break;
  }
  return best;
}

// Records up to four places each target occurs. All-zero targets are skipped:
// they would match any blank page. The optional mask covers only candidate
// base pages, so larger textures can still span several allocations.
inline void FindAll(const uint8_t* memory, uint64_t size, std::vector<ScanTarget>& targets,
                    const std::vector<uint8_t>& pages = {}) {
  if (targets.empty()) return;
  struct Search {
    ScanTarget* target;
    size_t key;
    uint64_t probe;
  };
  const auto probe_offset = ProbeOffset(targets);
  auto probe_at = [probe_offset](const uint8_t* p) {
    uint64_t value;
    std::memcpy(&value, p + probe_offset, sizeof(value));
    return value;
  };
  auto bucket = [](uint64_t value) { return (value * 0x9E3779B97F4A7C15ull) >> 56; };
  std::array<std::vector<Search>, 256> searches;
  for (auto& t : targets) {
    t.found = 0;
    const bool blank = std::all_of(t.bytes.begin(), t.bytes.end(), [](uint8_t v) { return v == 0; });
    if (t.bytes.size() < 8 || blank) continue;
    const auto probe = probe_at(t.bytes.data());
    searches[bucket(probe)].push_back({&t, DistinctiveWindow(t.bytes), probe});
  }
  for (uint64_t off = 0; off + probe_offset + 8 <= size; off += kTextureAlignment) {
    const auto page = off / kTextureAlignment;
    if (page < pages.size() && !pages[page]) continue;
    const auto probe = probe_at(memory + off);
    for (const auto& [t, key, expected] : searches[bucket(probe)]) {
      const auto& b = t->bytes;
      if (expected != probe || t->found == 4 || b.size() > size - off) continue;
      if (std::memcmp(memory + off + key, b.data() + key, 8) != 0) continue;
      if (std::memcmp(memory + off, b.data(), b.size()) == 0) t->offsets[t->found++] = off;
    }
  }
}

}  // namespace fable2::keycap

#endif  // FABLE2_CORE_KEYCAP_TEXTURE_SCAN_H
