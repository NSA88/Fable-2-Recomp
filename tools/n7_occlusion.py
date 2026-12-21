"""Install the wait policy in the user's generated visibility-query loop."""
from hashlib import sha256
from pathlib import Path


_ORIGINAL = 'cdca23c7e615abe88714cf955383f59544d043f2b9ea8bcab6a6e2a1b7a2828c'
_START = "DEFINE_REX_FUNC(sub_8220BDD8) {\n"
_RETRY = "\tif (!cr6.eq) goto loc_8220BE14;\n"
_DECL = 'extern "C" void N7WaitForOcclusion();\n'
_COUNTER = "\tuint32_t n7_occlusion_polls = 0;\n"
_DELAY = "\tif (!cr6.eq && ++n7_occlusion_polls >= 256) N7WaitForOcclusion();\n"


def apply(generated_dir):
    path = Path(generated_dir) / "fable_2_recomp.152.cpp"
    raw = path.read_bytes()
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if text.count(_START) != 1:
        raise ValueError("Missing or repeated visibility query")
    start = text.index(_START)
    body = text[start:text.index("\n}", start) + 2]
    clean = body.replace(_COUNTER, "").replace(_DELAY, "")
    if sha256(clean.encode()).hexdigest() != _ORIGINAL or clean.count(_RETRY) != 1:
        raise ValueError("Unexpected visibility query. Check game and SDK versions.")
    result = clean.replace(_START, _START + _COUNTER).replace(_RETRY, _DELAY + _RETRY)
    if "N7WaitForOcclusion" in text or "n7_occlusion_polls" in text:
        if (body != result or not text[:start].endswith(_DECL)
                or text.count("N7WaitForOcclusion") != 2 or text.count("n7_occlusion_polls") != 2):
            raise ValueError("Partial visibility-query patch")
        return 0
    before, after = body.encode(), (_DECL + result).encode()
    if before not in raw:
        before = before.replace(b"\n", b"\r\n")
        after = after.replace(b"\n", b"\r\n")
    if raw.count(before) != 1:
        raise ValueError("Mixed line endings in visibility query")
    path.write_bytes(raw.replace(before, after, 1))
    return 1
