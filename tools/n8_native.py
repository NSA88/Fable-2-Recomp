"""M3-Next transformations. Refuse drift in generated inputs before editing copies."""
from hashlib import sha256
import re
units = {
    34: '2bf2514f2e1cfc16df5764cb773535176fade14e39dea0c25060ba6dfff0aa98',
    157: '003c3625716adecc68bc785e1383dcc573b5be573eda8d2bb08e79e4856f9098',
    170: 'd2980ff808795f98970f3037b07adb0bdb2174fcac76ba42854bd71a4e697cf3',
    222: 'a00c1588fb342e8c373bac17091014eefb7662d5a87a47a8b0062e2a45ae2239',
}
helpers = {f'__{op}gprlr_{i}': (i, op == 'rest')
           for op in ('save', 'rest') for i in range(14,32)}

def declarations(external):
    lines=['#include <rex/ppc/gpr_lr.h>', '#pragma push_macro("REX_FUNC_PROLOGUE")',
           '#include "core/fable2_func_trace.h"', '#pragma pop_macro("REX_FUNC_PROLOGUE")']
    for name,(first,restore) in helpers.items():
        spec = 'extern "C" void '+name if external else 'static __forceinline void n8'+name
        lines += ['extern "C" void __imp__'+name+'(PPCContext&, uint8_t*);',
                  spec+'(PPCContext& __restrict ctx, uint8_t* base) {',
                  # Preserve trace names and avoid double-counting fallback entries.
                  '    if (fable2::functrace::enabled())',
                  f'        return __imp__{name}(ctx, base);',
                  f'    if (!rex::ppc::try_gpr_lr<{first}, {str(restore).lower()}>(ctx, base))',
                  f'        __imp__{name}(ctx, base);', '}']
    return '\n'.join(lines)+'\n'

def transform(index, text):
    if sha256(text.encode()).hexdigest()!=units[index]:
        raise ValueError(f'Unreviewed source for unit {index}')
    if index==34:
        text=sweep(text)
    # Restrict expansion to the small, common prologues. Keep existing
    # specialized crowd helpers and all other ABI variants intact.
    text,n=re.subn(r'\b__(save|rest)gprlr_(2[6-9]|3[01])\(ctx, base\);',
                   lambda m:'n8'+m[0],text)
    first,rest=text.split('\n',1)
    # Unit 34 previously inherited the tracing prologue from cmake_pch.hxx.
    # The other three units keep the packet build's original prologue.
    trace = '#include "core/fable2_func_trace.h"\n' if index==34 else ''
    return first+'\n'+trace+declarations(False)+rest,n

# Entrances inside loops are local backedges only. Retain the scalar
# sections for unusual memory views, unaligned stack frames and split spans.
regions = [
    ('pack', '// stvx128 v0,r0,r11', '// bgt cr6,0x82dfc7b0'),
    ('clear', 'loc_82DFC7E4:', 'loc_82DFC7FC:'),
    ('forward', 'loc_82DFC854:', 'loc_82DFC8BC:'),
    ('reverse', 'loc_82DFC90C:', 'loc_82DFC974:'),
    ('expand', 'loc_82DFD168:', 'loc_82DFD1AC:'),
]
def original(text):
    return text[text.index('DEFINE_REX_FUNC(sub_82DFC6A8)'):].split('DEFINE_REX_FUNC(',2)[1]
def fragments(text):
    body = original(text)
    for name,begin,end in regions:
        i=body.index(begin)
        j=body.index(end,i)
        old=body[i:j].rstrip()
        if name=='pack':
            new='''if (!(ctx.r11.u32 & 15u)) {
        fable::sweep::pack(ctx, base);
        cr6.compare<uint32_t>(ctx.r11.u32, ctx.r6.u32, xer);
    } else {
    '''+old+'''
    }'''
        elif name=='clear':
            new='''if (fable::sweep::clear(ctx, base)) {
        cr6.compare<int32_t>(ctx.r11.s32, 0, xer);
    } else {
    '''+old+'''
    }'''
        elif name=='expand':
            new='''if (fable::sweep::expand(ctx, base)) {
        cr6.compare<uint32_t>(ctx.r11.u32, ctx.r8.u32, xer);
    } else {
    '''+old+'''
    }'''
        else:
            backward='true' if name=='reverse' else 'false'
            new=f'fable::sweep::endpoints<{backward}>(ctx, base, cr6, xer);'
        yield name,old,new,end

