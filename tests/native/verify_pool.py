"""Differential checks against generated PPC regions. No game inputs are redistributed."""
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile

repo = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(repo/"tools"))
import m1_pool as impl


def verify(gen, out, compiler):
    out.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=out) as name:
        work = Path(name)
        pch = "fable_2_pch.h"
        shutil.copyfile(gen/pch,work/pch)
        source = (work/pch).read_text()
        a = source.index("inline std::atomic<i32>& ppc_global_lock_count_()")
        b = source.index("} while (0)",source.index("#define REX_LEAVE_GLOBAL_LOCK",a)) + 11
        parts = [source[a:b]+"\n"]
        for part,(sym,_) in impl.SOURCE.items():
            f = f"fable_2_recomp.{part}.cpp"
            shutil.copyfile(gen/f,work/f)
            text = (gen/f).read_text()
            start = text.index(f"DEFINE_REX_FUNC({sym}) {{")
            body = text[start:text.index("\n}",start)+2]
            for i,(begin,end,new) in enumerate(impl.regions(part,body)):
                for prefix,region in [("old",body[begin:end]),("next",new)]:
                    if part == 53:
                        signature = "(State& ctx, uint32_t* base)"
                        parts.append(f"void {prefix}53{signature} {{\n{region}\n}}\n")
                    else:
                        label = {95:"83231574",267:"8323053C"}.get(part)
                        finish = f"loc_{label}: return true;" if label else {103:"loc_8323073C: return false;", 150:"loc_832303D0: return false;"}.get(part,"")
                        parts.append(f"bool {prefix}{part}_{i}(State& ctx, Memory& mem) {{\n"
                                     f"PPCXERRegister xer{{}}; PPCCRRegister cr6{{}};\n"
                                     f"{region}\nreturn false;\n{finish}\n}}\n")
        assert impl.apply(work)==5 and impl.apply(work)==0
        bad = work/"fable_2_recomp.53.cpp"
        bad.write_bytes(bad.read_bytes().replace(b"return ppc_global_lock", b"return bad_global_lock",1))
        try:
            impl.apply(work)
        except ValueError:
            pass
        else:
            raise AssertionError("Corrupt lock guard accepted")
        (work/"pool_checked.inc").write_text("".join(parts))
        exe=work/"pool.exe"
        sp.run([compiler,"-std=c++20","-O2","-I"+str(repo/"src"),"-I"+str(work),
                Path(__file__).with_name("Pool.cpp"),"-o",exe],cwd=work,check=True)
        sp.run([exe],cwd=work,check=True,timeout=60)


if __name__=="__main__":
    verify(Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3] if len(sys.argv)>3 else "clang++")
