"""Skip the translated PPC prefetch walk in the world Lua string lookup.

For a valid stable Lua table, the first pass only follows next pointers while
dcbt has no host instruction. The regular search starts at the same head and
overwrites r11 and cr6 before reading either. Keep that search unchanged.
"""
from hashlib import sha256
from pathlib import Path


_FILE = "fable_2_recomp.274.cpp"
_HEAD = b"DEFINE_REX_FUNC(HashLookupByKey_82228570) {\n"
# Before/after pairs for the 1.7.0 register layout and for local CR/CTR/XER.
_HASHES = {
    "56a0d61998d6645dce7dacef7b62647ea4616657cdd0fdccafd17eafe177baf3":
        "efebe7f3e33d78bed8962293e72dc486e7b86aa3209f0df8b97771e846f14faf",
    "e505448bc2fac76f2a1e19d4ab7a149bad731689588bad8dec752670cea99067":
        "7422ca39df57d4073e8af71e7f991a85d2d311e573eb5928bbd4dbc28182ceeb",
}
_ANCHOR = b"\t// mr r11,r3\n"
_GUARD = br"""	// N7-LOOKUP: the guest dcbt is a comment. Skip only its chain walk.
	static const bool n7_lookup = [] {
		const char* value = std::getenv("FABLE_N7_LOOKUP");
		return value && value[0] == '1' && value[1] == '\0';
	}();
	if (n7_lookup) goto loc_822285A8;
"""


def _body(source):
    if source.count(_HEAD) != 1:
        raise ValueError("N7 lookup: expected one HashLookupByKey_82228570")
    start = source.index(_HEAD)
    end = source.index(b"\n}", start) + 2
    return source[start:end]


def apply(generated_dir):
    """Patch one reviewed body. Return 1 on write, 0 on an exact repeat."""
    target = Path(generated_dir) / _FILE
    raw = target.read_bytes()
    source = raw.replace(b"\r\n", b"\n")
    old = _body(source)
    digest = sha256(old).hexdigest()
    if digest in _HASHES.values() and source.count(_GUARD) == 1:
        return 0
    if digest not in _HASHES or _GUARD in source or old.count(_ANCHOR) != 1:
        raise ValueError("N7 lookup: unexpected source or partial patch")
    new = old.replace(_ANCHOR, _GUARD + _ANCHOR)
    if sha256(new).hexdigest() != _HASHES[digest]:
        raise ValueError("N7 lookup: generated body failed verification")
    # Change only the reviewed body. Reject mixed line endings within it.
    if old not in raw:
        old = old.replace(b"\n", b"\r\n")
        new = new.replace(b"\n", b"\r\n")
    if raw.count(old) != 1:
        raise ValueError("N7 lookup: ambiguous source or mixed newlines")
    result = raw.replace(old, new)
    if sha256(_body(result.replace(b"\r\n", b"\n"))).hexdigest() != _HASHES[digest]:
        raise ValueError("N7 lookup: final source failed verification")
    target.write_bytes(result)
    return 1
