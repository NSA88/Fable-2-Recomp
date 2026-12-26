"""Install the M1 candidate-list traversal without replacing guest callbacks."""
from hashlib import sha256
from pathlib import Path
import re


_INCLUDE = '#include "core/hotfunc/streaming/Residency.h"\n'
_HEADER = '#include "fable_2_funcs.33.h"\n'
_DIGEST = "95a8a2e3fcf1abd11fc9a356df6b0bcff50a5ba5d3105554d02d86405dc0d27c"
_SITE = "loc_821EE474:\n"
_INSERT = ("\tif (fable2::streaming::NativeResidencyEnabled()) {\n"
           "\t\tif (fable2::streaming::RotateCandidates(ctx, base, xer, cr6)) goto loc_821EE518;\n"
           "\t\tgoto loc_821EE668;\n"
           "\t}\n")


def _body(text):
    matches = list(re.finditer(r"^DEFINE_REX_FUNC\(\w*821EE438\) \{", text, re.M))
    if len(matches) != 1:
        raise ValueError("Expected one candidate-list traversal at 821EE438")
    first = matches[0].end()
    return text[first:text.index("\n}", first)].strip()


def _prepare(raw):
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if text.count(_HEADER) != 1 or text.count(_SITE) != 1:
        raise ValueError("Unexpected candidate-list partition")
    body = _body(text)
    original = body.replace(_SITE + _INSERT, _SITE)
    if sha256(original.encode()).hexdigest() != _DIGEST:
        raise ValueError("Unreviewed candidate-list traversal at 821EE438")
    if original != body and text.count(_INCLUDE) == 1 and _HEADER + _INCLUDE in text:
        return raw
    if original != body or _INCLUDE in text or "fable2::streaming::RotateCandidates" in text:
        raise ValueError("Partial M1 candidate-list patch")
    text = text.replace(_HEADER, _HEADER + _INCLUDE).replace(_SITE, _SITE + _INSERT)
    if b"\r\n" in raw:
        if b"\n" in raw.replace(b"\r\n", b""):
            raise ValueError("Mixed line endings in candidate-list partition")
        text = text.replace("\n", "\r\n")
    return text.encode("utf-8")


def apply(generated_dir):
    """Validate the generated function first. Return the number of updated files."""
    path = Path(generated_dir) / "fable_2_recomp.33.cpp"
    raw = path.read_bytes()
    changed = _prepare(raw)
    if changed == raw:
        return 0
    if _prepare(changed) != changed:
        raise ValueError("Non-idempotent M1 candidate-list patch")
    path.write_bytes(changed)
    return 1
