// Compare the entire guest context, local working registers and memory.
// test_m1_pose.py inserts the verified reference and transformed loops on stdin.
#include "fable_2_pch.h"
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <immintrin.h>
#include <type_traits>

struct Scratch {
  PPCRegister ctr;
  PPCXERRegister xer;
  PPCCRRegister cr0, cr6;
  uint32_t ea;
};
static unsigned leaf_calls, overrides;
namespace fable2::functrace {
inline bool active = false;
inline bool enabled() { return active; }
}
#define FABLE2_FUNC_TRACE_HOOKED
#undef REX_FUNC_PROLOGUE
#define REX_FUNC_PROLOGUE() (++leaf_calls)
DECLARE_REX_FUNC(Pose_BlendBone_8222E5D0);
#include "core/hotfunc/render/M1Pose.h"

#if defined(TEST_OVERRIDE)
#undef DEFINE_REX_FUNC
#define DEFINE_REX_FUNC(name) REX_EXTERN(__imp__##name)
extern "C" REX_FUNC(Pose_BlendBone_8222E5D0) {
  ++overrides;
  __imp__Pose_BlendBone_8222E5D0(ctx,base);
}
#endif

// LOCAL_REFERENCE

namespace pose = fable2::pose::controller;
using Runner = void(*)(PPCContext&,uint8_t*,Scratch&);
constexpr Runner slow[] = { ReferenceDefaultPose, ReferenceRepeatedPose, ReferenceBlend, ReferenceNormalize };
constexpr Runner actual[] = { NativeDefaultPose, NativeRepeatedPose, NativeBlend, NativeNormalize };
static unsigned cases, saved_leaves, accelerated[4];
static uint32_t seed = 0x859e2bb8;
static uint32_t next() {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  seed ^= seed << 5;
  return seed;
}
using Buffer = std::array<uint8_t, 0x23000>;
alignas(64) static Buffer a,b;
static void store(Buffer& bytes, unsigned off, uint32_t value) {
  value = _byteswap_ulong(value);
  std::memcpy(&bytes[off],&value,4);
}
static size_t difference(const void* a, const void* b, size_t size) {
  auto* x = static_cast<const uint8_t*>(a);
  auto* y = static_cast<const uint8_t*>(b);
  for (size_t i = 0; i < size; ++i) if (x[i]!=y[i]) return i;
  return size;
}

static bool check(unsigned which, unsigned count, unsigned pattern, double t, unsigned mode) {
  constexpr unsigned stack = 0x21800;
  constexpr unsigned obj = 0x1000;
  unsigned dst = 0x2000, src = 0x11000;
  if (pattern == 1) src = dst;
  if (pattern == 2) src = dst + 48;
  if (pattern == 3) dst += 8;
  if (pattern == 4) src += 8;
  if (pattern == 5 && count <= 16) dst = which==2 ? stack+32 : stack-32;
  if (pattern == 6 && count <= 16) src = stack - 32;
  if (pattern == 7 && which == 0) dst = obj + 144;
  if (pattern == 8 && which == 1 && count <= 16) dst = stack + 208;
  for (uint32_t j=0; j<48*count+32; j+=4) {
    auto number = []() {
      return std::bit_cast<uint32_t>(static_cast<float>(static_cast<int>(next()) % 4096) / 255.0f);
    };
    store(a,dst+j,number());
    store(a,src+j,number());
  }
  // Divergent signs in one AVX pair. Include signed zero, subnormal,
  // nonfinite, zero-length and overflow cases away from the first pair.
  if (pattern == 9) {
    for (unsigned j=0; j<count; ++j) {
      for (unsigned k=0; k<16; k+=4) {
        store(a,dst+48*j+k,k ? 0x80000000u : 0x3f800000u);
        store(a,src+48*j+k,k ? 0u : (j&1 ? 0xbf800000u : 0x3f800000u));
      }
    }
  }
  if (pattern >= 10) {
    static constexpr uint32_t special[] = {0, 0x80000000u, 1, 0x807fffffu, 0x7f800000u,
                                         0xff800000u, 0x7f800045u, 0x7fc00abcu, 0x7f7fffffu};
    const uint32_t index = count > 6 ? 4 : 0;
    for (unsigned k=0; k<16; k+=4)
      store(a,dst+48*index+k,special[(pattern-10)%std::size(special)]);
  }
  store(a,obj+144,src);
  // When the destination overlaps the pointer slot, keep a valid value for
  // subsequent guest iterations. The native path must decline this case.
  if (which == 0 && pattern == 7) store(a,src,src);
  b = a;
  PPCContext before{}, after{};
  static_assert(std::is_trivially_copyable_v<PPCContext>);
  before.r1.u64 = stack;
  before.r14.u64 = obj;
  before.r17.u64 = dst;
  before.r7.u64 = which==1 ? dst + 48*count : count;
  before.r8.u64 = dst;
  before.r9.u64 = 0;
  before.r10.u64 = count;
  before.r11.u64 = dst;
  before.r27.u64 = uint64_t(src)-dst;
  before.r29.u64 = count;
  before.r30.u64 = 0x1234567824abcdefULL;
  before.r31.u64 = dst;
  before.f30.f64 = t;
  before.f1.f64 = -12.75;
  before.lr = 0x89abcdef;
  before.fpscr.csr = mode;
  std::memcpy(&after,&before,sizeof(after));
  Scratch x{},y{};
  fable2::functrace::active = pattern==19;
  _mm_setcsr(mode);
  overrides = leaf_calls = 0;
  slow[which](before,a.data(),x);
  const unsigned flags = _mm_getcsr();
  const unsigned calls = leaf_calls;
  _mm_setcsr(mode);
  overrides = leaf_calls = 0;
  actual[which](after,b.data(),y);
  const unsigned observed = _mm_getcsr();
  _mm_setcsr(0x1f80);
  ++cases;
  if (which == 2) {
    if (calls != count || leaf_calls > calls || !leaf_calls) return false;
    saved_leaves += calls-leaf_calls;
#if defined(TEST_OVERRIDE)
    if (overrides != count) return false;
#endif
    if ((pattern==19 || pattern==1 || pattern==2 || pattern==3 || pattern==4 ||
        count>pose::max_bones) && leaf_calls!=count) return false;
  }
  if (flags != observed || a != b || std::memcmp(&before,&after,sizeof(before)) ||
      std::memcmp(&x,&y,sizeof(x))) {
    std::fprintf(stderr, "mismatch loop=%u count=%u case=%u t=%g mode=%x flags=%x/%x "
                         "ctx=%zu/%zu mem=%zu/%zu scratch=%zu/%zu calls=%u/%u\n",
                 which,count,pattern,t,mode,flags,observed,
                 difference(&before,&after,sizeof(before)),sizeof(before),
                 difference(&a,&b,sizeof(a)),sizeof(a),difference(&x,&y,sizeof(x)),sizeof(x),
                 calls,leaf_calls);
    return false;
  }
  return true;
}

