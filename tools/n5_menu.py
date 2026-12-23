"""Instrument the two disc front-end functions only. No guest control-flow edits."""
from pathlib import Path
import re


_INCLUDE = '#include "core/hotfunc/render/N5Menu.h"\n'
_TAG = '  // n5-menu\n'


def _insert(body, anchor, statement, *, before=False):
    if body.count(anchor) != 1:
        raise RuntimeError(f"N5: expected one front-end marker {anchor!r}")
    line = '\t' + statement + _TAG
    return body.replace(anchor, line + anchor if before else anchor + line)


def _build(body, part):
    # Only use entry, named labels and return PCs. ctr/cr/xer may be locals.
    def after(anchor, statement):
        nonlocal body
        body = _insert(body, anchor + '\n', statement)

    def at_label(pc, phase):
        after(f'loc_{pc}:', f'n5.mark(fable_n5::{phase});')

    def at_call(pc, phase):
        nonlocal body
        body = _insert(body, f'\tctx.lr = 0x{pc};\n',
                       f'n5.mark(fable_n5::{phase});', before=True)

    def after_call(pc, statement):
        hits = re.findall(rf'\tctx\.lr = 0x{pc};\n\tREX_CALL_INDIRECT_FUNC\([^\n]+\);', body)
        if len(hits) != 1:
            raise RuntimeError(f"N5: missing or ambiguous dispatch at {pc}")
        after(hits[0], statement)

    if part == 294:
        after('\tREX_FUNC_PROLOGUE();', 'fable_n5::Loop<> n5;')
        # r30 holds the signed tick debt before the original >2 rebase.
        after('loc_823555F4:', 'n5.due(ctx.r30.s32);')
        after('\tProcessAndProcessAndProcess1604_821A5840(ctx, base);',
              'n5.mark(fable_n5::Gate);')
        at_call('823556F0', 'Face')
        at_label('823556F8', 'Tick')
        at_label('82355764', 'PostTick')
        at_call('823558E8', 'Front')
        at_label('823558E8', 'Scene')
        at_call('82355994', 'Submit')
        at_label('823559F0', 'YieldCall')
        after('\tYield_82CBD098(ctx, base);', 'n5.mark(fable_n5::Check);')
        after_call('82355A08', 'n5.finish();')
    else:
        after('\tREX_FUNC_PROLOGUE();', 'fable_n5::Trace<> n5; n5.ui();')
        # Both texture checks can branch directly to the shared epilogue.
        after('\t// lbz r11,276(r31)', 'n5.mark(fable_n5::UiClock);')
        at_call('82379D8C', 'Camera')
        at_label('82379E24', 'Particles')
        at_label('82379E3C', 'Screen')
        after_call('82379E58', 'n5.mark(fable_n5::ResetScene);')
        after_call('82379E6C', 'n5.mark(fable_n5::Draw);')
        after_call('82379E80', 'n5.mark(fable_n5::UiTail);')
        at_label('82379F1C', 'End')
    return body


def apply(generated_dir):
    """Validate all sites before writing. Return the number of updated files."""
    jobs = {294: 'sub_82355460', 17: 'ProcessAndProcessAndProcess1614_82379C10'}
    pending = []
    for part, func in jobs.items():
        path = Path(generated_dir) / f'fable_2_recomp.{part}.cpp'
        raw = path.read_bytes()
        nl = '\r\n' if b'\r\n' in raw else '\n'
        src = raw.decode('utf-8').replace('\r\n', '\n')
        sig = f'DEFINE_REX_FUNC({func}) ' + '{\n'
        if src.count(sig) != 1:
            raise RuntimeError(f'N5: expected exactly one {func} in {path.name}')
        start = src.index(sig)
        stop = src.index('\n}', start) + 1
        body = src[start:stop]
        clean = ''.join(line for line in body.splitlines(True) if not line.endswith(_TAG))
        patched = _build(clean, part)
        if _INCLUDE in src or body != clean:
            if src.count(_INCLUDE) != 1 or body != patched:
                raise RuntimeError(f'N5: incomplete or conflicting instrumentation in {path.name}')
            continue
        result = src[:start] + _INCLUDE + patched + src[stop:]
        pending.append((path, result.replace('\n', nl).encode('utf-8')))
    for path, data in pending:
        path.write_bytes(data)
        print('[recomp-patches] added N5 front-end measurements to', path.name)
    return len(pending)
