// Four particle accumulators at 8321BB74. One independent limit per lane.
// The caller has already spilled v13 at SP+112 and put zero in v0.
#pragma once
#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)
#include <immintrin.h>
namespace fable2::fx {
inline bool AdvancePhases(PPCContext& ctx,uint8_t* base, PPCXERRegister& xer, PPCCRRegister& cr0) {
  const uint32_t first=ctx.r11.u32-16, slot=ctx.r10.u32-4, threshold=ctx.r6.u32&~15u;
  // Exceptional layouts, multiple blocks and a limit inside the output
  // must use the guest's interleaving of partial writes and threshold reads.
  if(ctx.r8.u32!=4 || (first|slot)&15u || (first>0x7effffc0u && first<0x80000000u) ||
     first>0xdfffffc0u || threshold>=0xe0000000u || slot>=0xe0000000u ||
     (threshold>=0x7f000000u && threshold<0x80000000u) ||
     (slot>=0x7f000000u && slot<0x80000000u) ||
     threshold-first<64u || slot-first<64u || (ctx.fpscr.csr&0x1f80)!=0x1f80) return false;
  const auto reverse=_mm_load_si128((const __m128i*)VectorMaskL);
  const auto rates=_mm_load_si128((const __m128i*)(base+slot));
  // Addition of two NaNs may select a different payload if the compiler
  // commutes the operands. Preserve the original instruction in that case.
  const auto exp=_mm_set1_epi32(0x7f800000);
  if(_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_and_si128(
      _mm_shuffle_epi8(rates,reverse),exp),exp))) return false;
  const auto limit=_mm_castsi128_ps(_mm_shuffle_epi8(
      _mm_load_si128((const __m128i*)(base+threshold)),reverse));
  auto fromStack=[&](int i) {
    return _mm_castsi128_ps(_mm_shuffle_epi8(rates,
        _mm_load_si128((const __m128i*)(VectorMaskL+i*64))));
  };
  auto put=[](PPCVRegister& v,__m128 x){_mm_store_ps(v.f32,x);};
  const auto r0=fromStack(0),r1=fromStack(1),r2=fromStack(2),r3=fromStack(3);
  put(ctx.v9,r1);put(ctx.v6,r2);put(ctx.v1,r3);
  const auto step=[](__m128 v){return _mm_shuffle_ps(v,v,255);};
  const auto a=step(r0),b=step(r1),c=step(r2),d=step(r3);
  put(ctx.v7,b);put(ctx.v5,c);put(ctx.v31,d);
  ctx.fpscr.enableFlushMode();
  auto advance=[&](int off,__m128 inc,PPCVRegister& prior,PPCVRegister& result,
                   PPCVRegister& dup,PPCVRegister& edge,PPCVRegister& flag,PPCVRegister& final) {
    auto* p=reinterpret_cast<__m128i*>(base+first+off);
    const auto old=_mm_castsi128_ps(_mm_shuffle_epi8(_mm_load_si128(p),reverse));
    const auto sum=_mm_add_ps(old,inc);
    const auto reached=_mm_cmpge_ps(sum,limit);
    const auto out=_mm_andnot_ps(reached,sum);
    put(prior,old);put(result,sum);put(dup,sum);put(edge,limit);put(flag,reached);put(final,out);
    _mm_store_si128(p,_mm_shuffle_epi8(_mm_castps_si128(out),reverse));
  };
  advance(0,a,ctx.v4,ctx.v2,ctx.v28,ctx.v29,ctx.v27,ctx.v26);
  advance(16,b,ctx.v25,ctx.v24,ctx.v22,ctx.v23,ctx.v21,ctx.v20);
  advance(32,c,ctx.v19,ctx.v18,ctx.v16,ctx.v17,ctx.v15,ctx.v14);
  advance(48,d,ctx.v63,ctx.v62,ctx.v60,ctx.v61,ctx.v11,ctx.v10);
  put(ctx.v12,_mm_load_ps(ctx.v60.f32));
  ctx.r9.u64=ctx.r11.u64-16;ctx.r7.u64=ctx.r11.u64+16;ctx.r5.u64=ctx.r11.u64+32;
  ctx.r11.u64+=64;ctx.r10.u64+=16;
  xer.ca=1;--ctx.r4.u64;cr0.compare<int32_t>(ctx.r4.s32,0,xer);
  return true;
}

#ifndef REX_CONFIG_CR_AS_LOCAL
inline bool AdvancePhases(PPCContext& ctx,uint8_t* base) {
  return AdvancePhases(ctx, base, ctx.xer, ctx.cr0);
}
#endif
}
#endif
