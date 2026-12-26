"""Differential checks against local generated code. No game or performance run."""
import argparse
import importlib.util
import os
from pathlib import Path
import subprocess as sp
from tempfile import TemporaryDirectory

project = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("prefix_generator", project / "tools/m1_texture_decode.py")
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
constexpr uint32_t mask = (1u << 20) - 1;
alignas(64) uint8_t bytes[mask + 1]{};
std::vector<uint64_t> trace;

// Record the complete guest address before projecting boundary fixtures onto
// a small synthetic memory ring. Ordinary cases use the unmodified address.
template<unsigned Width>
uint32_t observed(uint8_t* base, uint32_t p) {
  trace.push_back((uint64_t(Width) << 32) | p);
  if (trace.size() > 900) std::abort();
  p &= mask;
  if constexpr (Width == 4) return REX_LOAD_U32(p);
  if constexpr (Width == 2) return REX_LOAD_U16(p);
  return REX_LOAD_U8(p);
}
}
#undef REX_LOAD_U8
#undef REX_LOAD_U16
#undef REX_LOAD_U32
#define REX_LOAD_U8(x) observed<1>(base, uint32_t(x))
#define REX_LOAD_U16(x) observed<2>(base, uint32_t(x))
#define REX_LOAD_U32(x) observed<4>(base, uint32_t(x))
#include "core/hotfunc/streaming/PrefixTree.h"

