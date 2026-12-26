"""Specialize the six checked direct group-filter calls for the Fable II disc revision.

apply() expects a generated tree. It never writes to the original leaf, tables
or game files. Reapplying is a no-op. A mismatched function fails preflight.
"""
from hashlib import sha256
from pathlib import Path

LEAF = (228, "82DB0650", "b0f83d98c00d9fb982ae09adc88408b53b658d6d7b4ec9899317dd4ba0058eea")
CALLERS = (
    (81, "82DB09B0", "778ca278018d1e079df928f87359c787881450fe655b1aa1f3a14ce4f896252f"),
    (125, "82DB09C0", "d9c4ec20cf3ef5b6f3d6436e85cfc63c86c5d87f94e0f905b53bfa58bd0a6cf2"),
    (128, "82DB09D0", "dc5c92b97e94b0d11513a72fd1360835df61bdacc3dd7f4cbbfcc33025440c6f"),
    (143, "821EB2B0", "3ab4cf594d8b0b95f82c851461c75c9dfbd7721188610a0b10cd2c3644b1694b"),
    (183, "82DB06E8", "f754850c274472c231c2c919347c98d5decee47799bef0788a1488e4d708c7e7"),
    (187, "82DB0750", "2cccfdb5843d5dc92a26fcb55e17b01abb8f10688a301c5cdad20ed0fe5bf0dd"),
)
INCLUDE = '#include "core/hotfunc/physics/GroupFilter.h"\n'
OLD = 'sub_82DB0650(ctx, base);'
NEW = 'fable2::collision::GroupFilter(ctx, base);'


def section(text, address):
    anchor = 'DEFINE_REX_FUNC(sub_' + address + ') {'
    if text.count(anchor) != 1:
        raise ValueError(f'Unexpected function count at {address}')
    start = text.index(anchor)
    end = text.index('\n}', start) + 2
    return start, end, text[start:end]


def transform(text, record):
    """Validate one normalized TU, returning the transformed string."""
    unit, address, digest = record
    start, end, body = section(text, address)
    changed = NEW in body
    if (text.count(INCLUDE) != int(changed) or text.count(NEW) != int(changed)
            or (changed and not text[:start].endswith(INCLUDE))):
        raise ValueError(f'Partial collision patch in unit {unit}')
    original = body.replace(NEW, OLD)
    if sha256(original.encode()).hexdigest() != digest:
        raise ValueError(f'Review collision ABI at {address} before applying')
    if record == LEAF:
        return text
    if original.count(OLD) != 1:
        raise ValueError(f'Unexpected collision call count in {address}')
    if changed:
        return text
    return text[:start] + INCLUDE + body.replace(OLD, NEW) + text[end:]


def apply(generated_dir):
    """Return the number of updated translation units after checking every site."""
    directory = Path(generated_dir)
    pending = []
    for record in (LEAF, *CALLERS):
        path = directory / f'fable_2_recomp.{record[0]}.cpp'
        raw = path.read_bytes()
        original = raw.decode('utf-8').replace('\r\n', '\n')
        updated = transform(original, record)
        if original != updated:
            if b'\r\n' in raw:
                updated = updated.replace('\n', '\r\n')
            pending.append((path, updated.encode()))
    for path, data in pending:
        path.write_bytes(data)
    return len(pending)
