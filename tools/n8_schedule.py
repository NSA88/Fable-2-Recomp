"""Translate reviewed AI policy and visibility regions as one generation step.

The tests run against local generated code. Do not distribute that code.
"""
from pathlib import Path
from hashlib import sha256

INCLUDE = '#include "core/hotfunc/entity/EntitySchedule.h"\n'
SOURCE = {
    3: ("82213C88", "cd345b4edafb1bb5f8a6c3b5925727cd1c91b3dc18af1b8b616792f803f6145a"),
    146: ("822142E0", "2e717eeb9f047c3c3a4af757102250b46ce7e64f8c9c64bb7eb75cf687aec9f2"),
    214: ("82214420", "ea1759164bbca59c0d604e12207cf2299a0c9eebffb11fe98a689cb358b30ec6"),
}
AFTER = {3: '1b94e54ed2f3b9b9bc93f9dc10480e0db3e54be8cbda326d3c36b7d1820db91f', 146: 'e23b2d76aa7216e073aac3b93b35f4b9edb9f6f4ad25a27283451877c7e8a0c2', 214: '8e45fa4dd6f4532b3ee45ff6fc8c5156f5ed44268d494fd08e4a09dc602385f9'}


def function(text, address):
    anchor = f"DEFINE_REX_FUNC(sub_{address}) {{\n"
    if text.count(anchor) != 1:
        raise ValueError(f"Unknown entity function {address}")
    start = text.index(anchor)
    return text[start:text.index("\n}", start) + 2]


def region(body, first, last, replacement):
    if body.count(first) != 1 or body.count(last) != 1:
        raise ValueError(f"Unexpected region {first!r}")
    a = body.index(first)
    b = body.index(last, a)
    return body[:a] + replacement + body[b:]


def translate(part, body):
    if part == 3:
        body = region(body, "loc_82213D20:", "loc_82213D64:", """\t{
\t\tconst auto result = fable2::schedule::Policy(
\t\t\tctx.r9.u64, ctx.r11.u32, ctx.r3.u32,
\t\t\t[&](uint32_t a) { return REX_LOAD_U32(a); });
\t\tctx.r9.u64 = result.cursor;
\t\tctx.r7.u64 = result.last;
\t\tctx.r8.u64 = result.half * 20u;\n\t\tctx.r10.u64 = result.half;\n\t\tctx.r11.u64 = 0;
\t\tREX_STORE_U32(ctx.r1.u32 + 84, ctx.r9.u32);
\t}
""")
        return region(body, "\t// lwz r7,12(r31)\n", "loc_82213EC8:", """\tfable2::schedule::Evaluate(ctx,
\t\t[&](uint32_t a) { return REX_LOAD_U32(a); },
\t\t[&](uint32_t a, uint32_t v) { REX_STORE_U32(a, v); });
\tctx.r1.s64 += 128;
\t__restgprlr_29(ctx, base);
\treturn;
""")
    if part == 146:
        return region(body, "\t// lwz r10,24(r11)\n", "loc_82214370:", """\t{
\t\tconst uint32_t hi = REX_LOAD_U32(ctx.r11.u32 + 24);
\t\tconst uint32_t lo = REX_LOAD_U32(ctx.r11.u32 + 20);
\t\tif (!fable2::schedule::Refresh(ctx, hi, lo)) goto loc_8221440C;
\t}
""")
    if part == 214:
        return region(body, "\t// cmpwi cr6,r11,30\n", "loc_8221450C:", """\tfable2::schedule::FinishVisibility(ctx, true,
\t\t[&](uint32_t a) { return REX_LOAD_U8(a); });
\tgoto loc_8221450C;
loc_822144E8:
\tfable2::schedule::FinishVisibility(ctx, false,
\t\t[&](uint32_t a) { return REX_LOAD_U8(a); });
""")
    raise ValueError(part)


def digest(text):
    return sha256(text.encode("utf-8")).hexdigest()


def apply(generated_dir):
    pending = []
    for part, (addr, expected) in SOURCE.items():
        path = Path(generated_dir) / f"fable_2_recomp.{part}.cpp"
        raw = path.read_bytes()
        eol = b"\r\n" if b"\r\n" in raw else b"\n"
        text = raw.decode("utf-8").replace("\r\n", "\n")
        if "\r" in text or text.encode().replace(b"\n", eol) != raw:
            raise ValueError("Inconsistent line endings")
        original = function(text, addr)
        if INCLUDE in text:
            if text.count(INCLUDE) != 1 or INCLUDE + original not in text or digest(original) != AFTER[part]:
                raise ValueError(f"Partial native region at {addr}")
            continue
        if digest(original) != expected:
            raise ValueError(f"Unreviewed source at {addr}")
        result = translate(part, original)
        if digest(result) != AFTER[part]:
            raise ValueError(f"Unreviewed translation at {addr}")
        pending.append((path, text.replace(original, INCLUDE + result, 1).encode().replace(b"\n", eol)))
    for path, data in pending:
        path.write_bytes(data)
    return len(pending)
