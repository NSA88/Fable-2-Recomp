"""Install the reviewed N8 Lua, packet-copy and pose-packing fast paths.

Four generated Lua/animation functions get a native fast path. The helpers are
derived from their generated PPC bodies at build time and checked against
reviewed hashes, so a codegen change fails here instead of silently mixing
copies. Unsupported packet shapes, address views and special values keep the
original generated loops. Runtime opt-outs exist for A/B runs:
FABLE_N8_NO_LUA, FABLE_N8_NO_PACKET and FABLE_N8_NO_POSE.
"""
from hashlib import sha256
from pathlib import Path


# Generated helper bodies copied into the patched translation units.
_HELPERS = {
    "__savegprlr_21": (236, "e11d2a4ed2601e5b577f5be65e2a65afa2580062638aba28e4c04110dcad1099"),
    "__restgprlr_21": (12, "35052948166754e757d8964692d17fb1dc15bda970af4e8ab6aeffb3b867b5f2"),
    "__savegprlr_26": (240, "1f9656c3ad6fab2373e3116189d2f2a3576df2f385dbe9d4746962e3284d15c4"),
    "__restgprlr_26": (107, "85580e35b8d880dd126b03acd39589cd76ba84ae1f56a2808c03dc65e4d803d9"),
    "__savegprlr_23": (161, "17b968f6c0c25b0fa6ece696f12887a19666da0ffd8a02fe1c94e0a69368aea6"),
    "__restgprlr_23": (287, "6268064c59db713832fa8f5454aa9c0583835ff06d0ca552de19bc57114f8411"),
}
_DISPATCH = (245, "DispatchValueType_822285D8",
             "dad0c1e6871687fcac8fc9e727c2d64473ff6f53ffa7690fd7add205844a8013")

_TARGETS = {
    "ProcessAndProcessAndProcess532_8221DF98": (
        170, "a0582c8689c400d97f28766b66ff1740c988b27ba657ce9488bb4d7c11794b98",
        "b889cb04cf62fe9c69670b38d86d255bf4941cabb3385c1f5e9759f6b5312789"),
    "ProcessAndProcessAndProcess558_8221D2E0": (
        222, "531df4a1acdea1d9e089ffbaebd973f0eb2e8aa674c1691b8a03dbc832579bd8",
        "066026c098a472ee9d9d454a68a527b956d37152f82108b41823cff90ebd0e16"),
    "ProcessAndDispatchTypedValue_822286D0": (
        36, "01b79167d0cc501da292dd007d820336c71e849c4d9e59ea2d534e99d67047d7",
        "c291a15471cf2f7eae1ea907e396e7ad85e1c01bcf30a8921732251a4f8e4c19"),
    "sub_82207A90": (
        11, "06b13a691ab02a4dafa69be0251e8dbdc74550f3ae11912fe39674ffcddcf414",
        "ff6af2d1051b99a78cff10c7107ffac210ecc5109bd87934e09f3d098cc5c8bc"),
}

_BEGIN = "// N8-CROWD-BEGIN\n"
_END = "// N8-CROWD-END\n"
_NAMESPACE = "fable_n8_crowd"


def _head(name):
    return f"DEFINE_REX_FUNC({name}) {{\n"


def _extract(text, name):
    head = _head(name)
    if text.count(head) != 1:
        raise ValueError(f"N8 crowd: expected one definition of {name}")
    start = text.index(head)
    return text[start:text.index("\n}", start) + 2]


def _read_lines(generated_dir, part):
    path = Path(generated_dir) / f"fable_2_recomp.{part}.cpp"
    return path.read_text(encoding="utf-8").replace("\r\n", "\n")


def _inline_helper(generated_dir, name):
    part, expected = _HELPERS[name]
    source = _read_lines(generated_dir, part)
    body = _extract(source, name)
    if sha256(body.encode("utf-8")).hexdigest() != expected:
        raise ValueError(f"N8 crowd: generated helper changed: {name}")
    local = "n8c_" + name.lstrip("_")
    head = _head(name)
    return (f"static __forceinline void {local}"
            "(PPCContext& __restrict ctx, uint8_t* base) {\n"
            + body[len(head):] + "\n")


def _fast_lookup():
    return f"""static __forceinline void FastLookup(PPCContext& __restrict ctx, uint8_t* base) {{
  static const bool disabled = [] {{
    const char* value = std::getenv("FABLE_N8_NO_LUA");
    return value && value[0] == '1' && value[1] == '\\0';
  }}();
  if (disabled) {{
    HashLookupByKey_82228570(ctx, base);
    return;
  }}
  const auto previous_cr = ctx.cr6;
  fable2::lua::FindString(ctx, [base](uint32_t address) {{ return REX_LOAD_U32(address); }});
  ctx.cr6 = previous_cr;
}}
"""


