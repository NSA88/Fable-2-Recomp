"""Specialize four pose-stream loops after checking the complete caller and leaf."""
from hashlib import sha256
from pathlib import Path

CALLER = (188, "sub_822DD080", "113d06806c9a41cb7d2571c0cfbb223aa74621113dce130437ac2f5808c4922f")
LEAF = (125, "Pose_BlendBone_8222E5D0", "00e4cd9c105f2de8a212ebf8642017d2db8929118b476cedeec4e154d66b5367")
INCLUDE = '#include "core/hotfunc/render/M1Pose.h"\n'
LOOPS = (
    ("DefaultPose", "822DD558", "822DD58C"),
    ("RepeatedPose", "822DDC50", "822DDC80"),
    ("Blend", "822DD960", "822DD97C"),
    ("Normalize", "822DD9B8", "822DD9D8"),
)


def section(text, record):
    _, name, _ = record
    head = f"DEFINE_REX_FUNC({name}) {{\n"
    if text.count(head) != 1:
        raise ValueError(f"Unknown pose function {name}")
    start = text.index(head)
    end = text.index("\n}", start) + 2
    return start, end, text[start:end]


def call(name):
    return f"\tfable2::pose::controller::{name}(ctx, base);\n"


def transform(text, record):
    """Normalized text in, normalized text out. Refuse partial edits."""
    unit, name, digest = record
    start, end, body = section(text, record)
    patched = INCLUDE in text
    if patched and (record != CALLER or text.count(INCLUDE) != 1 or
                    not text[:start].endswith(INCLUDE)):
        raise ValueError(f"Partial pose include in {unit}")
    old = body
    for role, first, last in LOOPS:
        line = call(role)
        before = f"loc_{first}:\n"
        if text.count(line) != int(patched) or old.count(line+before) != int(patched):
            raise ValueError(f"Partial pose patch in {unit}")
        old = old.replace(line + before, before)
    if sha256(old.encode()).hexdigest() != digest:
        raise ValueError(f"Review pose ABI at {name}")
    if record == LEAF or patched:
        return text
    for role, first, last in LOOPS:
        anchor = f"loc_{first}:\n"
        if body.count(anchor) != 1 or body.count(f"goto loc_{first};") != 1:
            raise ValueError(f"Unexpected pose loop shape {role}")
        body = body.replace(anchor, call(role) + anchor)
    return text[:start] + INCLUDE + body + text[end:]


def apply(generated_dir):
    """Only unit 188 changes. Unit 125 can also carry independent M1 patches."""
    for record in (LEAF, CALLER):
        path = Path(generated_dir) / f"fable_2_recomp.{record[0]}.cpp"
        raw = path.read_bytes()
        eol = b"\r\n" if b"\r\n" in raw else b"\n"
        old = raw.decode("utf-8").replace("\r\n", "\n")
        if "\r" in old or old.encode().replace(b"\n", eol) != raw:
            raise ValueError("Inconsistent line endings")
        new = transform(old, record)
        if old != new:
            if record != CALLER or transform(new, record) != new:
                raise ValueError("Unexpected pose transformation")
            path.write_bytes(new.encode().replace(b"\n", eol))
            return 1
    return 0
