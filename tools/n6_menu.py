"""Checked disc menu optimizations and optional per-presentation timings."""
from hashlib import sha256
from pathlib import Path


_HEADER = '#include "core/hotfunc/render/N6Menu.h"\n'
_JOBS = (
    (247, "ProcessAndProcessAndProcess10_822AC668",
     "8bd3e950ae341fd04edf1659f9dd68b7cc6e5c1d6799488ef019a10c62ebefa7",
     "63f8196df3497487ded34410a594c341345e403731b88b602e9747757477431d"),
    (146, "LinearSearch_82284448",
     "8b9960d576519530d3be950bf9ca0af3697252dff3d76da82a097cd738a7514e",
     "d1ded33b0c33099e5c16014374496507b4224e4e4c7669d28c571da3279de687"),
)


def _replace(body, anchor, value):
    if body.count(anchor) != 1:
        raise RuntimeError(f"N6: missing or non-unique insertion site {anchor!r}")
    return body.replace(anchor, value)


_N6_PRESENTATION = "6e7c66d109eb1553d26e45140a0e8f87c86814dc70f75abc44419cc43035ecd9"


def _add_target(body):
    return _replace(body, '\tctx.lr = 0x822AC83C;\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);', '\tn6.noteTarget(ctr.u32);\n\tctx.lr = 0x822AC83C;\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);')


def _build(part, body):
    if part == 146:
        # Only the two attribute queries in 0x82284508. The count was
        # checked above and both exits set CR6 to equal in the guest.
        label = "loc_82284474:\n"
        return _replace(body, label, """\tif (ctx.r9.u32 > 3u && (ctx.lr == 0x822845A0u || ctx.lr == 0x822845E0u) && fable_n6_menu::Enabled()) {
\t\tif (fable_n6_menu::FindAttribute(ctx, base)) {
\t\t\tcr6.compare<uint32_t>(ctx.r5.u32, ctx.r4.u32, xer);
\t\t\tgoto loc_822844A4;
\t\t}
\t\tcr6.compare<uint32_t>(ctx.r10.u32, ctx.r9.u32, xer);
\t\tgoto loc_8228449C;
\t}
""" + label)

    after = [
        ("\tREX_FUNC_PROLOGUE();", "fable_n6_menu::Presentation<> n6(ctx.lr, ctx.r3.u32);"),
        ("\tctx.lr = 0x822AC6A4;\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);", "n6.mark(fable_n6_menu::Reset);"),
        ("loc_822AC744:", "n6.mark(fable_n6_menu::Lists);"),
        ("\tctx.lr = 0x822AC7A4;\n\tProcessAndIndexedRegion2_823F9A78(ctx, base);", "n6.mark(fable_n6_menu::Events);"),
        ("\tProcessAndProcessAndProcess_82174D38(ctx, base);", "n6.mark(fable_n6_menu::Timeline);"),
        ("loc_822AC7D4:", "n6.mark(fable_n6_menu::Plan);"),
        ("loc_822AC7F8:", "n6.mark(fable_n6_menu::Service);"),
        ("\tctx.lr = 0x822AC81C;\n\tREX_CALL_INDIRECT_FUNC(ctr.u32);", "n6.mark(fable_n6_menu::Lua);"),
        ("loc_822AC83C:", "n6.finish();"),
    ]
    for anchor, code in after:
        body = _replace(body, anchor + "\n", anchor + "\n\t" + code + "\n")

    body = _add_target(body)
    # The empty list has already branched. Keep both original backedges
    # below the flag test, so the fallback does not branch per attribute.
    label = "loc_822AC6BC:\n"
    return _replace(body, label, """\tif (fable_n6_menu::Enabled()) {
\t\tfable_n6_menu::ResetAttributes(ctx, base);
\t\tcr6.compare<uint32_t>(ctx.r9.u32, ctx.r8.u32, xer);
\t\tgoto loc_822AC744;
\t}
""" + label)


def _locate(src, name):
    marker = f"DEFINE_REX_FUNC({name}) " + "{\n"
    if src.count(marker) != 1:
        raise RuntimeError(f"N6: review changed function {name}")
    start = src.index(marker)
    return start, src.index("\n}", start) + 2


def _digest(body):
    return sha256(body.encode("utf-8")).hexdigest()


def apply(generated_dir):
    """Check both complete functions before touching either translation unit."""
    changes = []
    for part, name, original, patched in _JOBS:
        path = Path(generated_dir) / f"fable_2_recomp.{part}.cpp"
        raw = path.read_bytes()
        newline = "\r\n" if b"\r\n" in raw else "\n"
        src = raw.decode("utf-8").replace("\r\n", "\n")
        start, stop = _locate(src, name)
        body = src[start:stop]
        signature = _digest(body)
        if signature == patched and src[:start].endswith(_HEADER) and src.count(_HEADER) == 1:
            continue
        if (part == 247 and signature == _N6_PRESENTATION
                and src[:start].endswith(_HEADER) and src.count(_HEADER) == 1):
            result = _add_target(body)
            if _digest(result) != patched:
                raise RuntimeError("N7: unexpected presentation callback")
            updated = src[:start] + result + src[stop:]
            changes.append((path, updated.replace("\n", newline).encode("utf-8")))
            continue
        if signature != original or _HEADER in src:
            raise RuntimeError(f"N6: review {name} before using a new guest layout ({signature})")
        result = _build(part, body)
        if _digest(result) != patched:
            raise RuntimeError(f"N6: unexpected output for {name}")
        updated = src[:start] + _HEADER + result + src[stop:]
        changes.append((path, updated.replace("\n", newline).encode("utf-8")))
    for path, data in changes:
        path.write_bytes(data)
        print("[recomp-patches] added optional N6 menu fast path to", path.name)
    return len(changes)
