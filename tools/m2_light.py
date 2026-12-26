"""Reduce rendered light variation on the N8 disc build, preserving RNG state."""
from hashlib import sha256
from pathlib import Path

UNIT = "fable_2_recomp.252.cpp"
ENTRY = "DEFINE_REX_FUNC(ProcessAndProcessAndProcess1028_821F0918) {"
DIGEST = "09d2d392484e3d65ace19948cea56269780b7f861474c55b3ecc504d29dadb38"
HEADER = '#include "core/hotfunc/render/LightModulation.h"\n'


def transform(text):
    if text.count(ENTRY) != 1:
        raise ValueError("Review light update entry")
    start = text.index(ENTRY)
    end = text.index("\n}", start) + 2
    body = text[start:end]
    original = body
    # Use one sample for both outputs. The original seed and +444 store
    # precede this register copy. The reach gate and distance fade follow it.
    anchor = "\t// fmadds f11,f13,f27,f0\n"
    call = ("\tctx.f13.f64 = fable2::lighting::RealtimeSample(ctx.r31.u32, ctx.f12.f64, "
            "ctx.f28.f64, ctx.f27.f64, ctx.f29.f64);\n")
    original = original.replace(call, "")
    edits = [(anchor, call)]
    for reg, offset in ((13, 452), (8, 448)):
        anchor = f"\t// stfs f{reg},{offset}(r31)\n"
        call = f"\tctx.f{reg}.f64 = fable2::lighting::HalfModulation(ctx.f{reg}.f64);\n"
        original = original.replace(call, "")
        edits.append((anchor, call))
    if sha256(original.encode()).hexdigest() != DIGEST:
        raise ValueError("Review light state, reach gate and distance fade at 821F0918")
    expected = original
    for anchor, call in edits:
        if expected.count(anchor) != 1:
            raise ValueError("Unexpected light output store")
        expected = expected.replace(anchor, call + anchor)
    if text[:start].endswith(HEADER) and text.count(HEADER) == 1:
        if body == expected:
            return text
        if body == expected.replace(edits[0][1], ""):
            return text[:start] + expected + text[end:]
    if body != original or HEADER in text or "HalfModulation(" in text or "RealtimeSample(" in text:
        raise ValueError("Partial light adjustment")
    return text[:start] + HEADER + expected + text[end:]


def apply(generated_dir):
    path = Path(generated_dir) / UNIT
    raw = path.read_bytes()
    original = raw.decode("utf-8").replace("\r\n", "\n")
    result = transform(original)
    if result == original:
        return 0
    if b"\r\n" in raw:
        result = result.replace("\n", "\r\n")
    path.write_bytes(result.encode("utf-8"))
    return 1
