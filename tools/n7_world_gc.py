"""Specialize the world's LuaPlus incremental GC step, independent of GameFace."""
import n7_gc as shared
from n7_gc import _head, _body

# The only shared code is the generated register save/restore sequence.
# The two VMs have different GC offsets, tag layouts and sweep functions.
SOURCES = shared.SOURCES[:6] + (
    (207, "sub_82A2C778"), (168, "sub_82A2C9F8"), (223, "sub_82A2CC30"),
    (49, "sub_82A2D040"), (30, "ProcessTreeRecursive_82A2D590"),
    (44, "sub_82A2DAC0"), (125, "sub_82179350"),
)
_MODULE, _ROOT = SOURCES[-1]
# Reviewed codegen with context registers (1.7.0) and with local CR/CTR/XER.
_DIGESTS = (
    "f8fbe12afe4d83f6252047ac35fe4fe6fde704df2879adfe6cd78db000849ea8",
    "4e0369f9d64c839b34d7c4bcbbf05dba70d31256b8dfc7e17b81ad9ee9c010ee",
)
_BEGIN = "// N7-WORLD-GC-BEGIN\n"
_END = "// N7-WORLD-GC-END\n"
_GUARD = ("\tif (fable_n7_world_gc::enabled()) "
          f"return fable_n7_world_gc::local_{_ROOT}(ctx, base);\n")
_SWITCH = shared._SWITCH.replace("fable_n7_gc", "fable_n7_world_gc").replace(
    "FABLE_N7_GC", "FABLE_N7_WORLD_GC")


def _helpers(bodies):
    return shared._helpers(bodies, begin=_BEGIN, end=_END, switch=_SWITCH,
                           namespace="fable_n7_world_gc")


def _pristine(text):
    if _BEGIN not in text and "fable_n7_world_gc" not in text and _END not in text:
        return text
    if text.count(_BEGIN) != 1 or text.count(_END) != 1 or text.count(_GUARD) != 1:
        raise ValueError("N7 world GC: incomplete or duplicate patch in module 125")
    head = _head(_ROOT)
    start = text.index(_BEGIN)
    end = text.index(_END + head + _GUARD, start)
    return text[:start] + head + text[end + len(_END + head + _GUARD):]


def apply(generated_dir):
    return shared._apply_checked(generated_dir, SOURCES, _DIGESTS, _pristine,
                                 _helpers, _GUARD)