def _fast_dispatch(generated_dir):
    import m1_lua_array
    part, name, expected = _DISPATCH
    # Verify the original helper even when its caller already has an array fast path.
    raw = m1_lua_array.transform(_read_lines(generated_dir, part), part, False)
    body = _extract(raw, name)
    if sha256(body.encode("utf-8")).hexdigest() != expected:
        raise ValueError("N8 crowd: generated DispatchValueType body changed")
    head = _head(name)
    body = body.replace("HashLookupByKey_82228570(ctx, base);", "FastLookup(ctx, base);")
    if body.count("FastLookup(ctx, base);") != 1:
        raise ValueError("N8 crowd: dispatch lookup call changed")
    return ("static __forceinline void FastDispatch"
            "(PPCContext& __restrict ctx, uint8_t* base) {\n"
            + body[len(head):] + "\n")


def _packets_enabled():
    return """static inline bool PacketsEnabled() {
  static const bool enabled = [] {
    const char* value = std::getenv("FABLE_N8_NO_PACKET");
    return !(value && value[0] == '1' && value[1] == '\\0');
  }();
  return enabled;
}
"""


def _helper_block(generated_dir, target):
    if target == "ProcessAndProcessAndProcess532_8221DF98":
        include = '#include "core/hotfunc/render/Packets.h"\n'
        body = (_inline_helper(generated_dir, "__savegprlr_21")
                + _inline_helper(generated_dir, "__restgprlr_21")
                + _packets_enabled())
    elif target == "ProcessAndProcessAndProcess558_8221D2E0":
        include = '#include "core/hotfunc/render/Packets.h"\n'
        body = (_inline_helper(generated_dir, "__savegprlr_26")
                + _inline_helper(generated_dir, "__restgprlr_26")
                + _packets_enabled())
    elif target == "ProcessAndDispatchTypedValue_822286D0":
        include = (
            '#include "core/hotfunc/lua/string_lookup.h"\n'
            "DECLARE_REX_FUNC(ProcessAndComputeElementOffset_82229260);\n"
            "DECLARE_REX_FUNC(SwitchDispatch_82A2F3E8);\n"
            "DECLARE_REX_FUNC(SwitchDispatch_82BC8260);\n"
        )
        body = (_inline_helper(generated_dir, "__savegprlr_23")
                + _inline_helper(generated_dir, "__restgprlr_23")
                + _fast_lookup() + _fast_dispatch(generated_dir))
    elif target == "sub_82207A90":
        include = '#include "core/hotfunc/render/PosePack.h"\n'
        body = """static inline bool PoseEnabled() {
  static const bool enabled = [] {
    const char* value = std::getenv("FABLE_N8_NO_POSE");
    return !(value && value[0] == '1' && value[1] == '\\0');
  }();
  return enabled;
}
"""
    else:
        raise ValueError(target)
    return (_BEGIN + include + f"namespace {_NAMESPACE} {{\n" + body
            + f"}}  // namespace {_NAMESPACE}\n" + _END)


def _once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"N8 crowd: missing or ambiguous anchor {old!r}")
    return text.replace(old, new)


def _patch_constants(body):
    body = _once(body, "\t__savegprlr_21(ctx, base);\n",
                 f"\t{_NAMESPACE}::n8c_savegprlr_21(ctx, base);\n")
    body = _once(body, "\t__restgprlr_21(ctx, base);\n",
                 f"\t{_NAMESPACE}::n8c_restgprlr_21(ctx, base);\n")
    fast = (
        "\tif (fable_n8_crowd::PacketsEnabled() && ctx.r28.u64 && ctx.r28.u64 <= 64) {\n"
        "\t\tfable_n8::EmitConstants(ctx, base);\n"
        "\t\tgoto loc_8221E0D8;\n"
        "\t}\n"
    )
    return _once(body, "loc_8221E0A4:\n", fast + "loc_8221E0A4:\n")


def _patch_fetch(body):
    body = _once(body, "\t__savegprlr_26(ctx, base);\n",
                 f"\t{_NAMESPACE}::n8c_savegprlr_26(ctx, base);\n")
    body = _once(body, "\t__restgprlr_26(ctx, base);\n",
                 f"\t{_NAMESPACE}::n8c_restgprlr_26(ctx, base);\n")
    body = _once(body, "\tuint32_t ea{};\n",
                 "\tuint32_t ea{};\n\tconst bool n8_fetch = std::popcount(ctx.r4.u64) >= 2;\n")
    fast = (
        "\tif (n8_fetch && fable_n8_crowd::PacketsEnabled() &&\n"
        "\t    ctx.r26.u64 && ctx.r26.u64 <= 64) {\n"
        "\t\tfable_n8::EmitFetch(ctx, base);\n"
        "\t\tgoto done_fetch;\n"
        "\t}\n"
    )
    body = _once(body, "loc_8221D3E4:\n", fast + "loc_8221D3E4:\n")
    anchor = "\tif (!cr0.eq) goto loc_8221D3E4;\n"
    return _once(body, anchor, anchor + "done_fetch:\n")


