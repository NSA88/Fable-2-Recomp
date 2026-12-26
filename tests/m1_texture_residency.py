"""Differential checks against local generated code. No game or performance run."""
import argparse
import importlib.util
import os
from pathlib import Path
import subprocess as sp
from tempfile import TemporaryDirectory

project = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("residency_generator", project / "tools/m1_texture_residency.py")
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
using Bytes = std::array<uint8_t, 0x4000>;
using Trace = std::vector<std::array<uint32_t, 3>>;
Trace trace;
void store(uint8_t* base, uint32_t p, uint32_t value) {
  if (p > sizeof(Bytes) - 4 || p % 4) std::abort();
  REX_STORE_U32(p, value);
}
uint32_t read_word(uint8_t* base, uint32_t p) {
  if (p > sizeof(Bytes) - 4 || p % 4 || trace.size() > 4000) std::abort();
  uint32_t value = REX_LOAD_U32(p);
  trace.push_back({0, p, value});
  return value;
}
void write_word(uint8_t* base, uint32_t p, uint32_t value) {
  trace.push_back({1, p, value});
  store(base, p, value);
}
}
#undef REX_LOAD_U32
#undef REX_STORE_U32
#define REX_LOAD_U32(x) read_word(base, uint32_t(x))
#define REX_STORE_U32(x, y) write_word(base, uint32_t(x), uint32_t(y))
#include "core/hotfunc/streaming/Residency.h"

