#pragma once

#include <cstdint>
#include <cstdlib>

namespace fable2::streaming {

inline bool NativeTextureHeapEnabled() {
  static const bool enabled = [] {
    const char* off = std::getenv("FABLE_M1_NO_TEXTURE_HEAP");
    return !(off && off[0] == '1' && off[1] == '\0');
  }();
  return enabled;
}

// The heap stores 16-bit indices into 12-byte tree nodes. Moving an equal
// weight changes the tree, so the exact tie rules and reloads matter.
// These helpers run inside the original functions, after append or removal.
// The guest still owns the array, capacity changes, and entry/exit code.

inline void SiftTextureUp(PPCContext& ctx, uint8_t* base, PPCXERRegister& xer,
                          PPCCRRegister& cr6) {
  // The caller has already checked that at least two elements are present.
  uint32_t child = ctx.r10.u32 - 1;
  uint32_t array = ctx.r11.u32;
  const uint32_t tree = REX_LOAD_U32(0x83491BCCu);
  const uint32_t vector = ctx.r31.u32;
  // Only an odd starting position reuses the caller's array pointer.
  bool first_odd = (child & 1) != 0;
  for (;;) {
    if (!first_odd) array = REX_LOAD_U32(vector + 4);
    const uint32_t table = REX_LOAD_U32(tree + 20);
    const uint32_t parent = (child - 1) / 2;
    const uint32_t child_offset = 2 * child;
    const uint32_t parent_offset = 2 * parent;
    const uint32_t child_id = REX_LOAD_U16(array + child_offset);
    const uint32_t parent_id = REX_LOAD_U16(array + parent_offset);
    const uint64_t child_node = uint64_t(table) + 12 * child_id;
    const uint64_t parent_node = uint64_t(table) + 12 * parent_id;
    const uint32_t child_weight = REX_LOAD_U32(uint32_t(child_node) + 4);
    const uint32_t parent_weight = REX_LOAD_U32(uint32_t(parent_node) + 4);
    const bool move = parent_weight >= child_weight;
    uint32_t parent_value = parent_weight, child_value = child_weight;
    if (move) {
      // Read both indices again before the two volatile stores.
      parent_value = REX_LOAD_U16(array + parent_offset);
      child_value = REX_LOAD_U16(array + child_offset);
      REX_STORE_U16(array + child_offset, uint16_t(parent_value));
      REX_STORE_U16(array + parent_offset, uint16_t(child_value));
      if (parent) {
        child = parent;
        first_odd = false;
        continue;
      }
    }

    if (move) cr6.compare<uint32_t>(parent, 0, xer);
    else cr6.compare<uint32_t>(parent_weight, child_weight, xer);
    ctx.r3.u64 = tree;
    ctx.r10.u64 = parent;
    ctx.r11.u64 = array;
    if (first_odd) {
      ctx.r4.u64 = child_weight;
      ctx.r5.u64 = parent_offset;
      ctx.r6.u64 = child_offset;
      ctx.r7.u64 = parent_node;
      ctx.r8.u64 = move ? uint64_t(child_value) : child_node;
      ctx.r9.u64 = parent_value;
    } else {
      ctx.r4.u64 = parent_node;
      ctx.r5.u64 = child_offset;
      ctx.r6.u64 = parent_offset;
      ctx.r7.u64 = child_node;
      ctx.r8.u64 = move ? child_value : parent_weight;
      ctx.r9.u64 = move ? parent_value : child_weight;
    }
    return;
  }
}

inline void SiftTextureDown(PPCContext& ctx, uint8_t* base, PPCXERRegister& xer,
                            PPCCRRegister& cr6) {
  const uint32_t vector = ctx.r4.u32;
  const uint32_t tree = ctx.r29.u32;
  uint32_t index = ctx.r9.u32;
  // The previous left-child address and weight survive a leaf exit.
  uint64_t left_address = ctx.r5.u64, left_weight = ctx.r6.u64;
  uint32_t array, end, position;
  uint64_t left, right;
  for (;;) {
    position = 2 * index;
    left = uint64_t(position) + 1;
    right = left + 1;
    array = REX_LOAD_U32(vector + 4);
    end = REX_LOAD_U32(vector + 8);
    uint32_t bytes = end - array;
    xer.ca = (bytes >> 31) && (bytes & 1);
    if (uint32_t(right) >= uint32_t(int32_t(bytes) >> 1)) {
      // The one-child path takes a fresh snapshot of both bounds.
      array = REX_LOAD_U32(vector + 4);
      end = REX_LOAD_U32(vector + 8);
      bytes = end - array;
      xer.ca = (bytes >> 31) && (bytes & 1);
      const int32_t count = int32_t(bytes) >> 1;
      if (uint32_t(left) >= uint32_t(count)) {
        cr6.compare<uint32_t>(uint32_t(left), uint32_t(count), xer);
        ctx.r5.u64 = left_address;
        ctx.r6.u64 = left_weight;
        ctx.r7.s64 = count;
        ctx.r8.u64 = uint64_t(end) - array;
        ctx.r9.u64 = index;
        ctx.r10.u64 = end;
      } else {
        const uint32_t table = REX_LOAD_U32(tree + 20);
        const uint32_t offset = uint32_t(left) * 2;
        const uint32_t parent_id = REX_LOAD_U16(array + position);
        const uint32_t left_id = REX_LOAD_U16(array + offset);
        const uint64_t parent_node = uint64_t(table) + 12 * parent_id;
        const uint64_t left_node = uint64_t(table) + 12 * left_id;
        uint32_t a = REX_LOAD_U32(uint32_t(parent_node) + 4);
        uint32_t b = REX_LOAD_U32(uint32_t(left_node) + 4);
        cr6.compare<uint32_t>(a, b, xer);
        if (a >= b) {
          a = REX_LOAD_U16(array + position);
          b = REX_LOAD_U16(array + offset);
          REX_STORE_U16(array + offset, uint16_t(a));
          REX_STORE_U16(array + position, uint16_t(b));
        }
        ctx.r4.u64 = left_node;
        ctx.r5.u64 = parent_node;
        ctx.r6.u64 = offset;
        ctx.r7.u64 = position;
        ctx.r8.u64 = 12 * left_id;
        ctx.r9.u64 = b;
        ctx.r10.u64 = a;
      }
      break;
    }

    uint32_t table = REX_LOAD_U32(tree + 20);
    left_address = uint64_t(array) + uint32_t(left) * 2;
    const uint32_t parent_offset = 12 * REX_LOAD_U16(array + position);
    const uint32_t left_offset = 12 * REX_LOAD_U16(uint32_t(left_address));
    const uint32_t parent_weight = REX_LOAD_U32(table + parent_offset + 4);
    left_weight = REX_LOAD_U32(table + left_offset + 4);
    const uint32_t right_address = array + uint32_t(right) * 2;
    if (parent_weight < left_weight) {
      table = REX_LOAD_U32(tree + 20);
      const uint32_t right_offset = 12 * REX_LOAD_U16(right_address);
      const uint32_t current = REX_LOAD_U32(table + parent_offset + 4);
      const uint32_t other = REX_LOAD_U32(table + right_offset + 4);
      if (current < other) {
        cr6.compare<uint32_t>(current, other, xer);
        ctx.r5.u64 = left_address;
        ctx.r6.u64 = current;
        ctx.r7.u64 = other;
        ctx.r8.u64 = uint64_t(table) + right_offset;
        ctx.r9.u64 = left_offset;
        ctx.r10.u64 = right_offset;
        break;
      }
    }
    // A strict preference for the right child preserves left-first ties.
    table = REX_LOAD_U32(tree + 20);
    const uint32_t right_id = REX_LOAD_U16(right_address);
    left_weight = REX_LOAD_U32(table + left_offset + 4);
    const uint32_t right_weight = REX_LOAD_U32(table + 12 * right_id + 4);
    const bool prefer_right = right_weight < left_weight;
    const uint32_t selected = prefer_right ? right_address : uint32_t(left_address);
    const uint16_t parent_id = REX_LOAD_U16(array + position);
    const uint16_t selected_id = REX_LOAD_U16(selected);
    REX_STORE_U16(selected, parent_id);
    REX_STORE_U16(array + position, selected_id);
    index = uint32_t(prefer_right ? right : left);
  }
  ctx.r11.u64 = array;
  ctx.r28.u64 = position;
  ctx.r30.u64 = left;
  ctx.r31.u64 = right;
}

}  // namespace fable2::streaming
