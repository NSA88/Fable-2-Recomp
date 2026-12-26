"""Differential checks against local generated code. No game or performance run."""
import argparse
import importlib.util
import os
import re
from pathlib import Path
import subprocess as sp
from tempfile import TemporaryDirectory

project = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("heap_generator", project / "tools/m1_texture_heap.py")
patch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(patch)

HEAD = r'''
#include "fable_2_pch.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

namespace {
constexpr uint32_t mask = 0xffff, owner = 0x300, tree = 0x400, item = 0x500;
constexpr uint32_t initial = 0x2000, grown = 0x3000, table = 0x5000;
using Bytes = std::array<uint8_t, mask + 1>;
using Trace = std::vector<std::array<uint64_t, 4>>;
Trace trace;
bool vary_table;
unsigned table_reads, growth;

template<unsigned Width>
uint64_t get(uint8_t* base, uint32_t p) {
  p &= mask;
  if (p % Width) std::abort();
  if constexpr (Width == 8) return REX_LOAD_U64(p);
  if constexpr (Width == 4) return REX_LOAD_U32(p);
  return REX_LOAD_U16(p);
}

template<unsigned Width>
void set(uint8_t* base, uint32_t p, uint64_t value) {
  p &= mask;
  if (p % Width) std::abort();
  if constexpr (Width == 8) REX_STORE_U64(p, value);
  if constexpr (Width == 4) REX_STORE_U32(p, uint32_t(value));
  if constexpr (Width == 2) REX_STORE_U16(p, uint16_t(value));
}

// Preserve the complete address in the trace before mapping synthetic pages.
template<unsigned Width>
uint64_t read_guest(uint8_t* base, uint32_t p) {
  if (trace.size() > 2000) std::abort();
  uint64_t value = get<Width>(base, p);
  if (vary_table && p == tree + 20 && (++table_reads & 1)) value += 0x4000;
  trace.push_back({0, Width, p, value});
  return value;
}
template<unsigned Width>
void write_guest(uint8_t* base, uint32_t p, uint64_t value) {
  trace.push_back({1, Width, p, value});
  set<Width>(base, p, value);
}
}
#undef REX_LOAD_U16
#undef REX_LOAD_U32
#undef REX_LOAD_U64
#undef REX_STORE_U16
#undef REX_STORE_U32
#undef REX_STORE_U64
#define REX_LOAD_U16(x) uint16_t(read_guest<2>(base, uint32_t(x)))
#define REX_LOAD_U32(x) uint32_t(read_guest<4>(base, uint32_t(x)))
#define REX_LOAD_U64(x) read_guest<8>(base, uint32_t(x))
#define REX_STORE_U16(x, y) write_guest<2>(base, uint32_t(x), uint16_t(y))
#define REX_STORE_U32(x, y) write_guest<4>(base, uint32_t(x), uint32_t(y))
#define REX_STORE_U64(x, y) write_guest<8>(base, uint32_t(x), uint64_t(y))
#include "core/hotfunc/streaming/TextureHeap.h"

struct State {
  PPCContext ctx;
  PPCXERRegister xer;
  PPCCRRegister cr6;
};

// Simulate the unchanged capacity callback by moving the backing array.
// This tests its invocation and the restart at the new pointer, not allocation.
void simulate_growth(PPCContext& ctx, uint8_t* base) {
  ++growth;
  if (ctx.r3.u32 != owner || ctx.r5.u32 != 1 || ctx.r6.u32 != item) std::abort();
  uint32_t start = REX_LOAD_U32(owner + 4);
  uint32_t bytes = REX_LOAD_U32(owner + 8) - start;
  if (bytes > 2048) std::abort();
  std::memcpy(base + grown, base + (start & mask), bytes);
  uint16_t input = REX_LOAD_U16(item);
  REX_STORE_U16(grown + bytes, input);
  REX_STORE_U32(owner + 4, grown);
  REX_STORE_U32(owner + 8, grown + bytes + 2);
  REX_STORE_U32(owner + 12, grown + 4096);
}
'''

