"""Install the checked M1 prefix-tree walkers in generated texture decoders."""
from hashlib import sha256
from pathlib import Path
import re


_INCLUDE = '#include "core/hotfunc/streaming/PrefixTree.h"\n'
_TARGETS = {
    127: ("82B8C1C8", "1e820a2358b6a19bed0b3efcd0c17a2d866708a108ea563feb2213b1babcefde",
          ("82B8C434", "82B8C5AC", "82B8C6CC", "82B8C830")),
    99: ("82B8D010", "79fed89133632425ae135d0acbefbf418ebafe06e45990c0f0be6f7849fb72f0",
         ("82B8D3F8", "82B8D74C", "82B8D7CC", "82B8D898", "82B8D908")),
}


def _body(text, address):
    matches = list(re.finditer(r"^DEFINE_REX_FUNC\(\w*" + address + r"\) \{", text, re.M))
    if len(matches) != 1:
        raise ValueError(f"Expected one texture decoder at {address}")
    first = matches[0].end()
    return text[first:text.index("\n}", first)].strip()


def _block(body, site):
    label = f"loc_{site}:\n"
    if body.count(label) != 1 or body.count(f"goto loc_{site};") != 1:
        raise ValueError(f"Unexpected control flow at {site}")
    start = body.index(label)
    end = body.index("\nloc_", start)
    if not body[start:end].endswith(f"if (cr6.eq) goto loc_{site};"):
        raise ValueError(f"Unexpected back edge at {site}")
    return body[start:end], body[end + 1:end + 13]


def _prefix(site, successor):
    return (f"\tif (fable2::streaming::NativePrefixEnabled()) {{\n"
            f"\t\tfable2::streaming::DecodePrefix<0x{site}>(ctx, base, xer, cr6);\n"
            f"\t\tgoto {successor};\n"
            f"\t}}\n")


def _prepare(raw, part):
    address, digest, sites = _TARGETS[part]
    text = raw.decode("utf-8").replace("\r\n", "\n")
    header = f'#include "fable_2_funcs.{part}.h"\n'
    if text.count(header) != 1:
        raise ValueError(f"Missing partition header {part}")
    body = _body(text, address)
    original = body
    inserted = []
    for site in sites:
        block, successor = _block(body, site)
        if not re.fullmatch(r"loc_[0-9A-F]{8}", successor):
            raise ValueError(f"Missing successor at {site}")
        prefix = _prefix(site, successor)
        inserted.append(prefix + block in body)
        original = original.replace(prefix + block, block)
    if sha256(original.encode()).hexdigest() != digest:
        raise ValueError(f"Unreviewed texture decoder at {address}")
    if all(inserted) and text.count(_INCLUDE) == 1 and header + _INCLUDE in text:
        return raw
    if any(inserted) or _INCLUDE in text or "fable2::streaming::DecodePrefix<" in text:
        raise ValueError(f"Partial M1 texture decoder patch at {address}")
    changed = body
    for site in sites:
        block, successor = _block(body, site)
        changed = changed.replace(block, _prefix(site, successor) + block)
    result = text.replace(header, header + _INCLUDE).replace(body, changed)
    if b"\r\n" in raw:
        if b"\n" in raw.replace(b"\r\n", b""):
            raise ValueError(f"Mixed line endings in partition {part}")
        result = result.replace("\n", "\r\n")
    return result.encode("utf-8")


def apply(generated_dir):
    """Validate both units before writing. Return the number of updated files."""
    updates = []
    for part in _TARGETS:
        path = Path(generated_dir) / f"fable_2_recomp.{part}.cpp"
        raw = path.read_bytes()
        changed = _prepare(raw, part)
        if changed != raw:
            if _prepare(changed, part) != changed:
                raise ValueError(f"Non-idempotent texture patch in partition {part}")
            updates.append((path, changed))
    for path, data in updates:
        path.write_bytes(data)
    return len(updates)
