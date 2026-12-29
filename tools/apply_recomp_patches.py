#!/usr/bin/env python3
"""Apply recomp-level patches to codegen's output (generated/default/*.cpp).

Recomps run NATIVE code, so a Xenia code-region patch (a guest .text byte
change) has no runtime effect on its own. PREFERRED mechanism: the SDK's
mid-asm hooks ([[entrypoint.midasm_hook]] in fable_2_manifest.toml + a hook
function in src/fable2_hooks.cpp) - see docs/feature/guest_patches/technical.md. This script is the
fallback for patches that cannot be expressed as hooks (e.g. constants
baked into memory operands). It runs as a build step between codegen and
compiling fable_2_recomp (wired in CMakeLists.txt), keyed on
codegen.build.stamp, so patches survive codegen re-runs.

Patches are applied as anchored text replacements with a unique marker
comment (idempotent: already-patched files are left alone). Missing anchors
are a hard error - a silently-skipped patch is worse than a failed build.

Set FABLE2_RECOMP_PATCHES=0 to skip all patches (used for A/B runs).
"""

import os
import sys

GENERATED_DIR = sys.argv[1] if len(sys.argv) > 1 else "generated/default"

# Each patch: (name, anchor, replacement). The anchor must occur exactly once
# per generated file that contains the target function. The replacement ends
# with the patch's marker comment, which is the idempotency check.
# Patches that cannot be expressed as a [[entrypoint.midasm_hook]] (see
# docs/feature/guest_patches/technical.md).
PATCHES = []

MARKER = "// [recomp-patch: "



NATIVE_LOOPS = [
    ('fable_2_recomp.240.cpp', 'DEFINE_REX_FUNC(Pose_BlendForDraw_8222E300) {', 'loc_8222E4E8:', 'NativePose.h', 'fable2::pose::ComposePrefix(ctx, base);', '2d5791c621559b9607bdd8762b7d3dd071e744685e7a665a13978de805cc9ff7'),
    ('fable_2_recomp.169.cpp', 'DEFINE_REX_FUNC(sub_82A07398) {', 'loc_82A07498:', 'NativeTrail.h', 'if (ctx.r6.u32 == 48 && ctx.r8.u32 == 1) fable2::fx::trail::Advance<fable2::fx::trail::Linear48>(ctx, base);', '086611be8d9b46c5481fe57017b390686d307d91e0dc9454d8f5dc05b0cdb7da'),
    ('fable_2_recomp.292.cpp', 'DEFINE_REX_FUNC(sub_82A07E18) {', 'loc_82A07F20:', 'NativeTrail.h', 'if (ctx.r10.u32 == 1) fable2::fx::trail::Advance<fable2::fx::trail::Ring32>(ctx, base);', 'f3ded200428dff48076034b9197302d833598cbab2f194b4b669367361e8ae74'),
    ('fable_2_recomp.257.cpp', 'DEFINE_REX_FUNC(sub_82A08758) {', 'loc_82A08870:', 'NativeTrail.h', 'if (ctx.r10.u32 == 1) fable2::fx::trail::Advance<fable2::fx::trail::Ring96>(ctx, base);', '4c6543fc511915f38b347b0b3a43917a72f8cbc115b2393528e3d39b1c972d95'),
    ('fable_2_recomp.147.cpp', 'DEFINE_REX_FUNC(sub_8322A4A8) {', 'loc_8322A5F8:', 'EffectBounds.h', '{ const auto n = ctx.r11.u32; fable2::fx::BoundsPrefix(ctx, base); fable2::fx::Report<2>(n-ctx.r11.u32); }', '0725f895e192c7ab0bc0ad025f704cb9f1376b6f3bb20b97262ad7ef96a74974'),
    ('fable_2_recomp.139.cpp', 'DEFINE_REX_FUNC(ProcessAndProcessAndProcess594_8321BA10) {', 'loc_8321BB74:', 'Phases.h', 'if (fable2::fx::AdvancePhases(ctx, base, xer, cr0)) { fable2::fx::Report<1>(1); goto loc_8321BC34; }', '6280d103c464e1d2028c0dfec8d72a13f0051e78f1ef5e1d2923c79d2ed1c731'),
]


