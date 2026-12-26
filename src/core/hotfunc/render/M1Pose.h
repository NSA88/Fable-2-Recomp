// Accelerate ordinary pose streams inside the recursive animation controller.
// These entry points run before the loop labels. The original loop always
// executes at least its final iteration, restoring guest temporaries and flags.
#pragma once
#include <cstdint>
#include <cstring>

#if defined(__clang__) && defined(__AVX2__) && !defined(__FAST_MATH__)
#include <immintrin.h>
#endif

namespace fable2::pose::controller {

constexpr uint32_t stride = 48;
constexpr uint32_t max_bones = 1024;

// Use only linear, non-physical views with no MMIO or wrap. Keep a null
// page and any unaligned record on the guest path.
inline bool Linear(uint32_t p, uint32_t n) {
  return p >= 0x1000 && !(p & 15u) && n && n <= stride * max_bones &&
         (p <= 0x7f000000u - n || (p >= 0x80000000u && p <= 0x90000000u - n));
}
inline bool Separate(uint32_t a, uint32_t na, uint32_t b, uint32_t nb) {
  return uint64_t(a) + na <= b || uint64_t(b) + nb <= a;
}
inline bool Enabled() {
#if defined(FABLE2_DISABLE_NATIVE_POSE_CONTROLLER) || defined(REXGLUE_PROFILE_GUEST_FUNCTIONS)
  return false;
#elif defined(FABLE2_FUNC_TRACE_HOOKED)
  return !fable2::functrace::enabled();
#else
  return true;
#endif
}

// The default pose pointer at +144 is reread by the guest for each bone.
// Hoist it only if neither the slot nor its input can be changed by this copy.
inline void DefaultPose(PPCContext& ctx, uint8_t* base) {
  const uint32_t count = ctx.r7.u32;
  if (!Enabled() || count < 2 || count > max_bones || ctx.r9.u64 != 0) return;
  const uint32_t n = count * stride;
  const uint32_t dst = ctx.r17.u32;
  const uint32_t slot = ctx.r14.u32 + 144;
  if (!Linear(dst, n) || ctx.r14.u32 > 0xffffff60u || !Linear(slot, 16) ||
      !Separate(dst, n, slot, 4)) return;
  const uint32_t src = REX_LOAD_U32(slot);
  if (!Linear(src, n) || !Separate(src, n, dst, n)) return;
  std::memcpy(REX_RAW_ADDR(dst), REX_RAW_ADDR(src), n - stride);
  ctx.r9.u64 += n - stride;
  ctx.r7.u64 -= count - 1;
}

// A different branch constructs one record on the guest stack, then
// replicates it until r8 reaches r7. Do not reinterpret its bit patterns.
inline void RepeatedPose(PPCContext& ctx, uint8_t* base) {
  const uint32_t dst = ctx.r8.u32;
  const uint32_t n = ctx.r7.u32 - dst;
  const uint32_t src = ctx.r1.u32 + 208;
  if (!Enabled() || n < 2 * stride || n % stride || !Linear(dst,n) ||
      ctx.r1.u32 > 0xffffff00u || !Linear(src,stride) ||
      !Separate(src,stride,dst,n)) return;
  auto* out = REX_RAW_ADDR(dst);
  const auto* record = REX_RAW_ADDR(src);
  for (uint32_t i = 0; i < n - stride; i += stride)
    std::memcpy(out + i, record, stride);
  ctx.r8.u64 += n - stride;
}

#if defined(__clang__) && defined(__AVX2__) && !defined(__FAST_MATH__)
inline bool OriginalBlend() {
#if defined(__APPLE__)
  return false;
#else
  static const bool original = [] {
    auto* volatile call = &Pose_BlendBone_8222E5D0;
    auto* volatile reference = &__imp__Pose_BlendBone_8222E5D0;
    return call == reference;
  }();
  return original;
#endif
}

inline bool Masked(const PPCContext& ctx) {
  // Honour trapping modes and unexpected differences in host FP controls.
  const unsigned host = _mm_getcsr();
  return (host & 0x1f80u) == 0x1f80u &&
         ((host ^ ctx.fpscr.csr) & 0xffc0u) == 0;
}
inline __m256i Reverse() {
  return _mm256_broadcastsi128_si256(
      _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL)));
}
inline __m256 ReadTwo(const uint8_t* p) {
  const auto lo = _mm_load_si128(reinterpret_cast<const __m128i*>(p));
  const auto hi = _mm_load_si128(reinterpret_cast<const __m128i*>(p + stride));
  return _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_set_m128i(hi, lo), Reverse()));
}
inline void WriteTwo(uint8_t* p, __m256 v) {
  const auto words = _mm256_shuffle_epi8(_mm256_castps_si256(v), Reverse());
  _mm_store_si128(reinterpret_cast<__m128i*>(p), _mm256_castsi256_si128(words));
  _mm_store_si128(reinterpret_cast<__m128i*>(p + stride),
                  _mm256_extracti128_si256(words, 1));
}
inline bool Finite(__m256 v) {
  const auto mask = _mm256_set1_epi32(0x7f800000);
  const auto exp = _mm256_and_si256(_mm256_castps_si256(v), mask);
  return !_mm256_movemask_epi8(_mm256_cmpeq_epi32(mask, exp));
}
inline __m256 Interpolate(__m256 a, __m256 b, __m256 weight) {
#pragma clang fp contract(off) reassociate(off)
  return _mm256_add_ps(a, _mm256_mul_ps(_mm256_sub_ps(b, a), weight));
}

