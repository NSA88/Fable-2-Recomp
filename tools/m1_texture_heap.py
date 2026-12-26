"""Checked M1 sift operations for the texture decoder's index heap."""
from hashlib import sha256
from pathlib import Path
import re


_INCLUDE = '#include "core/hotfunc/streaming/TextureHeap.h"\n'
_TARGETS = {
    86: ("82B8F9F8", "38866032fe71080f26b9ab32c43db8c123531145d0e30ec00c26aec8cef0c7d9",
         "82B8FA68", "82B8FBDC", "Down"),
    91: ("82B8F860", "06ce43ba8fd0ee6f0ea9bdef40ea4b474f757a742da93ac592c45f673eec81e5",
         "82B8F8E4", "82B8F9E0", "Up"),
}


def _body(text, part):
    address = _TARGETS[part][0]
    matches = list(re.finditer(r"^DEFINE_REX_FUNC\(\w*" + address + r"\) \{", text, re.M))
    if len(matches) != 1:
        raise ValueError(f"Expected one heap operation at {address}")
    first = matches[0].end()
    return text[first:text.index("\n}", first)].strip()


def _prepare(raw, part):
    address, digest, site, finish, direction = _TARGETS[part]
    header = f'#include "fable_2_funcs.{part}.h"\n'
    entry = f"loc_{site}:\n"
    end = f"loc_{finish}:\n"
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if text.count(header) != 1:
        raise ValueError(f"Missing partition header {part}")
    body = _body(text, part)
    if body.count(entry) != 1 or body.count(end) != 1:
        raise ValueError(f"Unexpected control flow at {address}")
    # Append and capacity growth have completed before sift-up. Leave any
    # nonpositive count on the original path. For sift-down insert before
    # the loop header, so the fallback's back edges remain unchanged.
    condition = "ctx.r10.s64 > 1 && " if direction == "Up" else ""
    insert = (f"\tif ({condition}fable2::streaming::NativeTextureHeapEnabled()) {{\n"
              f"\t\tfable2::streaming::SiftTexture{direction}(ctx, base, xer, cr6);\n"
              f"\t\tgoto loc_{finish};\n"
              "\t}\n")
    original = body.replace(insert, "")
    if sha256(original.encode()).hexdigest() != digest:
        raise ValueError(f"Unreviewed texture heap operation at {address}")
    at = original.index(entry)
    if direction == "Up":
        guard = f"if (cr6.eq) goto loc_{finish};\n"
        at = original.index(guard, at) + len(guard)
    changed = original[:at] + insert + original[at:]
    if body == changed and text.count(_INCLUDE) == 1 and header + _INCLUDE in text:
        return raw
    if original != body or _INCLUDE in text or "fable2::streaming::SiftTexture" in text:
        raise ValueError(f"Partial M1 heap patch at {address}")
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
                raise ValueError(f"Non-idempotent texture heap patch in partition {part}")
            updates.append((path, changed))
    for path, data in updates:
        path.write_bytes(data)
    return len(updates)