static bool routing() {
  using Entry = void(*)(PPCContext&,uint8_t*);
  constexpr Entry cases[] = {pose::DefaultPose, pose::RepeatedPose, pose::Blend, pose::Normalize};
  constexpr uint32_t dst = 0x2000;
  for (unsigned pass=0;pass<4;++pass) {
    PPCContext ctx{};
    ctx.r1.u64 = 0x21000;
    ctx.r14.u64 = 0x1000;
    ctx.r17.u64 = ctx.r8.u64 = ctx.r11.u64 = ctx.r31.u64 = dst;
    ctx.r7.u64 = pass==1 ? dst + 48*9 : 9;
    ctx.r10.u64 = ctx.r29.u64 = 9;
    ctx.r27.u64 = 0x10000;
    ctx.f30.f64 = 0.25;
    ctx.fpscr.csr = 0x1f80;
    store(a,0x1000+144,dst+0x10000);
    for (unsigned j=0; j<48*9; j+=4) {
      store(a,dst+j,0x3f800000u);
      store(a,dst+0x10000+j,0x3f000000u);
    }
    fable2::functrace::active = false;
    _mm_setcsr(0x1f80);
    cases[pass](ctx,a.data());
    accelerated[pass] = (pass==0 ? ctx.r7.u32==1 : pass==1 ? ctx.r8.u32==dst+48*8 :
                         pass==2 ? ctx.r29.u32==1 : ctx.r10.u32==1);
  }
  _mm_setcsr(0x1f80);
  if (pose::Linear(0x7efffff0,48) || pose::Linear(0x7f000000,48) ||
      pose::Linear(0x90000000,48) || pose::Linear(0xfffffff0,48) ||
      pose::Linear(0x4008,48) || pose::Linear(0,48)) return false;
#if defined(FABLE2_DISABLE_NATIVE_POSE_CONTROLLER)
  return !accelerated[0] && !accelerated[1] && !accelerated[2] && !accelerated[3] && !saved_leaves;
#elif !defined(__AVX2__)
  return accelerated[0] && accelerated[1] && !accelerated[2] && !accelerated[3] && !saved_leaves;
#elif defined(TEST_OVERRIDE)
  return accelerated[0] && accelerated[1] && !accelerated[2] && accelerated[3] && !saved_leaves;
#else
  return accelerated[0] && accelerated[1] && accelerated[2] && accelerated[3] && saved_leaves;
#endif
}

int main() {
  for (auto& v:a) v=static_cast<uint8_t>(next());
  constexpr double weights[] = {0.0, -0.0, 1.0, 0.5, 0.1, 0.392, -1.5, 3.25,
      1.0e-39, 1.0e63, std::bit_cast<double>(uint64_t{0x7ff8000012345678})};
  for (unsigned which=0;which<4;++which) {
    for (unsigned n : {1u,2u,3u,4u,5u,8u,9u,15u,16u,47u,64u,127u,333u,1024u,1025u})
      for (unsigned p=0; p<20; ++p)
        if (!check(which,n,p,0.392,0x1f80)) return 1;
    for (unsigned m=0;m<8;++m)
      for (double t:weights)
        if (!check(which,13,0,t,0x1f80 | ((m&3)<<13) | (m&4 ? 0x8040 : 0))) return 2;
  }
  const bool ok=routing();
  std::printf("%s %u original loop comparisons, routes %u%u%u%u, guest leaves elided %u\n",
              ok ? "PASS" : "FAIL",cases,accelerated[0],accelerated[1],accelerated[2],
              accelerated[3],saved_leaves);
  return ok ? 0 : 3;
}
