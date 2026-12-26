"""Verify the native decision regions against the local recompiler output."""
import os
import shutil
import subprocess as sp
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

repo = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(repo/'tools'))
import n8_schedule as impl


def verify(gen, out, compiler):
    out.mkdir(exist_ok=True,parents=True)
    with TemporaryDirectory(dir=out) as name:
        work=Path(name)
        def file(part): return work/f'fable_2_recomp.{part}.cpp'
        for part in impl.SOURCE:
            shutil.copyfile(gen/file(part).name,file(part))
        original={p:f.read_bytes() for p in impl.SOURCE if (f:=file(p))}
        file(214).write_bytes(original[214].replace(b'loc_822144E8:',b'bad_region:'))
        try:
            impl.apply(work)
        except ValueError:
            pass
        else:
            raise AssertionError("unverified function accepted")
        assert original[3]==file(3).read_bytes() and original[146]==file(146).read_bytes()
        file(214).write_bytes(original[214])
        assert impl.apply(work)==3 and impl.apply(work)==0
        variants=[]
        for prefix in ('old','new'):
            def body(part):
                text=(original[part].decode() if prefix=='old' else file(part).read_text())
                return impl.function(text.replace('\r\n','\n'),impl.SOURCE[part][0])
            def emit(kind,code):
                variants.append('int '+prefix+kind+'(State& ctx,Memory& ram) {\n'
                      'Compare cr0{},cr6{}; Flags xer{}; PPCRegister temp{};\n'+code+'\nreturn 0;\n}\n')
            ai=body(3)
            lo=ai.index('\n',ai.index('if (!cr0.gt) goto loc_82213D64;'))
            emit('Search',ai[lo:ai.index('loc_82213D64:')])
            lo=ai.index('\n',ai.index('sub_82290090(ctx, base);'))
            tail=ai[lo:ai.index('loc_82213EC8:')]
            emit('Zones',tail.replace('__restgprlr_29(ctx, base);','').replace('return;', 'return 0;'))
            vis=body(146)
            lo=vis.index('\n',vis.index('if (cr6.gt) goto loc_82214370;'))
            emit('Refresh',vis[lo:vis.index('loc_82214370:')].replace('goto loc_8221440C;', 'return 1;'))
            mask=body(214)
            lo=mask.index('\n',mask.index('ctx.r11.u64 = ctx.r8.u64 - ctx.r7.u64;'))
            for tag,index in [('Age',lo),('Plain',mask.index('loc_822144E8:'))]:
                code=mask[index:mask.index('loc_8221450C:')]
                code=code.replace('goto loc_8221450C;','return 0;')
                code=code.replace('goto loc_8221444C;','{ctx.r3.u64=1;return 0;}')
                emit(tag,code)
        (work/'verified_schedule_regions.inc').write_text(''.join(variants))
        exe=work/('verify.exe' if os.name=='nt' else 'verify')
        sp.run([compiler,'-std=c++20','-O2','-ffp-model=strict','-ffp-contract=off',
                '-I'+str(repo/'src'),'-I'+str(work),str(Path(__file__).with_name('EntitySchedule.cpp')),
                '-o',exe],cwd=work,check=True)
        sp.run([exe],check=True,cwd=work)


if __name__=='__main__':
    verify(Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3] if len(sys.argv)>3 else 'clang++')
