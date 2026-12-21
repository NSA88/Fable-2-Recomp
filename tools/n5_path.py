"""Disc-only pathfinder instrumentation. The original guest controls all events."""
import hashlib
from pathlib import Path

JOBS={
    206:('82275F00','53e28220b420f844e097dddea2529db2325d9f74a98f0f733658ab91b728f362'),
    113:('822BA4F0','1d22c0af92f2e1c907009d043f01cfecec3181c3fc066edf4654f3361074457d'),
    154:('8262DDD0','af7b2712933f4ab2f3fcc5d8a4d7509c2631f659907dda35c38b876affca6754'),
    230:('8262DE70','f6179e2e4e6cb74677863163ed0dde5c97e08e087929bd0808ba2b8f585a095c'),
    112:('8263B960','37b7dd04f137d9c24fb1d602a3e468766be8d17244becf576f002bbbbc6bd97f')
}
INCLUDE='#include "core/hotfunc/render/N5Path.h"\n'
TAG='  // n5-path\n'
def _updated(body,part):
    def edit(key,replacement):
        nonlocal body
        if body.count(key)!=1:
            raise RuntimeError(f'N5 pathfinder site changed in {part}: {key}')
        body=body.replace(key,replacement)
    def measured(pc,name,what):
        anchor=f'\tctx.lr = 0x{pc};\n\t{name}(ctx, base);\n'
        edit(anchor,'\t{ fable_n5::path::Measure<fable_n5::path::Step::'+what+'> pf_time;'+TAG+anchor+'\t}'+TAG)
    if part==206:
        measured('82276120','CriticalSection_EnterOrTry_82200688','Acquire')
        key='loc_82276150:\n'
        edit(key,key+'\tfable_n5::path::Emit(false);'+TAG)
    if part==113:
        measured('822BA584','KeWaitForMultipleObjects_NoApcRetry','Finished')
    if part==154:
        measured('8262DE18','sub_8262DE70','Batch')
        key='\tctx.lr = 0x8262DE2C;\n\t__imp__RtlLeaveCriticalSection(ctx, base);\n'
        edit(key,key+'\tfable_n5::path::Emit(true);'+TAG)
    if part==230:
        key='loc_8262DEE4:\n'
        edit(key,key+'\tfable_n5::path::Searches(ctx.r31.u32);'+TAG)
    if part==112:
        measured('8263B988','CriticalSection_EnterOrTry_82200688','Callback')
    return body

def apply(generated_dir):
    pending=[]
    for part,(pc,expected) in JOBS.items():
        p=Path(generated_dir)/f'fable_2_recomp.{part}.cpp'
        data=p.read_bytes()
        src=data.decode('utf-8').replace('\r\n','\n')
        sig=f'DEFINE_REX_FUNC(sub_{pc}) '+'{'
        if src.count(sig)!=1: raise RuntimeError(p.name)
        a=src.index(sig)
        b=src.index('\n}',a)+2
        fn=src[a:b]
        clean=''.join(row for row in fn.splitlines(True) if not row.endswith(TAG))
        if hashlib.sha256(clean.encode()).hexdigest()!=expected:
            raise RuntimeError(f'Review disc pathfinder {pc} before applying N5')
        result=_updated(clean,part)
        if INCLUDE in src or fn!=clean:
            if not src[:a].endswith(INCLUDE) or src.count(INCLUDE)!=1 or result!=fn:
                raise RuntimeError(f'Partial N5 pathfinder patch in {pc}')
            continue
        nl='\r\n' if b'\r\n' in data else '\n'
        pending.append((p,(src[:a]+INCLUDE+result+src[b:]).replace('\n',nl).encode()))
    for p,contents in pending:
        p.write_bytes(contents)
    if pending:print('[recomp-patches] added pathfinder timings to',len(pending),'files')
    return len(pending)
