"""Specialize the checked integer-array path in the generated Fable II Lua TUs.

Call restore() before the earlier dispatch generator on incremental builds and
apply() after that generator. All writes are limited to generated files.
"""
from pathlib import Path
from hashlib import sha256

SITES = {
    36: ('static __forceinline void FastDispatch(',
         '3801c0a519398f517442cfd876ab14c08e4f5a136e7bc02914dc522733e06b82'),
    244: ('DEFINE_REX_FUNC(ProcessAndAppendElement_82229208) {',
          '3c5a1d8ca1521dc7e5579560ac508158d70e82606f34e83ba5431fb6b791125d'),
    245: ('DEFINE_REX_FUNC(DispatchValueType_822285D8) {',
          'dad0c1e6871687fcac8fc9e727c2d64473ff6f53ffa7690fd7add205844a8013'),
    233: ('DEFINE_REX_FUNC(ProcessAndComputeElementOffset_82229260) {',
          '31e5b3e0bd8c89bd8e43589b32bdbde643e4b7c0ac666b0b62331bcde47bf691'),
}
INCLUDE = '#include "core/hotfunc/lua/ArraySlot.h"\n'
OLD = 'ProcessAndComputeElementOffset_82229260(ctx, base);'
NEW = 'fable2::lua::M1ArraySlot(ctx, base);'
CUT = '\nloc_82229284:\n'
TEMP = '\tPPCRegister temp{};\n'
CONTINUE = CUT + """\tfable2::lua::M1IntegerHash(ctx, base);
}

void fable2::lua::M1IntegerHash(PPCContext& __restrict ctx, uint8_t* base) {
\tPPCXERRegister xer{};
\tPPCCRRegister cr6{};
""" + TEMP


def body(text, unit):
    anchor, signature = SITES[unit]
    if text.count(anchor) != 1:
        raise ValueError(f'Unexpected function count in {unit}')
    start = text.index(anchor)
    end = text.index('\n}', start) + 2
    source = text[start:end]
    if sha256(source.encode()).hexdigest() != signature:
        raise ValueError(f'Review Lua array dispatch in TU {unit}')
    return source


def transform(text, unit, enable=True):
    header = f'#include "fable_2_funcs.{unit}.h"\n'
    if not enable and INCLUDE not in text and 'fable2::lua::M1' not in text:
        return text  # Allows clean codegen before the existing N8 transformation.
    changed = INCLUDE in text
    if text.count(header) != 1 or text.count(INCLUDE) != int(changed):
        raise ValueError(f'Unexpected headers in TU {unit}')
    normalized = text.replace(header+INCLUDE, header)
    if changed:
        if unit == 233:
            normalized = normalized.replace(CONTINUE, CUT)
            start = normalized.index(SITES[unit][0])
            at = normalized.index('\tPPCCRRegister cr6{};\n', start) + len('\tPPCCRRegister cr6{};\n')
            normalized = normalized[:at] + TEMP + normalized[at:]
        else:
            normalized = normalized.replace(NEW,OLD)
    if INCLUDE in normalized or 'fable2::lua::M1' in normalized:
        raise ValueError(f'Partial Lua array patch in TU {unit}')
    source = body(normalized, unit)
    if unit == 233:
        if source.count(TEMP) != 1 or source.count(CUT) != 1:
            raise ValueError('Numeric hash continuation changed')
        # Only the range comparison precedes the cut. The slow path
        # overwrites the local CR before its first conditional branch.
        modified = source.replace(TEMP,'').replace(CUT,CONTINUE)
    else:
        if source.count(OLD) != 1:
            raise ValueError(f'Unexpected array call count in TU {unit}')
        modified = source.replace(OLD,NEW)
    result = normalized.replace(source,modified).replace(header,header+INCLUDE)
    if changed and result != text:
        raise ValueError(f'Inconsistent patch in TU {unit}')
    return result if enable else normalized


def update(generated_dir, enable):
    pending = []
    for unit in SITES:
        path = Path(generated_dir)/f'fable_2_recomp.{unit}.cpp'
        if not enable and not path.exists():
            continue
        data = path.read_bytes()
        text = data.decode('utf-8').replace('\r\n','\n')
        updated = transform(text,unit,enable)
        if updated != text:
            if b'\r\n' in data:
                updated = updated.replace('\n','\r\n')
            pending.append((path,updated.encode()))
    for path,data in pending:
        path.write_bytes(data)
    return len(pending)


def restore(generated_dir):
    return update(generated_dir,False)


def apply(generated_dir):
    return update(generated_dir,True)
