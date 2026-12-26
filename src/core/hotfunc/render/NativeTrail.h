// Three variants of the same particle point update (Fable II 1.7.0).
// The endpoint handlers and at least one full iteration stay in guest code.
// The latter rebuilds every intermediate PPC register including condition flags.
#pragma once
#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include <immintrin.h>
#include <bit>
#include <atomic>
#include <cstdlib>

namespace fable2::fx {
namespace trail {
struct Block {
  uint32_t address, bytes;
  // The supported ReXGlue map uses separate virtual views of the
  // same storage for 0x8/0x9 and for 0xA-0xB/0xC-0xD. Never batch a
  // range straddling a view boundary, MMIO or the adjusted 0xE view.
  constexpr bool valid() const {
    if (address < 0x100u || !bytes) return false;
    const uint64_t end = uint64_t(address) + bytes;
    if (address < 0x80000000u) return end <= 0x7f000000u;
    if (address < 0x90000000u) return end <= 0x90000000u;
    if (address < 0xa0000000u) return end <= 0xa0000000u;
    if (address < 0xc0000000u) return end <= 0xc0000000u;
    return end <= 0xe0000000u;
  }
  // For overlap checks only. Keep the original guest address for all
  // accesses. Both blocks have already passed valid().
  constexpr uint32_t backing() const {
    if (address >= 0xc0000000u) return address - 0x20000000u;
    if (address >= 0x90000000u && address < 0xa0000000u) return address - 0x10000000u;
    return address;
  }
  constexpr bool overlaps(Block b) const {
    const auto aStart = backing(), bStart = b.backing();
    return aStart < bStart + b.bytes && bStart < aStart + bytes;
  }
};

inline __m128i Read128(const uint8_t* mem) {
  return _mm_shuffle_epi8(_mm_load_si128(reinterpret_cast<const __m128i*>(mem)),
                          _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL)));
}
inline __m256 Reverse(__m256 p) {
  const auto reverse = _mm256_broadcastsi128_si256(
      _mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL)));
  return _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_castps_si256(p),reverse));
}
inline __m256 ReadPair(const uint8_t* mem) {
  return Reverse(_mm256_loadu_ps(reinterpret_cast<const float*>(mem)));
}
inline void WritePair(uint8_t* mem,__m256 p) {
  _mm256_storeu_ps(reinterpret_cast<float*>(mem),Reverse(p));
}
inline void Write128(uint8_t* mem,__m128i p) {
  _mm_store_si128(reinterpret_cast<__m128i*>(mem),
      _mm_shuffle_epi8(p,_mm_load_si128(reinterpret_cast<const __m128i*>(VectorMaskL))));
}

