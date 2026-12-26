"""Differential checks against the local recompiler. No game link or timings.

Set FABLE2_TOOL_ROOT to the local tools directory and FABLE2_GENERATED to the
reference generated directory. The private code is supplied on compiler stdin.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / "tools"))
import m1_pose as pose


def compare_source(gen):
    virtual = {}
    funcs = {}
    for rec in (pose.LEAF, pose.CALLER):
        name = f"fable_2_recomp.{rec[0]}.cpp"
        text = (gen / name).read_text(encoding="utf-8")
        out = pose.transform(text, rec)
        assert pose.transform(out, rec) == out
        clean = out.replace(pose.INCLUDE, "")
        for role, first, last in pose.LOOPS:
            clean = clean.replace(pose.call(role), "")
        assert pose.transform(clean, rec) == out
        assert clean == text or out == text
        virtual[name] = clean.replace("\n", "\r\n").encode()
        a, b, old = pose.section(clean, rec)
        funcs[rec] = old
        invalid = [clean[:a]+clean[b:], clean[:a]+old+" "+clean[a:],
                   clean[:b-1]+" "+clean[b-1:], pose.INCLUDE+out]
        if rec == pose.CALLER:
            assert clean != out
            invalid += [out.replace(pose.call(role), "") for role, _, _ in pose.LOOPS]
            funcs["new"] = pose.section(out, rec)[2]
        for damaged in invalid:
            try:
                pose.transform(damaged, rec)
            except ValueError:
                continue
            raise AssertionError(f"Unverified pose revision accepted {rec[1]}")

    def read(path):
        return virtual[path.name]

    def write(path, data):
        virtual[path.name] = data
        return len(data)

    with patch.object(Path, "read_bytes", read), patch.object(Path, "write_bytes", write):
        good = virtual.copy()
        for name in good:
            virtual[name] = b""
            broken = virtual.copy()
            try:
                pose.apply(gen)
            except ValueError:
                pass
            else:
                raise AssertionError("Corrupt input accepted")
            assert virtual == broken
            virtual.update(good)
        assert pose.apply(gen) == 1 and pose.apply(gen) == 0
        assert sum(data != good[name] for name, data in virtual.items()) == 1
        assert all(data.count(b"\n") == data.count(b"\r\n") for data in virtual.values())

    # Test the actual post-transformation entry and back-edge, including the
    # generated final iterations and the generated blend leaf in its entirety.
    generated = [funcs[pose.LEAF]]
    for role, first, last in pose.LOOPS:
        for mode, body in (("Reference", funcs[pose.CALLER]), ("Native", funcs["new"])):
            start = body.index(f"loc_{first}:") if mode == "Reference" else body.index(pose.call(role))
            end = body.index(f"loc_{last}:", start)
            snippet = body[start:end]
            generated.append(
                f"static void {mode}{role}(PPCContext& ctx, uint8_t* base, Scratch& s) {{\n"
                "  auto& [ctr, xer, cr0, cr6, ea] = s;\n" + snippet + "\n}\n")
    return "\n".join(generated)


def main():
    if not __debug__:
        raise RuntimeError("Enable assertions")
    root = Path(os.environ["FABLE2_TOOL_ROOT"]).resolve()
    gen = Path(os.environ.get("FABLE2_GENERATED", REPO / "generated/default"))
    env = os.environ.copy()
    sdk = root / "Recomp/out/tooling/runtime-sdk/win-amd64/include"
    cc = root / "llvm/bin/clang++.exe"
    inc = root / "winsdk/Include/10.0.26100.0"
    lib = root / "winsdk/Lib/10.0.26100.0"
    env["INCLUDE"] = os.pathsep.join(map(str, (root / "vctools/include", inc / "ucrt",
                                                 inc / "shared", inc / "um", inc / "winrt")))
    env["LIB"] = os.pathsep.join(map(str, (root / "vctools/lib/x64",lib / "ucrt/x64",lib / "um/x64")))
    env["PATH"] = str(cc.parent) + os.pathsep + env["PATH"]
    source = (HERE / "m1_pose_check.cpp").read_text(encoding="utf-8")
    assert source.count("// LOCAL_REFERENCE") == 1
    source = source.replace("// LOCAL_REFERENCE", compare_source(gen))
    print("PASS source checks, 4 guarded loops, preflight, line endings and idempotence",flush=True)
    with tempfile.TemporaryDirectory(dir=env["TEMP"]) as directory:
        exe = Path(directory) / "pose-check.exe"
        for flags in (["-march=haswell"], ["-msse4.1"], ["-march=haswell","-DTEST_OVERRIDE"],
                      ["-march=haswell","-DFABLE2_DISABLE_NATIVE_POSE_CONTROLLER"]):
            cmd = [cc,"-x","c++","-","-fuse-ld=lld-link","-fms-compatibility-version=19.44",
                   "-std=gnu++23","-DNOMINMAX","-DWIN32_LEAN_AND_MEAN","-DSPDLOG_COMPILED_LIB",
                   "-DSPDLOG_FMT_EXTERNAL","-O3","-ffp-contract=off","-I"+str(REPO/"src"),
                   "-I"+str(gen),"-isystem",str(sdk),*flags,"-o",exe]
            print("Route", flags, flush=True)
            result = subprocess.run(cmd,cwd=directory,env=env,input=source.encode(),
                                    stderr=subprocess.PIPE,stdout=subprocess.PIPE)
            if result.returncode:
                # A compilation diagnostic may quote a private line of code.
                errors = [x for x in result.stderr.decode(errors="replace").splitlines()
                          if "error:" in x or "undefined symbol" in x]
                raise RuntimeError("\n".join(errors[:8]))
            subprocess.run([exe],cwd=directory,env=env,check=True)


if __name__ == "__main__":
    main()
