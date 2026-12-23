"""Install the optional disc particle prefixes, keeping the emitted loops intact."""
from hashlib import sha256
from pathlib import Path

_FILE = "fable_2_recomp.69.cpp"
_SIG = "DEFINE_REX_FUNC(sub_832288F8) {\n"
_HASH = "25975a899d21c08422547e38c75573018518fbc3ba171818083507710aea20de"
_INCLUDE = '#include "core/hotfunc/render/N5Particle.h"\n'
_EDITS = (
    ("loc_832289E0:\n",
     "\tif (fable2::fx::n5_particle::FillPrefix(ctx, base, ea, xer, cr6)) goto loc_83228A3C;\n"),
    ("loc_83228A20:\n", "\tfable2::fx::n5_particle::CopyPrefix(ctx, base);\n"),
)


def apply(generated_dir):
    """Return one for a new patch and zero for a validated prior application."""
    path = Path(generated_dir) / _FILE
    raw = path.read_bytes()
    nl = "\r\n" if b"\r\n" in raw else "\n"
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if text.count(_SIG) != 1:
        raise RuntimeError(f"N5 particles: missing or duplicate entry in {_FILE}")
    start = text.index(_SIG)
    stop = text.index("\n}", start) + 2
    body = text[start:stop]
    clean = body
    for _, call in _EDITS:
        clean = clean.replace(call, "")
    if sha256(clean.encode("utf-8")).hexdigest() != _HASH:
        raise RuntimeError(f"N5 particles: review changed sub_832288F8 in {_FILE}")
    patched = clean
    for label, call in _EDITS:
        if patched.count(label) != 1:
            raise RuntimeError(f"N5 particles: expected one {label}")
        patched = patched.replace(label, call + label)
    if _INCLUDE in text or "n5_particle::" in text:
        if (body != patched or not text[:start].endswith(_INCLUDE)
                or text.count(_INCLUDE) != 1 or text.count("n5_particle::") != len(_EDITS)):
            raise RuntimeError(f"N5 particles: incomplete or conflicting patch in {_FILE}")
        return 0
    result = text[:start] + _INCLUDE + patched + text[stop:]
    path.write_bytes(result.replace("\n", nl).encode("utf-8"))
    print("[recomp-patches] added optional N5 particle prefixes to", _FILE)
    return 1
