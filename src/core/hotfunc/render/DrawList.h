#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <utility>

namespace fable::scene {

// The other 20 bytes stay in guest byte order. Equal depths can overlap on
// screen, so even the permutation of equivalent entries must match the guest.
class DrawList {
  struct Entry {
    uint8_t bytes[24];
    float depth() const {
      uint32_t bits;
      std::memcpy(&bits, bytes + 16, sizeof(bits));
      if constexpr (std::endian::native == std::endian::little)
        bits = __builtin_bswap32(bits);
      return std::bit_cast<float>(bits);
    }
  };

  uint8_t* data;
  Entry read(int i) const {
    Entry result;
    std::memcpy(&result, data + i * sizeof(Entry), sizeof(Entry));
    return result;
  }
  void write(int i, const Entry& entry) {
    std::memcpy(data + i * sizeof(Entry), &entry, sizeof(Entry));
  }
  bool less(int i, int j) const { return read(i).depth() < read(j).depth(); }
  void exchange(int i, int j) {
    if (i == j) return;
    auto entry = read(i);
    write(i, read(j));
    write(j, entry);
  }
  void median(int a, int b, int c) {
    if (less(b, a)) exchange(a, b);
    if (less(c, b)) {
      exchange(b, c);
      if (less(b, a)) exchange(a, b);
    }
  }

  std::pair<int, int> partition(int first, int end) {
    int n = end - first, mid = first + n / 2, last = end - 1;
    if (n > 41) {
      int step = n / 8;
      median(first, first + step, first + 2 * step);
      median(mid - step, mid, mid + step);
      median(last - 2 * step, last - step, last);
      median(first + step, mid, last - step);
    } else {
      median(first, mid, last);
    }
    // The central band [a,b) grows in both directions. Compare both ways,
    // including unordered values. The pivot itself may move during a swap.
    int a = mid, b = mid + 1;
    while (a > first && !less(a - 1, a) && !less(a, a - 1)) --a;
    while (b < end && !less(a, b) && !less(b, a)) ++b;
    int left = a, right = b;
    for (;;) {
      while (right < end) {
        if (less(a, right)) ++right;
        else if (less(right, a)) break;
        else exchange(b++, right++);
      }
      while (left > first) {
        if (less(left - 1, a)) --left;
        else if (less(a, left - 1)) break;
        else exchange(--a, --left);
      }
      if (left == first) {
        if (right == end) return {a, b};
        if (b != right) exchange(a, b);
        ++b;
        exchange(a++, right++);
      } else if (right == end) {
        --left;
        --a;
        if (left != a) exchange(left, a);
        exchange(a, --b);
      } else {
        exchange(--left, right++);
      }
    }
  }

  void adjust(int start, int top, int n, Entry value) {
    int hole = top;
    for (int child = 2 * hole + 1; child < n; child = 2 * hole + 1) {
      if (child + 1 < n && !less(start + child + 1, start + child)) ++child;
      write(start + hole, read(start + child));
      hole = child;
    }
    while (hole > top) {
      int parent = (hole - 1) / 2;
      if (!(read(start + parent).depth() < value.depth())) break;
      write(start + hole, read(start + parent));
      hole = parent;
    }
    write(start + hole, value);
  }

  void sort(int first, int end, int budget) {
    while (end - first > 32) {
      if (!budget) {
        int n = end - first;
        for (int i = n / 2; i-- > 0;) adjust(first, i, n, read(first + i));
        while (--n > 0) {
          auto next = read(first + n);
          write(first + n, read(first));
          adjust(first, 0, n, next);
        }
        return;
      }
      auto [a, b] = partition(first, end);
      budget = budget / 2 + budget / 4;
      if (a - first < end - b) {
        sort(first, a, budget);
        first = b;
      } else {
        sort(b, end, budget);
        end = a;
      }
    }
    for (int i = first + 1; i < end; ++i) {
      auto entry = read(i);
      const auto key = entry.depth();
      // Retain the guest's first comparison even with unordered keys.
      // Sorted runs need no writes. For long insertions, shift once.
      int j = i;
      if (key < read(first).depth()) {
        j = first;
      } else {
        while (j > first && key < read(j - 1).depth()) --j;
        if (j == i) continue;
      }
      if (i - j <= 3) {
        for (int k = i; k > j; --k) write(k, read(k - 1));
      } else {
        auto* start = data + j * sizeof(Entry);
        std::memmove(start + sizeof(Entry), start, (i - j) * sizeof(Entry));
      }
      write(j, entry);
    }
  }

 public:
  explicit DrawList(uint8_t* begin) : data(begin) {}
  void run(int count, int budget) { sort(0, count, budget); }
};

}  // namespace fable::scene
