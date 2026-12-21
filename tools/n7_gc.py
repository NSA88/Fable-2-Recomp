"""Opt-in local inlining for one Lua GC step in generated partition 177.

Only rewrite direct calls between reviewed bodies in this translation unit.
Keep all guest instructions, volatile memory operations and stack effects.
Recursive edges and other entry points still use the original symbols.
"""
from hashlib import sha256
from pathlib import Path
import re


# Callees before callers. Any regeneration that changes these functions
# requires a new review, including the absence of overrides on inline edges.
SOURCES = (
    (95, "__savegprlr_25"), (146, "__restgprlr_25"),
    (93, "__savegprlr_27"), (267, "__restgprlr_27"),
    (292, "__savegprlr_29"), (94, "__restgprlr_29"),
    (269, "StateDispatch_82BCA7D8"),
    (139, "StateDispatch2_82BCAA58"),
    (254, "ProcessElementList_82BCAC98"),
    (238, "StateDispatch_82BCB0A8"),
    (148, "ProcessStructure_Recursive_82BCB610"),
    (236, "StateDispatch_82BCBB40"),
    (177, "ProcessLoopDispatch_8227B8B8"),
)
# Reviewed codegen with context registers (1.7.0) and with local CR/CTR/XER.
_DIGESTS = (
    "d62515d8420416dbc15f1a8f6ad7b756377337b1b72adc4419e872cd35927735",
    "b51d9b9608661715c96a9bb914fc0ce8857e62ee5f7bea4c3710bc78abbe9c99",
)
_MODULE, _ROOT = SOURCES[-1]
_BEGIN = "// N7-GC-BEGIN\n"
_END = "// N7-GC-END\n"
_GUARD = (
    "\tif (fable_n7_gc::enabled()) "
    f"return fable_n7_gc::local_{_ROOT}(ctx, base);\n"
)
_CALL = re.compile(r"\b(\w+)\(ctx, base\);")
_SWITCH = """namespace fable_n7_gc {
static inline bool enabled() {
    static const bool value = [] {
        const char* v = std::getenv("FABLE_N7_GC");
        return v && v[0] == '1' && v[1] == '\\0';
    }();
    return value;
}
"""


def _head(name):
    return f"DEFINE_REX_FUNC({name}) {{\n"


def _body(source, name):
    head = _head(name)
    if source.count(head) != 1:
        raise ValueError(f"N7 GC: expected one definition of {name}")
    start = source.index(head)
    return source[start:source.index("\n}", start) + 2]


def _pristine(text):
    if _BEGIN not in text and "fable_n7_gc" not in text and _END not in text:
        return text
    if text.count(_BEGIN) != 1 or text.count(_END) != 1 or text.count(_GUARD) != 1:
        raise ValueError("N7 GC: incomplete or duplicate patch in module 177")
    head = _head(_ROOT)
    start = text.index(_BEGIN)
    end = text.index(_END + head + _GUARD, start)
    return text[:start] + head + text[end + len(_END + head + _GUARD):]


def _helpers(bodies, *, begin=_BEGIN, end=_END, switch=_SWITCH, namespace="fable_n7_gc"):
    local = {}
    external = set()
    functions = []

    def redirect(match):
        name = match[1]
        if name in local:
            return f"{local[name]}(ctx, base);"
        external.add(name)
        return match[0]

    for name, body in bodies.items():
        # A self-call is intentionally not present in local yet.
        content = _CALL.sub(redirect, body[len(_head(name)):])
        local[name] = "local_" + name.lstrip("_")
        functions.append(
            f"static inline __attribute__((always_inline)) void {local[name]}"
            "(PPCContext& __restrict ctx, uint8_t* base) {\n" + content + "\n"
        )
    declarations = "".join(f"DECLARE_REX_FUNC({n});\n" for n in sorted(external))
    return (begin + declarations + switch + "".join(functions)
            + "}  // namespace " + namespace + "\n" + end)


def _apply_checked(generated_dir, sources, expected_digests, pristine, helpers, guard):
    module, root = sources[-1]
    directory = Path(generated_dir)
    target = directory / f"fable_2_recomp.{module}.cpp"
    raw = target.read_bytes()
    text = raw.decode("utf-8").replace("\r\n", "\n")
    clean = pristine(text)
    bodies = {}
    for number, name in sources:
        path = directory / f"fable_2_recomp.{number}.cpp"
        source = clean if number == module else path.read_text(encoding="utf-8")
        bodies[name] = _body(source, name)
    digest = sha256("\n".join(bodies.values()).encode("utf-8")).hexdigest()
    if digest not in expected_digests:
        raise ValueError(f"N7 GC {root}: reviewed bodies changed ({digest})")
    head = _head(root)
    extra = helpers(bodies) + head + guard
    patched = clean.replace(head, extra, 1)
    if patched == text:
        return 0
    if clean != text:
        raise ValueError("N7 GC: existing inline path modified")
    # Insert bytes directly so unrelated lines retain their exact endings.
    if (head.rstrip("\n") + "\r\n").encode() in raw:
        head = head.replace("\n", "\r\n")
        extra = extra.replace("\n", "\r\n")
    target.write_bytes(raw.replace(head.encode(), extra.encode(), 1))
    return 1


def apply(generated_dir):
    """Patch one entry point. Return 1 on write, 0 on an exact repeat."""
    return _apply_checked(generated_dir, SOURCES, _DIGESTS, _pristine, _helpers, _GUARD)