def verify_blend_helpers(files):
    """The first animation pass inlines these two translated leaf routines."""
    from hashlib import sha256
    from pathlib import Path
    for part, name, expected in (
        (125,'Pose_BlendBone_8222E5D0','00e4cd9c105f2de8a212ebf8642017d2db8929118b476cedeec4e154d66b5367'),
        (196,'Bone_BuildMatrix_8222E208','03ec8959c823edbd00b4ca0818d0d2de522cb5a7e93afd0a085a26864b13a425')):
        preferred = f'fable_2_recomp.{part}.cpp'
        for f in sorted(files, key=lambda x:x != preferred):
            data = (Path(GENERATED_DIR) / f).read_text(encoding='utf-8')
            sig = 'DEFINE_REX_FUNC('+name+') {'
            if sig not in data:
                continue
            start = data.index(sig)
            fn = data[start:data.index('\n}',start)+2]
            if data.count(sig)!=1 or sha256(fn.encode()).hexdigest() != expected:
                raise RuntimeError('Review native animation helper: '+name)
            break
        else:
            raise RuntimeError('Missing animation helper: '+name)


def apply_native_loop(files, preferred, name, label, header, statement, expected):
    """Match the exact generated PPC body before inserting a native prefix."""
    from hashlib import sha256
    from pathlib import Path
    if header == 'NativePose.h':
        include = '// [recomp-patch: native-pose]\n'
    else:
        include = '// [recomp-patch: native-fx-'+label[4:-1]+']\n'
        include += '#include "core/hotfunc/render/EffectStats.h"\n'
    include += f'#include "core/hotfunc/render/{header}"\n'
    invoke = ("#if defined(__AVX2__) && defined(__clang__) && !defined(__FAST_MATH__)\n"
              f"\t{statement}\n#endif\n")
    pose = header == 'NativePose.h'
    if pose:
        prior_include = include
        include += '#include "core/hotfunc/render/NativeBlend.h"\n'
        first = 'loc_8222E3C4:\n'
        blend = invoke.replace(statement, 'fable2::pose::blend::Prefix(ctx, base);')
    for f in sorted(files, key=lambda x:x != preferred):
        path = Path(GENERATED_DIR) / f
        data = path.read_text(encoding="utf-8")
        if name not in data:
            continue
        if data.count(name) != 1:
            raise RuntimeError("Ambiguous native loop: "+name)
        start = data.index(name)
        stop = data.index("\n}", start)+2
        fn = data[start:stop]
        clean = fn.replace(invoke+label, label, 1)
        if pose:
            clean = clean.replace(first+blend, first, 1)
        if sha256(clean.encode()).hexdigest() != expected or clean.count(label)!=1:
            raise RuntimeError("Generated code changed, review before recompiling: "+name)
        target = clean.replace(label, invoke+label, 1)
        prefix = data[:start]
        prior = target
        if pose:
            target = target.replace(first, first+blend, 1)
        if fn == target and prefix.endswith(include):
            return 0
        # Permit migration of the previously verified single-pass hook.
        if pose and fn == prior and prefix.endswith(prior_include):
            prefix = prefix[:-len(prior_include)]
        elif fn != clean or include in data or (pose and prior_include in data):
            raise RuntimeError("Partial native loop patch: "+name)
        path.write_text(prefix+include+target+data[stop:],encoding="utf-8",newline="\n")
        print("[recomp-patches] added",label,"to",f)
        return 1
    raise RuntimeError("Missing native loop: "+name)