def _patch_lua(body):
    body = _once(body, "\t__savegprlr_23(ctx, base);\n",
                 f"\t{_NAMESPACE}::n8c_savegprlr_23(ctx, base);\n")
    if body.count("\t__restgprlr_23(ctx, base);\n") != 3:
        raise ValueError("N8 crowd: restgprlr_23 sites changed")
    body = body.replace("\t__restgprlr_23(ctx, base);\n",
                        f"\t{_NAMESPACE}::n8c_restgprlr_23(ctx, base);\n")
    body = _once(body, "\tDispatchValueType_822285D8(ctx, base);\n",
                 f"\t{_NAMESPACE}::FastDispatch(ctx, base);\n")
    return _once(body, "\tHashLookupByKey_82228570(ctx, base);\n",
                 f"\t{_NAMESPACE}::FastLookup(ctx, base);\n")


def _patch_pose(body):
    body = _once(body, "\tuint32_t ea{};\n",
                 "\tuint32_t ea{};\n\tconst bool n8_pose = fable_n8_crowd::PoseEnabled();\n")
    for dst, src in ((13, 12), (11, 7), (10, 4)):
        marker = f"\t// vpkd3d128 v{dst},v{src},5,2,2\n"
        if body.count(marker) != 1:
            raise ValueError(f"N8 crowd: pose marker changed: v{dst}")
        start = body.index(marker) + len(marker)
        flush = "\tctx.fpscr.enableFlushMode();\n"
        if body.startswith(flush, start):
            start += len(flush)
        first = f"\ttemp.u32 = (ctx.v{src}.u32[3]&0x7FFFFFFF);\n"
        if not body.startswith(first, start):
            raise ValueError(f"N8 crowd: pose block start changed: v{dst}")
        last = (f"\tctx.v{dst}.u16[4] |= "
                f"((ctx.v{src}.u32[0]&0x80000000)>>16);\n")
        end = body.index(last, start) + len(last)
        original = body[start:end]
        fast = (
            "\tif (n8_pose) {\n"
            f"\t\tfable_n8::PackRow(ctx.v{dst}.u8, ctx.v{src}.u8);\n"
            "\t} else {\n"
            + "".join("\t" + line for line in original.splitlines(True))
            + "\t}\n"
        )
        body = body[:start] + fast + body[end:]
    return body


_PATCHERS = {
    "ProcessAndProcessAndProcess532_8221DF98": _patch_constants,
    "ProcessAndProcessAndProcess558_8221D2E0": _patch_fetch,
    "ProcessAndDispatchTypedValue_822286D0": _patch_lua,
    "sub_82207A90": _patch_pose,
}


def apply(generated_dir):
    """Return the number of files written; 0 if everything is already patched."""
    applied = 0
    for target, (part, before, after) in _TARGETS.items():
        if after == "0" * 64:
            raise ValueError(f"N8 crowd: missing review hash for {target}")
        path = Path(generated_dir) / f"fable_2_recomp.{part}.cpp"
        raw = path.read_bytes()
        crlf = b"\r\n" in raw
        text = raw.decode("utf-8").replace("\r\n", "\n")
        if part == 36:
            import m1_lua_array
            text = m1_lua_array.transform(text, part, False)
        head = _head(target)
        block = _helper_block(generated_dir, target)
        if _BEGIN in text or _END in text:
            if text.count(_BEGIN) != 1 or text.count(_END) != 1:
                raise ValueError(f"N8 crowd: partial patch in module {part}")
            block_start = text.index(_BEGIN)
            block_end = text.index(_END, block_start) + len(_END)
            start = text.index(head, block_end)
            body = text[start:text.index("\n}", start) + 2]
            if sha256(body.encode("utf-8")).hexdigest() != after:
                raise ValueError(f"N8 crowd: patched body changed in module {part}")
            if text[block_start:block_end] == block:
                continue
            # Refresh a reviewed helper block when the generator evolved.
            result = text[:block_start] + block + text[block_end:]
            if crlf:
                result = result.replace("\n", "\r\n")
            path.write_bytes(result.encode("utf-8"))
            applied += 1
            continue
        body = _extract(text, target)
        if sha256(body.encode("utf-8")).hexdigest() != before:
            raise ValueError(f"N8 crowd: generated body changed: {target}")
        patched_body = _PATCHERS[target](body)
        digest = sha256(patched_body.encode("utf-8")).hexdigest()
        if digest != after:
            raise ValueError(f"N8 crowd: patched body failed verification: {target}")
        if text.count(body) != 1:
            raise ValueError(f"N8 crowd: ambiguous target body: {target}")
        clean = text.replace(body, patched_body, 1)
        if clean.count(patched_body) != 1 or clean.count(head) != 1:
            raise ValueError(f"N8 crowd: target patch did not apply cleanly: {target}")
        result = clean.replace(head, block + head, 1)
        if crlf:
            result = result.replace("\n", "\r\n")
        path.write_bytes(result.encode("utf-8"))
        applied += 1
    return applied