struct State {
  PPCContext ctx;
  PPCXERRegister xer;
  PPCCRRegister cr6;
};
'''

MAIN = r'''
int main(int argc, char** argv) {
  if (argc != 2 || fable2::streaming::NativeResidencyEnabled() != (argv[1][0] == '1')) return 7;
  std::mt19937_64 rng(0x821ee438);
  Trace original;
  uint64_t cases = 0, reads = 0, writes = 0, candidates = 0;
  constexpr uint32_t list = 0x1000, sentinel = list + 4, other = 0x1100, first = 0x2000;
  for (unsigned k = 0; k < 16384; ++k) {
    State a{};
    auto& ctx = a.ctx;
    INITIALIZE_REGISTERS
    a.xer.ca = k & 1;
    a.xer.so = (k >> 1) & 1;
    a.cr6.eq = (k >> 2) & 1;
    unsigned n = (k / 16) % 64 + 1;
    uint32_t last = first + 64 * (n - 1), tag = uint32_t(rng());
    uint32_t chosen = first + 64 * (rng() % n);
    Bytes original_mem{};
    auto set = [&](uint32_t addr, uint32_t value) { store(original_mem.data(), addr, value); };
    set(list + 16, last);
    set(list + 20, first);
    set(list + 40, tag);
    set(list + 52, n);
    set(other + 16, other + 4);
    set(other + 20, other + 4);
    set(other + 40, tag);
    for (uint32_t p = first; p <= last; p += 64) {
      set(p + 8, list);
      set(p + 12, p == first ? sentinel : p - 64);
      set(p + 16, p == last ? sentinel : p + 64);
      set(p + 24, tag);
    }
    ctx.r22.u64 = sentinel;
    ctx.r24.u64 = 0;
    ctx.r25.u64 = 0;
    ctx.r27.u64 = list;
    switch (k % 16) {
      case 0: break;
      case 1: set(list + 20, sentinel); break;
      case 2: set(list + 20, 0); break;
      case 3: set(chosen + 8, 0); break;
      case 4: set(chosen + 16, 0); break;
      case 5: set(chosen + 12, other + 4); break;
      case 6: set(chosen + 16, other + 4); break;
      case 7: set(chosen + 8, other); break;
      case 8: set(chosen + 24, tag + 1); break;
      case 9: set(chosen + 24, tag - 1); break;
      case 10: set(chosen + 24, tag + 0x80000000u); break;
      case 11: set(chosen + 12, chosen); set(chosen + 16, chosen); break;
      case 12: ctx.r24.u64 = 0xffffffffu; break;
      case 13: ctx.r24.u64 = rng() % n; break;
      case 14: set(list + 52, rng() % (n + 1)); break;
      case 15: set(chosen + 24, uint32_t(rng())); break;
    }
    State b;
    std::memcpy(&b, &a, sizeof(a));
    Bytes actual_mem = original_mem;
    trace.clear();
    bool ref = reference(a, original_mem.data());
    original = trace;
    trace.clear();
    bool actual = installed(b, actual_mem.data());
    if (std::memcmp(&a, &b, sizeof(a)) || trace != original ||
        ref != actual || original_mem != actual_mem) {
      std::printf("FAIL case=%u accesses=%zu ref=%zu\n", k, trace.size(), original.size());
      return 2;
    }
    ++cases;
    candidates += ref;
    for (const auto& event : trace) event[0] ? ++writes : ++reads;
  }
  std::printf("PASS enabled=%s cases=%llu candidate=%llu reads=%llu stores=%llu\n",
              argv[1], cases, candidates, reads, writes);
}
'''


def emitted(tmp, part=33):
    return tmp / f"fable_2_recomp.{part}.cpp"


def verify_generator(tmp, generated):
    raw = emitted(generated).read_bytes()
    if patch._prepare(raw) == raw:
        text = raw.decode("utf-8").replace("\r\n", "\n")
        raw = text.replace(patch._INCLUDE, "").replace(patch._INSERT, "").encode("utf-8")
    before = raw.decode("utf-8").replace("\r\n", "\n")
    for ending in (b"\n", b"\r\n"):
        emitted(tmp).write_bytes(before.encode("utf-8").replace(b"\n", ending))
        assert patch.apply(tmp) == 1 and patch.apply(tmp) == 0
        after = emitted(tmp).read_text()
        assert after.replace(patch._INCLUDE, "").replace(patch._INSERT, "") == before
    for bad in [raw.replace(b"loc_821EE474:", b"loc_821EE475:"),
                after.replace(patch._INCLUDE, "").encode("utf-8")]:
        emitted(tmp).write_bytes(bad)
        try:
            patch.apply(tmp)
        except ValueError:
            pass
        else:
            raise RuntimeError("Unexpected candidate-list traversal accepted")
        assert emitted(tmp).read_bytes() == bad
    emitted(tmp).write_bytes(raw)
    assert patch.apply(tmp) == 1
    print("PASS installation, idempotency, exact LF/CRLF and preflight checks", flush=True)
    return before, after


def build_check(tmp, before, after):
    source = HEAD
    for name, text in [("reference", before), ("installed", after)]:
        body = patch._body(text)
        walk = body[body.index("loc_821EE474:"):body.index("loc_821EE518:")]
        back = body[body.index("loc_821EE658:"):body.index("loc_821EE668:")]
        source += (f"\nbool {name}(State& state, uint8_t* base) {{\n"
                   "  auto& ctx = state.ctx;\n  auto& xer = state.xer;\n"
                   "  auto& cr6 = state.cr6;\n" + walk +
                   "loc_821EE518: return true;\n" + back +
                   "loc_821EE668: return false;\n}\n")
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
        line, = [l for l in lines if "fable_2_recomp.33.cpp.obj -c" in l]
        cc, *flags = line.split(" -MD ", 1)[0].split()
        flags = ["-I" + str(project / "src"), *flags, "-Wno-deprecated-declarations"]
        exe = tmp / "test.exe"
        sp.run([cc, *flags, path, "-fuse-ld=lld-link", "-o", exe], cwd=args.build, check=True)
        for off, expected in [("0", "1"), ("1", "0"), ("01", "1")]:
            env = dict(os.environ, FABLE_M1_NO_RESIDENCY=off)
            sp.run([exe, expected], env=env, cwd=tmp, check=True)
        if args.syntax:
            for part in (33,):
                sp.run([cc, *flags, "-fsyntax-only", emitted(tmp, part)],
                       cwd=args.build, check=True)
                print("PASS partition", part, flush=True)


if __name__ == "__main__":
    main()