def apply_n1(files):
    """Match complete translated functions. Do not change guest control flow."""
    from hashlib import sha256
    from pathlib import Path
    total=0
    ph=Path(GENERATED_DIR)/"fable_2_pch.h"
    if sha256(ph.read_text(encoding="utf-8").encode()).hexdigest() != "2fce45a4a1378314b4850aa85e8f21ff33f38cbb653ba2d86f22f5d9cb9000de":
        raise RuntimeError("Review PPC global lock / register definitions before applying N1")
    for part, name, original_hash, patched_hash in [
        [60, 'PresentFrame_82B69488', '7df6e424e2c97cd97c4b668ad220e2e0c6f0ca902db28ca57c3903d4482b5e6c', 'e93fadb685c30e0e09c2b40529013e869426e379239558168dbb2a58a53c5ffa'],
        [135, 'Release_RefCounted_829FF648', '4ca63c2d5fa370dca07dd6100b6b4c768be0a1360f81764fd2673743de48405a', 'a56b61c2db7efd61d73eab5cb389389b31024dd46f8b19490dbfe18d4e984812'],
        [210, 'MainRenderLoop_82B9CD68', '3e6a0886907a81957539dcc214d7cc2a4e654266611e47cf11fe4281082490e2', '206d9f0e5911584282ee6318ea1caaedc5dd470778c6375f0e89f5a97889afd1']
    ]:
        file=f'fable_2_recomp.{part}.cpp'
        path=Path(GENERATED_DIR)/file
        data=path.read_text(encoding="utf-8")
        sig=f'DEFINE_REX_FUNC({name}) ' + '{'
        if file not in files or data.count(sig)!=1:
            raise RuntimeError('Missing or ambiguous N1 function '+name)
        i=data.index(sig)
        j=data.index('\n}',i)+2
        fn=data[i:j]
        inc='// [recomp-patch: N1-'+name+']\n#include "core/hotfunc/render/N1Frame.h"\n'
        if part==135:
            inc+='#include "core/hotfunc/refcount/NativeRelease.h"\n'
        digest=sha256(fn.encode()).hexdigest()
        if digest==patched_hash and data[:i].endswith(inc):
            continue
        if digest!=original_hash or inc in data:
            raise RuntimeError('Check generated function before N1 patch '+name)
        def once(anchor,after):
            nonlocal fn
            if fn.count(anchor)!=1:
                raise RuntimeError('Missing N1 anchor in '+name+': '+anchor)
            fn=fn.replace(anchor,after)
        if part==135:
            a=fn.index('loc_829FF668:')
            b=fn.index('\t// mr r11,r10',a)
            original=fn[a:b]
            once(original,'\tif (fable_n1::Profile()) ++fable_n1::thread_window().refs;\n'
                 '\tif (fable_n1::NativeReleaseEnabled()) {\n'
                 '\t\tfable_n1::ReleaseDecrement829FF668(ctx, base, ea, xer, cr0, reserved);\n'
                 '\t} else {\n'+original+'\t}\n')
        else:
            once('\tREX_FUNC_PROLOGUE();','\tREX_FUNC_PROLOGUE();\n\tfable_n1::Timer n1_time;')
            if part==60:
                once('loc_82B6966C:', '\tn1_time.begin();\nloc_82B6966C:\n\t++n1_time.retries;')
                once('loc_82B696B4:','\tn1_time.finish(fable_n1::BeforeSwap);\nloc_82B696B4:')
            else:
                once('\tFrameLimiterWait_82242628(ctx, base);', '\tn1_time.begin();\n'
                     '\tFrameLimiterWait_82242628(ctx, base);\n\tn1_time.finish(fable_n1::FrameWait);')
                once('loc_82B9D430:', '\tn1_time.begin();\nloc_82B9D430:')
                once('\tif (!cr6.lt) goto loc_82B9D430;',
                     '\tif (!cr6.lt) {\n\t\tfable_n1::PauseRetry(++n1_time.retries);\n'
                     '\t\tgoto loc_82B9D430;\n\t}')
                once('loc_82B9D454:', 'loc_82B9D454:\n\tn1_time.finish(fable_n1::Progress);')
                once('loc_82B9D464:', 'loc_82B9D464:\n\tif (fable_n1::Profile()) fable_n1::thread_window().flush();')
        if sha256(fn.encode()).hexdigest()!=patched_hash:
            raise RuntimeError('Unexpected N1 patch output '+name)
        path.write_text(data[:i]+inc+fn+data[j:],encoding="utf-8",newline="\n")
        total+=1
        print('[recomp-patches] added N1 to',name)
    return total


