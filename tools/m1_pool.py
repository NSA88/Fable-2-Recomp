"""Translate the common pool lock and the two free-list representations."""
from hashlib import sha256
from pathlib import Path
import re

SOURCE = {
    53: ("SpinLock_Acquire_822D7408", "ea2f852f758c0927ce42e35f4894de574789acf23cf12f00c96cd3b19c2a51a2"),
    95: ("FindSizeBucket_83231518", "492b7e03f820288fccc4799b815d8d9ecb8321c08e8b19abd9f14a570adfc6f5"),
    267: ("Pool_FreeByAddress_832304E8", "a7634764e118a955a452e4719bea59dc655a4bb7a6f2849daea78969077e2f20"),
    103: ("Pool_AcquireNode_83230688", "1eab46893493ffbc4e2bbb27bd67cfa2fef8b4f9f8047aa12ecaa870a1e82131"),
    150: ("Pool_FreeNode_83230320", "393bf5e12072eb88863a800a87b9ed9707b8df5ab992d51529ab31217c511fa7"),
}
INCLUDE = '#include "core/hotfunc/memory/Pool.h"\n'
PCH = "3954a5b01e413dad4131c5cb4d55d442fb5ab3a7a67cde2482a67ef9f4779f82"
GUARD = "#if !defined(FABLE2_DISABLE_NATIVE_POOL)\n"
READ = "[&](uint32_t a) { return REX_LOAD_U32(a); }"
WRITE = "[&](uint32_t a, uint32_t v) { REX_STORE_U32(a, v); }"
LOCK = """\tif ((ctx.r3.u32 & 3u) == 0) {
\t\tfable2::pool::Acquire(ctx,
\t\t\t[&](uint32_t a) { return reinterpret_cast<uint32_t*>(REX_RAW_ADDR(a)); },
\t\t\t[&]() { REX_ENTER_GLOBAL_LOCK(); return ppc_global_lock_count_().load(); },
\t\t\t[&]() { REX_LEAVE_GLOBAL_LOCK(); },
\t\t\t[](uint32_t* p, uint32_t from, uint32_t to) {
\t\t\t\treturn __sync_bool_compare_and_swap(p, from, to);
\t\t\t});
\t\treturn;
\t}
"""


def digest(text):
    return sha256(text.encode()).hexdigest()


def regions(part, body):
    """Provide non-overlapping verified slices to the generator and test."""
    if part == 53:
        first = body.index("\tPPCXERRegister")
        yield first, body.index("\n}",first), LOCK
    elif part in (95,267):
        start, end, hit, params = {
            95: ("83231538", "83231560", "83231574", "4, 8>(ctx, ctx.r5, ctx.r3.u32, ctx.r4.u32"),
            267: ("83230500", "83230528", "8323053C", "20, 12>(ctx, ctx.r9, ctx.r4.u32, ctx.r3.u32"),
        }[part]
        yield (body.index("loc_" + start + ":"), body.index("loc_" + end + ":"),
               f"\tif (fable2::pool::Owns<{params}, {READ})) goto loc_{hit};\n")
    else:
        for i, link, page, end, insert in ([(0,9,10,"8323073C",False)] if part == 103 else
                [(0,10,4,"832303D0",False),(1,10,4,"83230454",True)]):
            starts = [m.start() for m in re.finditer(re.escape("\t// lwz r11,16(r31)\n"),body)]
            assert len(starts) == (1 if part == 103 else 2)
            stop = body.index("loc_" + end + ":")
            if insert:
                stop = body.index("\t// cmplwi cr6,r10,0",stop)
            yield (starts[i],stop,
                   f"\tfable2::pool::Available<{str(insert).lower()}>(ctx, ctx.r{link}, "
                   f"ctx.r{page}.u32, {READ}, {WRITE});\n")


def patch(part, original):
    if digest(original) != SOURCE[part][1]:
        raise ValueError(f"Unverified pool function in unit {part}")
    for a,b,native in reversed(list(regions(part,original))):
        fallback = original[a:b]
        if part == 53:
            repl = GUARD + native + "#endif\n" + fallback
        else:
            repl = GUARD + native + "#else\n" + fallback + "#endif\n"
        original = original[:a] + repl + original[b:]
    return original


def apply(generated_dir):
    root = Path(generated_dir)
    text = (root/"fable_2_pch.h").read_text(encoding="utf-8")
    a = text.index("inline std::atomic<i32>& ppc_global_lock_count_()")
    b = text.index("} while (0)",text.index("#define REX_LEAVE_GLOBAL_LOCK",a)) + len("} while (0)")
    if digest(text[a:b]) != PCH:
        raise ValueError("Recheck recursive interrupt lock protocol")
    pending = []
    for part,(name,_) in SOURCE.items():
        path = root/f"fable_2_recomp.{part}.cpp"
        data = path.read_bytes()
        eol = b"\r\n" if b"\r\n" in data else b"\n"
        text = data.decode().replace("\r\n","\n")
        anchor = f"DEFINE_REX_FUNC({name}) {{\n"
        if text.count(anchor) != 1 or text.encode().replace(b"\n",eol) != data:
            raise ValueError(f"Unexpected function or line endings in {part}")
        start = text.index(anchor)
        end = text.index("\n}",start)+2
        body = text[start:end]
        if INCLUDE in text:
            pattern = re.escape(GUARD) + r'.*?#endif\n'
            def undo(match):
                return match[0].partition("#else\n")[2].removesuffix("#endif\n")
            raw = re.sub(pattern,undo,body,flags=re.S)
            if text.count(INCLUDE)!=1 or INCLUDE+patch(part,raw) not in text:
                raise ValueError(f"Partial pool transformation in {part}")
        else:
            edited = text[:start] + INCLUDE + patch(part,body) + text[end:]
            pending.append((path,edited.encode().replace(b"\n",eol)))
    for path,data in pending:
        path.write_bytes(data)
    return len(pending)