struct State {
  PPCContext ctx;
  PPCXERRegister xer;
  PPCCRRegister cr6;
};
using Routine = void (*)(State&, uint8_t*);
struct Entry { uint32_t site; Routine reference, installed; };
'''

MAIN = r'''
int main(int argc, char** argv) {
  if (argc != 2 || fable2::streaming::NativePrefixEnabled() != (argv[1][0] == '1')) return 7;
  std::mt19937_64 rng(0x5c312621);
  uint8_t* base = bytes;
  constexpr unsigned depths[] = {1, 2, 3, 5, 7, 9, 15, 16, 24, 31, 32, 33, 63, 64, 65, 127};
  constexpr uint32_t starts[] = {0, 1, 29, 30, 31, 32, 63, 0x7ffffff0u, 0xfffffff0u, 0x80000000u};
  uint64_t cases = 0, accesses = 0;
  std::vector<uint64_t> original;
  for (const auto& test : cases_to_run) {
    for (unsigned k = 0; k < 4096; ++k) {
      State before{};
      auto& ctx = before.ctx;
      INITIALIZE_REGISTERS
      before.xer.ca = k & 1;
      before.xer.so = (k >> 1) & 1;
      before.cr6.eq = (k >> 2) & 1;
      const unsigned depth = depths[k % std::size(depths)];
      const auto position = k & 16 ? uint32_t(rng()) : starts[(k / 32) % std::size(starts)];
      const uint64_t cursor = (uint64_t(uint32_t(rng()) & 0x3fffffff) << 32) | position;
      const uint32_t bits = 0xe0000 - (uint32_t(int32_t(position) >> 5) << 2);
      const uint64_t table = (rng() & 0xffffffff00000000ull) | 0x1000u;
      for (unsigned i = 0; i < 6; ++i) {
        const uint32_t value = (k % 5 == 0) ? 0u : (k % 5 == 1) ? 0xffffffffu : uint32_t(rng());
        REX_STORE_U32(0xe0000 + 4 * i, value);
      }
      const uint32_t left = (k & 1) ? 65535u : 600u;
      const uint32_t right = 601;
      // Build two possible children at each depth. Both branches terminate
      // at the requested depth, but their final register values differ.
      for (uint32_t level = 0; level < depth; ++level) {
        for (auto node : {2 * level, 2 * level + 1}) {
          const uint32_t p = uint32_t(table) + 12 * node;
          REX_STORE_U8(p, 0);
          REX_STORE_U16(p + 8, level + 1 == depth ? left : 2 * level + 2);
          REX_STORE_U16(p + 10, level + 1 == depth ? right : 2 * level + 3);
        }
      }
      REX_STORE_U8(uint32_t(table) + left * 12, 1 + (rng() % 255));
      REX_STORE_U8(uint32_t(table) + right * 12, 1 + (rng() % 255));
      const bool first = test.site < 0x82B8D000;
      if (first) { ctx.r31.u64 = cursor; ctx.r27.u64 = bits; }
      else { ctx.r24.u64 = cursor; ctx.r22.u64 = bits; }
      if (first || test.site == 0x82B8D3F8) ctx.r11.u64 = table;
      else ctx.r10.u64 = table;
      if (test.site == 0x82B8D74C) ctx.r8.u64 = table;
      else if (test.site == 0x82B8D898 || test.site == 0x82B8D908) ctx.r7.u64 = table;
      else ctx.r9.u64 = table;
      State a, b;
      std::memcpy(&a, &before, sizeof(a));
      std::memcpy(&b, &before, sizeof(b));
      trace.clear();
      test.reference(a, base);
      original = trace;
      trace.clear();
      test.installed(b, base);
      if (std::memcmp(&a, &b, sizeof(a)) || trace != original || trace.size() != 3 * depth) {
        std::printf("FAIL site=%08x case=%u reads=%zu ref=%zu\n", test.site, k, trace.size(),
                    original.size());
        return 2;
      }
      ++cases;
      accesses += trace.size();
    }
  }
  std::printf("PASS enabled=%s sites=%zu cases=%llu guest reads=%llu\n", argv[1],
              std::size(cases_to_run), cases, accesses);
}
'''


def emitted(tmp, part):
    return tmp / f"fable_2_recomp.{part}.cpp"


def verify_generator(tmp, generated):
    backup = {}
    for part in patch._TARGETS:
        raw = emitted(generated, part).read_bytes()
        if patch._prepare(raw, part) == raw:
            # Recover the unmodified reference on an already patched tree.
            text = raw.decode("utf-8").replace("\r\n", "\n").replace(patch._INCLUDE, "")
            addr, _, sites = patch._TARGETS[part]
            for site in sites:
                _, successor = patch._block(patch._body(text, addr), site)
                text = text.replace(patch._prefix(site, successor), "")
            raw = text.encode("utf-8")
        backup[part] = raw
        emitted(tmp, part).write_bytes(backup[part])
    assert patch.apply(tmp) == 2
    assert patch.apply(tmp) == 0
    installed = {p: emitted(tmp, p).read_text() for p in backup}
    for ending in (b"\n", b"\r\n"):
        for part, raw in backup.items():
            emitted(tmp, part).write_bytes(raw.replace(b"\r\n", b"\n").replace(b"\n", ending))
        assert patch.apply(tmp) == 2 and patch.apply(tmp) == 0
        assert all(emitted(tmp, p).read_text() == installed[p] for p in backup)
    # A mismatched second partition must fail before any change to the first.
    for part, raw in backup.items():
        emitted(tmp, part).write_bytes(raw)
    bad = emitted(tmp, 99)
    bad.write_bytes(bad.read_bytes().replace(b"loc_82B8D898:", b"loc_82B8D899:"))
    try:
        patch.apply(tmp)
    except ValueError:
        pass
    else:
        raise RuntimeError("Unexpected decoder accepted")
    assert emitted(tmp, 127).read_bytes() == backup[127]
    for part, raw in backup.items():
        emitted(tmp, part).write_bytes(raw)
    assert patch.apply(tmp) == 2
    print("PASS installation, idempotency, exact LF/CRLF and preflight checks", flush=True)
    return {p: raw.decode('utf-8').replace('\r\n', '\n') for p, raw in backup.items()}, installed


def build_check(tmp, reference, installed):
    source = HEAD
    entries = []
    for part, (addr, _, sites) in patch._TARGETS.items():
        old = patch._body(reference[part], addr)
        new = patch._body(installed[part], addr)
        for site in sites:
            block, successor = patch._block(old, site)
            fast = patch._prefix(site, successor) + block
            assert fast in new
            for name, body in [("ref", block), ("test", fast)]:
                source += (f"\nvoid {name}_{site}(State& state, uint8_t* base) {{\n"
                           "  auto& ctx = state.ctx;\n  auto& xer = state.xer;\n"
                           "  auto& cr6 = state.cr6;\n" + body + "\n"
                           + (f"{successor}:\n" if name == "test" else "") + "  return;\n}\n")
            entries.append(f"{{0x{site}, ref_{site}, test_{site}}}")
    source += "static const Entry cases_to_run[] = {" + ",\n".join(entries) + "};\n"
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
        line, = [l for l in lines if "fable_2_recomp.99.cpp.obj -c" in l]
        cc, *flags = line.split(" -MD ", 1)[0].split()
        flags = ["-I" + str(project / "src"), *flags, "-Wno-deprecated-declarations"]
        exe = tmp / "test.exe"
        sp.run([cc, *flags, path, "-fuse-ld=lld-link", "-o", exe], cwd=args.build, check=True)
        for off, expected in [("0", "1"), ("1", "0"), ("01", "1")]:
            env = dict(os.environ, FABLE_M1_NO_PREFIX=off)
            sp.run([exe, expected], env=env, cwd=tmp, check=True)
        if args.syntax:
            for part in patch._TARGETS:
                sp.run([cc, *flags, "-fsyntax-only", emitted(tmp, part)],
                       cwd=args.build, check=True)
                print("PASS partition", part, flush=True)


if __name__ == "__main__":
    main()