// This pass writes three vectors per bone. Quaternion normalization belongs
// after the final contribution, never between two weighted contributions.
inline void Blend(PPCContext& ctx, uint8_t* base) {
#pragma clang fp contract(off) reassociate(off)
  const uint32_t count = ctx.r29.u32;
  if (!Enabled() || count < 3 || count > max_bones || !Masked(ctx) ||
      !OriginalBlend()) return;
  const uint32_t dst = ctx.r31.u32, src = dst + ctx.r27.u32;
  const uint32_t n = count * stride, scratch = ctx.r1.u32 - 32;
  // The guest leaf saves GPRs, stages two quaternions and spills the weight.
  // Reserve the entire interval, including the partially loaded vector.
  if (!Linear(dst, n) || !Linear(src, n) || !Linear(scratch, 80) ||
      !Separate(dst, n, src, n) || !Separate(dst, n, scratch, 80) ||
      !Separate(src, n, scratch, 80)) return;
  ctx.fpscr.disableFlushMode();
  const auto weight = _mm256_set1_ps(static_cast<float>(ctx.f30.f64));
  ctx.fpscr.enableFlushModeUnconditional();
  if (!Finite(weight)) return;
  for (uint32_t i = 0; i + 2 < count; i += 2) {
    auto* a = REX_RAW_ADDR(dst + stride*i);
    const auto* b = REX_RAW_ADDR(src + stride*i);
    const auto first = ReadTwo(a);
    const auto other = ReadTwo(b);
    const auto dot = _mm256_dp_ps(first, other, 0xff);
    const auto nonnegative = _mm256_cmp_ps(dot, _mm256_setzero_ps(), _CMP_GE_OS);
    const auto sign = _mm256_andnot_ps(nonnegative, _mm256_set1_ps(-0.0f));
    const auto q = Interpolate(first, _mm256_xor_ps(other, sign), weight);
    const auto p = Interpolate(ReadTwo(a+16), ReadTwo(b+16), weight);
    const auto s = Interpolate(ReadTwo(a+32), ReadTwo(b+32), weight);
    if (!Finite(dot) || !Finite(q) || !Finite(p) || !Finite(s)) break;
    WriteTwo(a, q);
    WriteTwo(a+16, p);
    WriteTwo(a+32, s);
    ctx.r31.u64 += 2 * stride;
    ctx.r29.u64 -= 2;
  }
}

inline void Normalize(PPCContext& ctx, uint8_t* base) {
#pragma clang fp contract(off) reassociate(off)
  const uint32_t count = ctx.r10.u32;
  if (!Enabled() || count < 3 || count > max_bones || !Masked(ctx) ||
      !Linear(ctx.r11.u32, count * stride)) return;
  ctx.fpscr.enableFlushMode();
  while (ctx.r10.u32 > 2) {
    auto* dst = REX_RAW_ADDR(ctx.r11.u32);
    const auto q = ReadTwo(dst);
    const auto norm = _mm256_dp_ps(q, q, 0xff);
    const auto inv = _mm256_div_ps(_mm256_set1_ps(1.0f), _mm256_sqrt_ps(norm));
    const auto unit = _mm256_mul_ps(q, inv);
    if (!Finite(norm) || !Finite(unit)) break;
    WriteTwo(dst, unit);
    ctx.r11.u64 += 2 * stride;
    ctx.r10.u64 -= 2;
  }
}
#else
inline void Blend(PPCContext&, uint8_t*) {}
inline void Normalize(PPCContext&, uint8_t*) {}
#endif
}  // namespace fable2::pose::controller
