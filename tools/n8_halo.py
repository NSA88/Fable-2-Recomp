"""Apply a draw-only halo adjustment to the verified N8 disc function."""
from hashlib import sha256
from pathlib import Path

UNIT = "fable_2_recomp.50.cpp"
ENTRY = "DEFINE_REX_FUNC(sub_82273D90) {"
DIGEST = "62497798fec894cacf5dbc4dae24b204d8dc179b2f44a71258df26946e1e05c8"
HEADER = '#include "core/hotfunc/render/LocalFireHalo.h"\n'
ANCHOR = ("loc_82273FC0:\n\t// lwz r11,4(r24)\n"
          "\tctx.r11.u64 = REX_LOAD_U32(ctx.r24.u32 + 4);\n")
# Here r11 is the render view whose matrix at +336 faces the quad.
# f31 holds HaloSize and the stack slot holds HaloBrightnessScale.
ADJUST = """\t{
\t\tconst auto halo = fable2::lighting::LocalFireHalo(
\t\t\tctx.r28.u32, ctx.r11.u32, [&](uint32_t address) -> uint32_t {
\t\t\t\treturn REX_LOAD_U32(address);
\t\t\t});
\t\tif (halo.size != 1.0f) {
\t\t\tctx.f31.f64 = double(float(ctx.f31.f64) * halo.size);
\t\t\tconst uint32_t slot = ctx.r1.u32 + 96;
\t\t\tconst float brightness = std::bit_cast<float>(uint32_t(REX_LOAD_U32(slot)));
\t\t\tREX_STORE_U32(slot, std::bit_cast<uint32_t>(brightness * halo.brightness));
\t\t}
\t}
"""


def transform(text):
    if text.count(ENTRY) != 1:
        raise ValueError("Review local light halo entry 82273D90")
    start = text.index(ENTRY)
    end = text.index("\n}", start) + 2
    body = text[start:end]
    original = body.replace(ADJUST, "")
    if original.count(ANCHOR) != 1 or sha256(original.encode()).hexdigest() != DIGEST:
        raise ValueError("Review halo view, size and emission inputs at 82273FC0")
    adjusted = original.replace(ANCHOR, ANCHOR + ADJUST)
    if body == adjusted and text[:start].endswith(HEADER) and text.count(HEADER) == 1:
        return text
    if body != original or HEADER in text or "LocalFireHalo(" in text:
        raise ValueError("Partial local halo adjustment")
    return text[:start] + HEADER + adjusted + text[end:]


def apply(generated_dir):
    path = Path(generated_dir) / UNIT
    raw = path.read_bytes()
    source = raw.decode("utf-8").replace("\r\n", "\n")
    result = transform(source)
    if source == result:
        return 0
    if b"\r\n" in raw:
        result = result.replace("\n", "\r\n")
    path.write_bytes(result.encode("utf-8"))
    return 1