def apply_n3_time(files):
    """Observe guest time without modifying the control flow or PPC state."""
    from pathlib import Path
    jobs={
      91: ('ProcessAndVcallAndReturn2_822BE530', [
          ('ctx.f12.f64 = ctx.f13.f64 * ctx.f0.f64;', 'if (fable_n3::Watch()) fable_n3::Clock<91>("ui_convert",REX_LOAD_U32(ctx.r1.u32+88),ctx.f12.f64,0,ctx.f0.f64,0.,ctx.f13.f64);')]),
      294: ('ProcessAndProcessAndProcess1611_822BE580', [
          ('ctx.lr = 0x822BE600;\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);\n\t// lwz r9,80(r31)\n\tctx.r9.u64 = REX_LOAD_U32(ctx.r31.u32 + 80);','fable_n3::Clock<294>("presentations",ctx.r31.u32,ctx.r3.s32,0,1.,0.,ctx.r9.u32);')]),
      108: ('ProcessAndTimebaseAndReturn_822BE4B8', [
          ('ctx.r3.u64 = ctx.r5.u64 - ctx.r6.u64;', 'if (fable_n3::Watch()) fable_n3::Clock<108>("timer_us",ctx.r31.u32,ctx.r3.s64/1000000.,REX_LOAD_U32(ctx.r1.u32+104),double(ctx.r8.u64),0.,double(REX_LOAD_U32(ctx.r31.u32)));')]),
      176: ('GuiManager_Update_82286B40', [
          ('ctx.lr = 0x82286C7C;', 'fable_n3::Clock<1761>("gui_a",ctx.r31.u32,ctx.f1.f64);'),
          ('ctx.lr = 0x82286CB0;', 'fable_n3::Clock<1762>("gui_b",ctx.r31.u32,ctx.f1.f64);')]),
      213: ('ProcessAndProcessAndProcess8_82284218', [
          ('ctx.lr = 0x822842C4;', 'fable_n3::Curve(ctx.r30.u32,ctx.r31.u32,ctx.r9.s32);')]),
      226: ('GameFrame_HfTickUpdate_82278C90', [
          ('ctx.lr = 0x82278D54;', 'if (fable_n3::Watch()) fable_n3::first_target=ctr.u32;'),
          ('ctx.lr = 0x82278D6C;', 'fable_n3::Clock<226>("frame",fable_n3::first_target,ctx.f1.f64,ctr.u32,1.,0.,ctx.f30.f64);')]),
      257: ('Timer_GetElapsed_822B6D70', [
          ('ctx.f5.f64 = ctx.f6.f64 * ctx.f12.f64;', 'fable_n3::Clock<257>("gui_s",ctx.r31.u32,ctx.f6.f64,0,ctx.f12.f64,0.,ctx.f13.f64);')]),
      258: ('sub_82293568', [
          ('ctx.f29.f64 = double(float(ctx.f30.f64 - ctx.f0.f64));', 'fable_n3::Clock<258>("delta",ctx.r31.u32,ctx.f30.f64,0,1.,ctx.f29.f64,ctx.r11.u32);')])}
    pending=[]
    inc='#include "core/hotfunc/render/N3GuiTime.h"\n'
    for part,(name,sites) in jobs.items():
        file=f'fable_2_recomp.{part}.cpp'
        path=Path(GENERATED_DIR)/file
        data=path.read_text(encoding='utf-8')
        sig=f'DEFINE_REX_FUNC({name}) '+'{'
        if file not in files or data.count(sig)!=1: raise RuntimeError(name)
        i=data.index(sig)
        j=data.index('\n}',i)
        fn=data[i:j]
        done=inc in data
        for anchor,call in sites:
            before='\t'+anchor+'\n'
            after=before+'\t'+call+'\n'
            if fn.count(before)!=1 or done!=(fn.count(after)==1):
                raise RuntimeError('Unexpected N3 site '+name+' '+anchor)
            if not done: fn=fn.replace(before,after)
        if not done: pending.append((path,data[:i]+inc+fn+data[j:]))
    for p,s in pending:
        p.write_text(s,encoding='utf-8',newline='\n')
        print('[recomp-patches] added menu diagnostics to',p.name)
    return len(pending)