def sweep(text):
    prefix,body=text.split('DEFINE_REX_FUNC(sub_82DFC6A8)')
    for _,old,new,_ in fragments(text):
        if body.count(old)!=1:
            raise ValueError('Ambiguous sweep region')
        body=body.replace(old,new)
    return prefix+'#include "SweepQuery.h"\nDEFINE_REX_FUNC(sub_82DFC6A8)'+body

# Scene pass and state-stack call sites on the reviewed M3 inputs. Reject
# drift before inlining any guest operations. Keep trace-enabled calls intact.
scene_units = {
    11: '33095bcf6b3e4369771763a79a0cc00a0443b298ef264c61e97c8d20a3279898',
    100: '62306383387330afafb1549031d9f8d29eeecb68531ad1afccbe658cc845509c',
    129: 'a7e998f04302336e56465dbf8a2e8f49731fe2b46d48c9431eff864f57c5a7b8',
    135: '8e84b3a3284e34853ba6b32e31a4f44a4fb152234914a1bc9d6effe8d621b380',
}

plane_targets = (
    (18, 'ProcessAndProcessAndProcess624_82236338',
     'c54ca9ec65a718d9d187c98206207885978a92fece2509e98290c1fe2104fa03'),
    (287, 'ProcessAndProcessAndProcess1008_82201DE8',
     '3ecef21dc8fffb3f6c72a2186313498eca453d076a7907309f44114290ca2b7d'),
)

def plane_body(text, name, digest):
    start = text.index('DEFINE_REX_FUNC('+name+') {')
    body = text[start:text.index('\n}', start)+2]
    if sha256(body.encode()).hexdigest() != digest:
        raise ValueError(f'Plane test changed: {name}')
    return body[body.index('{'):]

def scene_transform(index, text):
    if sha256(text.encode()).hexdigest() != scene_units[index]:
        raise ValueError(f'Unreviewed source for scene unit {index}')
    if index == 11:
        return text  # DrawList.h is included by the existing Scene.h
    name = {100: '821CB260', 129: '8221F478', 135: '82297258'}[index]
    start = re.search(r'DEFINE_REX_FUNC\(\w+_'+name+r'\) \{', text).start()
    end = text.index('\n}', start)
    body = text[start:end]
    body = re.sub(r'\b__(save|rest)gprlr_(26|28)\(ctx, base\);',
                  lambda match: 'n8'+match[0], body)
    if index == 100:
        for i, (_, target, _) in enumerate(plane_targets):
            call = target+'(ctx, base);'
            if body.count(call) != 1:
                raise ValueError(target)
            body = body.replace(call, 'if (fable2::functrace::enabled()) '+call+
                                '\n\telse fable::scene::testPlanes<'+
                                ('true' if i else 'false')+'>(ctx, base);')
    for dst, src in {100: [(12, 13)], 135: [(6, 8), (5, 7)]}.get(index, []):
        begin = body.index(f'\t// vupkd3d128 v{dst},v{src},20')
        stop = body.index('\n\t// ', begin+2)
        body = body[:begin]+f'\tfable::scene::unpackBounds(ctx.v{dst}, ctx.v{src});'+body[stop:]
    first, rest = (text[:start]+body+text[end:]).split('\n', 1)
    trace = '#include "core/fable2_func_trace.h"\n' if index in (100,135) else ''
    return first+'\n'+trace+declarations(False)+'#include "Visibility.h"\n'+rest