enum Layout { Linear48, Ring32, Ring96 };
template<Layout L>
inline void Advance(PPCContext& ctx, uint8_t* base) {
#pragma clang fp contract(off) reassociate(off)
  constexpr bool linear = L==Linear48;
  constexpr uint32_t stride=linear?48:L==Ring32?32:96;
  constexpr uint32_t vertexOffset=L==Ring32?0:16;
  const uint32_t self=ctx.r3.u32, stream=ctx.r4.u32, sp=ctx.r1.u32;
  const uint32_t rate=(linear?ctx.r28.u32:L==Ring32?ctx.r29.u32:ctx.r27.u32)+40;
  const uint32_t swizzle=linear?ctx.r29.u32:L==Ring32?ctx.r30.u32:ctx.r28.u32;
  // The range guards cost more than they save on very short chains.
  const Block owner{self,544}, desc{stream,32}, stack{sp-144,144};
  if (((self|sp|swizzle)&15u) || (stream&3u) || !owner.valid() || !desc.valid() ||
      !stack.valid() || !Block{rate,4}.valid() || !Block{swizzle,16}.valid()) return;
  const uint32_t n=REX_LOAD_U32(self+340);
  if (n<9 || n>65536) return;
  const uint32_t mask=linear?0:REX_LOAD_U32(stream+28);
  if (!linear && (mask>65535 || (mask&(mask+1)))) return;
  const uint32_t head=linear?0:REX_LOAD_U32(stream+16);
  const uint32_t coefficient=REX_LOAD_U32(self+448)+236u;
  const Block points{REX_LOAD_U32(self+456),16*n};
  const Block targets{REX_LOAD_U32(self+488),16*n};
  const Block directions{REX_LOAD_U32(self+472),16*(n-2)};
  const Block output{REX_LOAD_U32(stream+4),stride*(linear?n:mask+1)};
  const Block bounds{self+304,32};
  if ((points.address|directions.address|targets.address|output.address)&15u) return;
  if (!points.valid() || !directions.valid() || !output.valid() || !targets.valid() ||
      (coefficient&3u) || !Block{coefficient,4}.valid()) return;
  // Do not batch if any write can change the next iteration's inputs.
  if (points.overlaps(directions) || points.overlaps(output) || directions.overlaps(output)
      || owner.overlaps(stack) || owner.overlaps(desc)) return;
  for (auto block : {points,directions,output,bounds,stack}) {
    if (block.overlaps(targets) || block.overlaps(desc) ||
        block.overlaps({rate,4}) || block.overlaps({coefficient,4}) ||
        block.overlaps({swizzle,16})) return;
  }
  for (auto block : {points,directions,output})
    if (block.overlaps(stack) || block.overlaps(owner)) return;

  // Preserve the PPC scalar double product with a single rounding to float.
  ctx.fpscr.disableFlushMode();
  const float factor=std::bit_cast<float>(REX_LOAD_U32(rate));
  const float coeff=std::bit_cast<float>(REX_LOAD_U32(coefficient));
  const float scaled=float(double(coeff)*double(factor));
  constexpr uint32_t scaleSlot=linear?124:L==Ring32?128:112;
  constexpr uint32_t constantSlot=L==Ring32?144:128;
  constexpr uint32_t fillSlot=L==Ring96?96:112;
  REX_STORE_U32(sp-scaleSlot,std::bit_cast<uint32_t>(scaled));
  const auto speed=_mm256_set1_ps(scaled);
  const auto multiplier=_mm256_set1_ps(std::bit_cast<float>(REX_LOAD_U32(sp-constantSlot)));
  const auto dt=_mm256_set1_ps(std::bit_cast<float>(REX_LOAD_U32(self+528)));
  const auto threshold=_mm256_broadcast_ps(reinterpret_cast<const __m128*>(ctx.v12.f32));
  const auto sign=_mm256_broadcast_ps(reinterpret_cast<const __m128*>(ctx.v13.f32));
  const auto fill=Read128(base+sp-fillSlot), perm=Read128(base+swizzle);
  auto lo=_mm_castsi128_ps(Read128(base+self+304));
  auto hi=_mm_castsi128_ps(Read128(base+self+320));
  ctx.fpscr.enableFlushModeUnconditional();
  const auto reverseSpeed=_mm256_mul_ps(speed,multiplier);
  const auto one=_mm256_set1_ps(1.0f);
  uint32_t i=1;
  for (;i+2<n-1;i+=2) {
    auto* p=base+points.address+16*i;
    auto* d=base+directions.address+16*(i-1);
    const auto position=ReadPair(p);
    const auto diff=_mm256_sub_ps(ReadPair(base+targets.address+16*i),position);
    const auto squared=_mm256_dp_ps(diff,diff,0xef);
    // Keep both rounded reciprocals. Collapsing them changes the comparison
    // at a threshold and can flip the direction of later points.
    const auto inv=_mm256_div_ps(one,_mm256_sqrt_ps(squared));
    const auto distance=_mm256_div_ps(one,inv);
    const auto old=ReadPair(d);
    const auto flip=_mm256_cmp_ps(distance,threshold,_CMP_GT_OQ);
    const auto direction=_mm256_xor_ps(old,_mm256_and_ps(flip,sign));
    const auto same=_mm256_cmp_ps(old,direction,_CMP_EQ_OQ);
    const auto amount=_mm256_blendv_ps(reverseSpeed,speed,same);
    const auto velocity=_mm256_mul_ps(direction,amount);
    const auto next=_mm256_add_ps(_mm256_mul_ps(velocity,dt),position);
    const auto exp=_mm256_set1_epi32(0x7f800000);
    if (_mm256_movemask_epi8(_mm256_cmpeq_epi32(
          _mm256_and_si256(_mm256_castps_si256(next),exp),exp))) break;
    WritePair(d,direction);
    WritePair(p,next);
    const auto emit=[&](uint32_t j,__m128 row){
      uint32_t index=linear?j:((head+j)&mask);
      const auto packed=rex::ppc::simde_mm_perm_epi8_(_mm_castps_si128(row),fill,perm);
      Write128(base+output.address+index*stride+vertexOffset,packed);
      // The order matters for equality, signed zero, and unordered inputs.
      lo=_mm_blendv_ps(row,lo,_mm_cmpge_ps(row,lo));
      hi=_mm_blendv_ps(hi,row,_mm_cmpgt_ps(row,hi));
    };
    emit(i,_mm256_castps256_ps128(next));
    emit(i+1,_mm256_extractf128_ps(next,1));
  }
  const uint32_t done=i-1;
  if(!done)return;
  Write128(base+self+304,_mm_castps_si128(lo));
  Write128(base+self+320,_mm_castps_si128(hi));
  ctx.r11.u64+=16*done;
  if constexpr(linear){ctx.r8.u64+=done;ctx.r6.u64+=48*done;}
  else ctx.r10.u64+=done;
#if !defined(FABLE_FX_TEST)
  static const bool trace=std::getenv("FABLE2_NATIVE_STATS")!=nullptr;
  if(trace){
    static std::atomic<uint64_t> total{0};
    const uint64_t before=total.fetch_add(done,std::memory_order_relaxed);
    if(!before || ((before^(before+done))>>16))
      REXLOG_INFO("[native-fx] layout={} stride={} points={}",int(L),stride,before+done);
  }
#endif
}
} // namespace trail
} // namespace fable2::fx
#endif