def apply_n4_spans(files):
    """Observe inclusive time in front-end code, including its dynamic dispatch."""
    from pathlib import Path
    jobs={
      25:('ProcessAndProcessAndProcess1294_822B3848',[]),
      176:('GuiManager_Update_82286B40',['82286CD4']),
      294:('ProcessAndProcessAndProcess1611_822BE580',['822BE638'])}
    inc='#include "core/hotfunc/render/N4MenuSpan.h"\n'
    pending=[]
    for part,(name,calls) in jobs.items():
        path=Path(GENERATED_DIR)/f'fable_2_recomp.{part}.cpp'
        data=path.read_text(encoding='utf-8')
        sig=f'DEFINE_REX_FUNC({name}) '+'{'
        if path.name not in files or data.count(sig)!=1: raise RuntimeError(name)
        i=data.index(sig)
        j=data.index('\n}',i)
        fn=data[i:j]
        done=inc in data
        entry='\tREX_FUNC_PROLOGUE();\n'
        edits=[(entry,entry+f'\tfable_n4::Span<{part}> n4scope(uint32_t(ctx.lr));\n')]
        for pc in calls:
            old=f'\tctx.lr = 0x{pc};\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);\n'
            edits.append((old,'\tn4scope.next(ctr.u32,ctx.r3.u32);\n'+old+'\tn4scope.returned();\n'))
        for before,after in edits:
            if fn.count(before)!=1 or done!=(fn.count(after)==1):
                raise RuntimeError('Unexpected N4 site '+name)
            if not done: fn=fn.replace(before,after)
        if not done: pending.append((path,data[:i]+inc+fn+data[j:]))
    for p,s in pending:
        p.write_text(s,encoding='utf-8',newline='\n')
        print('[recomp-patches] added front-end timing to',p.name)
    return len(pending)


def apply_n4_curve(files):
    """Select a checked native timestamp scan. Untouched original loop is the fallback."""
    from hashlib import sha256
    from pathlib import Path
    name="fable_2_recomp.92.cpp"
    path=Path(GENERATED_DIR)/name
    data=path.read_text(encoding="utf-8")
    sig='DEFINE_REX_FUNC(Access2DElement_82283FB0) {'
    if name not in files or data.count(sig)!=1: raise RuntimeError(name)
    a=data.index(sig)
    b=data.index("\n}",a)
    fn=data[a:b]
    key=sha256(fn.encode()).hexdigest()
    if key=="e30267e2d87f4946ade215cbbd9ed1bf59e9d7ce8e9e4afd7bd8f317e0838f26":return 0
    if key!="c22d49ae6731747e9377d8a2a3768819844ec0fe04198b87c8a564e44b71b2df":raise RuntimeError("Review updated GameFace access before applying N4")
    i=data.index("loc_8228404C:\n",a)
    add="""	// N4 GameFace curve scan. Test flag only. A single check per curve,
	// before the original loop label, never on a loop backedge.
	{
		static const bool local_scan = [] {
			const char* flag = std::getenv("FABLE_N4_CURVES");
			return flag && flag[0] == '1' && flag[1] == 0;
		}();
		if (local_scan) {
			// Native ordered scan. FPSCR was put in non-flushing mode by the first
			// timestamp read above. CR6 is overwritten by cmpw at 0x82284068.
			// Keep every volatile guest read, including the final sentinel. Repeated
			// times and unordered comparisons must advance to the next key.
			{
				auto key = ctx.r11.u64;
				auto address = ctx.r9.u64;
				const auto end = ctx.r6.s32;
				const double position = ctx.f5.f64;
				if (static_cast<int32_t>(key) < end) {
					double stamp;
					do {
						address += 24u;
						++key;
						temp.u32 = REX_LOAD_U32(static_cast<uint32_t>(address));
						stamp = static_cast<double>(temp.f32);
						if (stamp > position) break;
					} while (static_cast<int32_t>(key) < end);
					ctx.r9.u64 = address;
					ctx.r11.u64 = key;
					ctx.f0.f64 = stamp;
				}
			}
			goto loc_82284068;
		}
	}
"""
    updated=data[a:i]+add+data[i:b]
    if sha256(updated.encode()).hexdigest()!="e30267e2d87f4946ade215cbbd9ed1bf59e9d7ce8e9e4afd7bd8f317e0838f26":raise RuntimeError(name)
    path.write_text(data[:a]+updated+data[b:],encoding="utf-8",newline="\n")
    print("[recomp-patches] added optional GameFace scan to",name)
    return 1