MAIN = r'''
int main(int argc, char** argv) {
  if (argc != 2 || fable2::streaming::NativeTextureHeapEnabled() != (argv[1][0] == '1')) return 7;
  std::mt19937_64 rng(0x82b8f9f8);
  uint64_t reads = 0, writes = 0, grown_cases = 0, ties = 0, varying = 0, cases = 0;
  constexpr uint32_t counts[]{1,2,3,4,5,6,7,8,9,10,15,16,17,31,32,33,63,64,65,
                               127,128,129,255,256,257,511,512,513,1023,1024};
  Trace reference_trace;
  for (bool up : {false,true}) {
    for (unsigned k = 0; k < 8192; ++k) {
      State a{};
      auto& ctx = a.ctx;
      INITIALIZE_REGISTERS
      a.xer.ca = k & 1;
      a.xer.so = (k >> 1) & 1;
      a.cr6.eq = (k >> 2) & 1;
      uint32_t n = k & 0x100 ? (rng() % 1024 + 1) : counts[(k/16) % std::size(counts)];
      bool grow = up && (k % 11 == 0);
      bool empty = grow && n == 1;
      vary_table = k % 17 == 0;
      const uint32_t array = empty ? 0u : (k % 7 == 0 ? 0xfffe2000u : initial);
      const uint32_t nodes = k % 13 == 0 ? 0xffff5000u : table;
      const uint32_t existing = n - (up ? 1 : 0);
      Bytes original{};
      auto* base = original.data();
      set<4>(base, 0x83491BCCu, tree);
      set<4>(base, tree + 20, nodes);
      set<4>(base, owner + 4, array);
      set<4>(base, owner + 8, array + existing * 2);
      set<4>(base, owner + 12, array + 2 * (existing + (grow ? 0 : 1)));
      std::vector<uint16_t> ids(n);
      for (uint32_t i = 0; i < n; ++i) {
        uint16_t id = i == n - 1 ? 65535u : uint16_t(i);
        uint32_t value = uint32_t(rng());
        switch (k % 8) {
          case 0: value = 0; break;
          case 1: value = 0xffffffffu; break;
          case 2: value = i; break;
          case 3: value = n - i; break;
          case 4: value = uint32_t(rng() % 3); break;
          case 5: value = (i & 1) ? 0x80000000u : 0x7fffffffu; break;
          case 6: id = uint16_t(rng() % 31); break;
        }
        ids[i] = id;
        set<4>(base, nodes + 12 * id + 4, value);
        set<4>(base, nodes + 0x4000 + 12 * id + 4, ~value);
      }
      if (k % 3 == 0) std::shuffle(ids.begin(), ids.end(), rng);
      for (uint32_t i = 0; i < existing; ++i) set<2>(base, array + i * 2, ids[i]);
      if (up) set<2>(base, item, ids.back());
      ctx.r1.u64 = 0x800;
      ctx.r3.u64 = up ? owner : item;
      ctx.r4.u64 = up ? item : owner;
      ctx.lr = 0x12345678;
      State b;
      std::memcpy(&b, &a, sizeof(a));
      Bytes actual = original;
      growth = table_reads = 0;
      trace.clear();
      if (up) ref_Up(a, base);
      else ref_Down(a, base);
      reference_trace = trace;
      unsigned expected_growth = growth;
      growth = table_reads = 0;
      trace.clear();
      if (up) test_Up(b, actual.data());
      else test_Down(b, actual.data());
      if (std::memcmp(&a, &b, sizeof(a)) || trace != reference_trace ||
          actual != original || expected_growth != growth || growth != unsigned(grow)) {
        std::printf("FAIL up=%d k=%u n=%u grow=%d reg=%d mem=%d trace=%zu ref=%zu\n",
                    up,k,n,grow,std::memcmp(&a,&b,sizeof(a)),actual!=original,
                    trace.size(),reference_trace.size());
        return 2;
      }
      if (!vary_table) {
        // Independent, value-level check of the permutation including ties.
        auto weight = [&](uint32_t i) { return get<4>(base, nodes + 12 * ids[i] + 4); };
        if (up) {
          for (uint32_t pos = n - 1; pos;) {
            uint32_t parent = (pos - 1) / 2;
            if (weight(parent) < weight(pos)) break;
            std::swap(ids[parent],ids[pos]);
            pos = parent;
          }
        } else {
          if (get<2>(base,item) != ids.front()) return 3;
          ids.front() = ids.back();
          ids.pop_back();
          for (uint32_t pos = 0; 2 * pos + 1 < ids.size();) {
            uint32_t smaller = 2 * pos + 1;
            if (smaller + 1 < ids.size() && weight(smaller+1) < weight(smaller)) ++smaller;
            if (weight(pos) < weight(smaller)) break;
            std::swap(ids[pos],ids[smaller]);
            pos = smaller;
          }
        }
        uint32_t result = grow ? grown : array;
        if (get<4>(base,owner+8) != result + 2 * ids.size()) return 4;
        for (uint32_t i = 0; i < ids.size(); ++i)
          if (get<2>(base, result + 2 * i) != ids[i]) return 5;
        if (k % 8 < 2 && n >= 4) ++ties;
      }
      varying += vary_table;
      grown_cases += growth;
      for (const auto& event : trace) event[0] ? ++writes : ++reads;
      ++cases;
    }
  }
  std::printf("PASS enabled=%s cases=%llu tied=%llu varying=%llu growth=%llu reads=%llu stores=%llu\n",
              argv[1],cases,ties,varying,grown_cases,reads,writes);
}
'''


