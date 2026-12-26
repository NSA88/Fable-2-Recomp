"""Inline the two reviewed, leaf frame helpers in the LOD distance query.

Keep the generated memory operations in order, even on a cache hit. In
particular, the stack stores must precede the signed stamp comparison.
"""
from hashlib import sha256
from pathlib import Path

_TARGET = (287, "sub_82290090", "bfd4245e896f90d29da2281ba7d8498dc3e8a5861453cbe43896d237061b2c91")
_HELPERS = (
    (269, "__savegprlr_28", "bf595c3341de42ed9f9b20f329e9ff45d253824259ec135da433bf6536bd98e5"),
    (208, "__restgprlr_28", "1f70b035751fe8cfae42b738c6a24a229f0fc19b4e2eb5daac71dc9b424e252a"),
)
_AFTER = "adf3bc5ddfe990b9f50cf83f03e08fb9771d40ffaf306a6d2d8e73cc47b488d6"
_INCLUDE = '#include "core/hotfunc/render/LodFrame.h"\n'


def _path(folder, part):
    return Path(folder) / f"fable_2_recomp.{part}.cpp"


def _body(text, name):
    head = f"DEFINE_REX_FUNC({name}) {{\n"
    if text.count(head) != 1:
        raise ValueError(f"LOD: expected one definition of {name}")
    start = text.index(head)
    return text[start:text.index("\n}", start) + 2]


def _verify(body, expected, name):
    if sha256(body.encode()).hexdigest() != expected:
        raise ValueError(f"LOD: unreviewed body for {name}")


def _inline(folder, body):
    for part, name, digest in _HELPERS:
        source = _path(folder, part).read_text(encoding="utf-8")
        helper = _body(source, name)
        _verify(helper, digest, name)
        # Keep the caller's prologue and return. Both helpers have a single
        # exit and no local variables. Tracing takes the original call.
        lines = helper.splitlines()
        if lines[1].strip() != "REX_FUNC_PROLOGUE();" or lines[-2].strip() != "return;":
            raise ValueError(f"LOD: unexpected frame helper {name}")
        operations = "".join("\t" + line + "\n" for line in lines[2:-2])
        call = f"\t{name}(ctx, base);\n"
        if body.count(call) != 1:
            raise ValueError(f"LOD: ambiguous call to {name}")
        body = body.replace(call, "\tif (fable2::lod::InlineFrame()) {\n" + operations
                            + "\t} else {\n\t" + call + "\t}\n")
    return body


def apply(generated_dir):
    part, name, before = _TARGET
    path = _path(generated_dir, part)
    raw = path.read_bytes()
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if "\r" in text or (b"\r\n" in raw and b"\n" in raw.replace(b"\r\n", b"")):
        raise ValueError("LOD: inconsistent line endings")
    body = _body(text, name)
    if "LodFrame.h" in text:
        if text.count("LodFrame.h") != 1 or _INCLUDE + body not in text:
            raise ValueError("LOD: partial patch")
        _verify(body, _AFTER, name)
        for index, helper, digest in _HELPERS:
            source = _path(generated_dir, index).read_text(encoding="utf-8")
            _verify(_body(source, helper), digest, helper)
        return 0
    _verify(body, before, name)
    patched = _inline(generated_dir, body)
    _verify(patched, _AFTER, name)
    result = text.replace(body, _INCLUDE + patched, 1)
    if b"\r\n" in raw:
        result = result.replace("\n", "\r\n")
    path.write_bytes(result.encode("utf-8"))
    return 1