def apply_native_passes(files):
    """Validate the full N8 codegen output before editing its native paths."""
    verify_blend_helpers(files)
    # The measured M4 link used the original particle, phase, bounds and
    # trail loops. Keep the optional experiments available to standalone users.
    m4 = "--m4" in sys.argv[2:]
    applied_total = sum(apply_native_loop(files, *row) for row in NATIVE_LOOPS
                        if not m4 or row[3] == "NativePose.h")
    applied_total += apply_n1(files)
    applied_total += apply_n3_time(files)
    applied_total += apply_n4_spans(files)
    applied_total += apply_n4_curve(files)
    import n5_menu
    applied_total += n5_menu.apply(GENERATED_DIR)
    import n5_path, n5_particle
    applied_total += n5_path.apply(GENERATED_DIR)
    if not m4:
        applied_total += n5_particle.apply(GENERATED_DIR)
    import n6_menu
    applied_total += n6_menu.apply(GENERATED_DIR)
    import n7_gc
    applied_total += n7_gc.apply(GENERATED_DIR)
    import n7_world_gc, n7_lookup
    applied_total += n7_world_gc.apply(GENERATED_DIR)
    applied_total += n7_lookup.apply(GENERATED_DIR)
    import n8_crowd
    applied_total += n8_crowd.apply(GENERATED_DIR)
    import n8_lod
    applied_total += n8_lod.apply(GENERATED_DIR)
    import n8_schedule
    applied_total += n8_schedule.apply(GENERATED_DIR)
    import m1_lua_array
    applied_total += m1_lua_array.apply(GENERATED_DIR)
    import m1_pool
    applied_total += m1_pool.apply(GENERATED_DIR)
    import m1_pose
    applied_total += m1_pose.apply(GENERATED_DIR)
    import m1_texture_heap
    applied_total += m1_texture_heap.apply(GENERATED_DIR)
    import m1_texture_decode
    applied_total += m1_texture_decode.apply(GENERATED_DIR)
    import m1_texture_residency
    applied_total += m1_texture_residency.apply(GENERATED_DIR)
    import m1_collision
    applied_total += m1_collision.apply(GENERATED_DIR)
    import m2_light
    applied_total += m2_light.apply(GENERATED_DIR)
    import n8_halo
    applied_total += n8_halo.apply(GENERATED_DIR)
    return applied_total


def main() -> int:
    if os.environ.get("FABLE2_RECOMP_PATCHES") == "0":
        print("[recomp-patches] FABLE2_RECOMP_PATCHES=0 - skipping")
        return 0

    files = sorted(
        f for f in os.listdir(GENERATED_DIR) if f.startswith("fable_2_recomp.") and f.endswith(".cpp")
    )
    if not files:
        print(f"[recomp-patches] ERROR: no fable_2_recomp.*.cpp in {GENERATED_DIR}", file=sys.stderr)
        return 1

    applied_total = apply_native_passes(files)
    for name, anchor, replacement in PATCHES:
        marker = MARKER + name + "]"  # MARKER ends with a space
        found = False
        for fname in files:
            path = os.path.join(GENERATED_DIR, fname)
            with open(path, "rb") as f:
                data = f.read().decode("utf-8")
            if marker in data:
                found = True  # already applied (idempotent)
                continue
            first = data.find(anchor)
            if first < 0:
                continue
            if not anchor or data.find(anchor, first + 1) >= 0:
                print(f"[recomp-patches] ERROR: ambiguous anchor for '{name}' in {fname}",
                      file=sys.stderr)
                return 1
            data = data.replace(anchor, replacement, 1)
            with open(path, "wb") as f:
                f.write(data.encode("utf-8"))
            found = True
            print(f"[recomp-patches] applied '{name}' in {fname}")
            applied_total += 1
        if not found:
            print(f"[recomp-patches] ERROR: anchor for '{name}' not found in any "
                  f"{len(files)} file(s) under {GENERATED_DIR}", file=sys.stderr)
            return 1

    print(f"[recomp-patches] done ({applied_total} applied now, rest already present)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