def emitted(tmp, part):
    return tmp / f"fable_2_recomp.{part}.cpp"


def verify_generator(tmp, generated):
    backup = {}
    for part in patch._TARGETS:
        raw = emitted(generated, part).read_bytes()
        if patch._prepare(raw, part) == raw:
            text = raw.decode("utf-8").replace("\r\n", "\n").replace(patch._INCLUDE, "")
            text, count = re.subn(r"\tif \([^\n]*::NativeTextureHeapEnabled\(\)\) \{\n"
                                  r"\t\tfable2::streaming::SiftTexture[^\n]+\n"
                                  r"\t\tgoto loc_[0-9A-F]+;\n\t\}\n", "", text)
            assert count == 1
            raw = text.encode("utf-8")
        backup[part] = raw
        emitted(tmp, part).write_bytes(raw)
    assert patch.apply(tmp) == 2
    assert patch.apply(tmp) == 0
    installed = {p: emitted(tmp, p).read_text() for p in backup}
    for ending in (b"\n", b"\r\n"):
        for part, raw in backup.items():
            emitted(tmp, part).write_bytes(raw.replace(b"\r\n", b"\n").replace(b"\n", ending))
        assert patch.apply(tmp) == 2 and patch.apply(tmp) == 0
        assert all(emitted(tmp, p).read_text() == installed[p] for p in backup)
    for part, raw in backup.items():
        emitted(tmp, part).write_bytes(raw)
    bad = emitted(tmp, 91)
    bad.write_bytes(bad.read_bytes().replace(b"loc_82B8F970:", b"loc_82B8F971:"))
    try:
        patch.apply(tmp)
    except ValueError:
        pass
    else:
        raise RuntimeError("Unexpected heap operation accepted")
    assert emitted(tmp, 86).read_bytes() == backup[86]
    for part, raw in backup.items():
        emitted(tmp, part).write_bytes(raw)
    assert patch.apply(tmp) == 2
    print("PASS installation, idempotency, exact LF/CRLF and preflight checks", flush=True)
    return {p: raw.decode('utf-8').replace('\r\n', '\n') for p, raw in backup.items()}, installed


def build_check(tmp, reference, installed):
    source = HEAD
    for part, (_, _, _, finish, direction) in patch._TARGETS.items():
        for name, text in [("ref", reference[part]), ("test", installed[part])]:
            body = patch._body(text, part)
            begin = body.index("// mr r31,r3" if direction == "Up" else "// lwz r11,4(r4)")
            block = body[begin:body.index(f"loc_{finish}:")]
            if direction == "Up":
                assert block.count("sub_82B90450(ctx, base)") == 1
                block = block.replace("sub_82B90450(ctx, base)", "simulate_growth(ctx, base)")
            source += (f"\nvoid {name}_{direction}(State& state, uint8_t* base) {{\n"
                       "  auto& ctx = state.ctx;\n  auto& xer = state.xer;\n"
                       "  auto& cr6 = state.cr6;\n" + block +
                       f"loc_{finish}: return;\n}}\n")
    source += MAIN.replace("INITIALIZE_REGISTERS", "\n".join(
        f"ctx.r{i}.u64 = rng();" for i in range(3, 32)))
    path = tmp / "test.cpp"
    path.write_text(source)
    return path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--generated", type=Path, default=project / "generated/default")
    parser.add_argument("--build", type=Path, default=project / "out/build/win-amd64-release")
    parser.add_argument("--syntax", action="store_true")
    args = parser.parse_args()
    with TemporaryDirectory() as d:
        tmp = Path(d)
        reference, installed = verify_generator(tmp, args.generated)
        assert verify_generator(tmp, tmp) == (reference, installed)
        path = build_check(tmp, reference, installed)
        lines = sp.check_output(["ninja", "-t", "commands", "fable_2.exe"],
                                cwd=args.build, text=True).splitlines()
        line, = [l for l in lines if "fable_2_recomp.86.cpp.obj -c" in l]
        cc, *flags = line.split(" -MD ", 1)[0].split()
        flags = ["-I" + str(project / "src"), *flags, "-Wno-deprecated-declarations"]
        exe = tmp / "test.exe"
        sp.run([cc, *flags, path, "-fuse-ld=lld-link", "-o", exe], cwd=args.build, check=True)
        for off, expected in [("0", "1"), ("1", "0"), ("01", "1")]:
            env = dict(os.environ, FABLE_M1_NO_TEXTURE_HEAP=off)
            sp.run([exe, expected], env=env, cwd=tmp, check=True)
        if args.syntax:
            for part in patch._TARGETS:
                sp.run([cc, *flags, "-fsyntax-only", emitted(tmp, part)],
                       cwd=args.build, check=True)
                print("PASS partition", part, flush=True)


if __name__ == "__main__":
    main()
