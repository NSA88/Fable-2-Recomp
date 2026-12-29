"""Build the reviewed M4 translation units without changing codegen's inputs."""
from hashlib import sha256
from pathlib import Path
import json
import re
import sys

import m2_scene as scene
import m3_commands as commands
import n8_native as native

outer = {"821C36E0": "f44daaeb97e02def", "822E0508": "7add3ed26157211f"}


def instrument(pc, body):
    """Time coarse dispatches and count packet operations without per-packet timers."""
    if pc in outer:
        if sha256(body.encode()).hexdigest()[:16] != outer[pc]:
            raise ValueError(f"Unknown dispatcher at {pc}")

        def wrap(match):
            lr, call = match.groups()
            if call.startswith("__"):
                return match[0]
            site = int(lr, 16) - 4
            if call.startswith("REX_CALL_"):
                target = "ctr.u32"
            else:
                target = "0x" + call.split("(")[0][-8:]
                if int(target, 16) <= 0:
                    raise ValueError(target)
            return (f"ctx.lr = 0x{lr};\n\t{{ const auto target = {target}; rm3::Stage stage; "
                    f"{call} stage.end(0x{pc}, 0x{site:08X}, target); }}")

        pattern = r"ctx.lr = 0x([0-9A-F]+);\n\t(\w+\((?:ctx, base|ctr.u32)\);)"
        result, count = re.subn(pattern, wrap, body)
        if count != body.count("ctx.lr = 0x"):
            raise ValueError(f"Unmatched dispatch site at {pc}")
        return result

    result = commands.transform(pc, body)
    if pc in commands.writers:
        match = ">(ctx, base)) return;"
        if result.count(match) != 1:
            raise ValueError(f"Unmatched command writer at {pc}")
        return result.replace(match, ">(ctx, base)) { ++rm3::counts." + commands.writers[pc]
                              + "; return; }\n\t++rm3::counts.fallback;")
    key = {"821B7020": "textures", "8221F478": "scopes", "8221E680": "transitions"}[pc]
    return result.replace("REX_FUNC_PROLOGUE();", f"REX_FUNC_PROLOGUE();\n\t++rm3::counts.{key};")


def emit(path, text):
    data = text.encode("utf-8")
    if not path.exists() or path.read_bytes() != data:
        tmp = path.with_suffix(path.suffix + ".tmp")
        tmp.write_bytes(data)
        tmp.replace(path)


def controls(code):
    """Keep the upstream row hooks on the older guest symbol layout."""
    if sha256(code.encode()).hexdigest() != "88564ebead250568de5317c630cfaa39814626303002ba3045a7810c6c62dd70":
        raise ValueError("Review controls input before inserting the M4 hooks")
    start = code.index("loc_828D9928:")
    end = code.index("ctx.lr = 0x828D9940;", start)
    body = code[start:end]
    declarations = '#include "core/fable2_func_trace.h"\n'
    for line, kind, reg in [
        ("ctx.r11.u64 = REX_LOAD_U32(ctx.r31.u32 + 40);", "limit", "r11"),
        ("ctx.r4.s64 = ctx.r11.s64 + 1;", "row", "r4"),
    ]:
        hook = f"fable2_hook_options_controls_down_{kind}"
        declarations += f"void {hook}(PPCRegister&, PPCRegister&);\n"
        if body.count(line) != 1:
            raise ValueError(hook)
        body = body.replace(line, f"{line}\n\t{hook}(ctx.{reg}, ctx.r31);")
    return (code[:start] + body + code[end:]).replace("\n", "\n" + declarations, 1)


def verify_sources(source, outputs):
    """Hash normalized text so that CRLF checkouts match LF builds."""
    expected = json.loads(Path(__file__).with_name("m4-units.json").read_text("ascii"))
    actual = {p.name for p in source.glob("fable_2_recomp.*.cpp")}
    actual.update(("fable_2_init.cpp", "fable_2_register.cpp", "registers.cpp"))
    if set(expected) != actual or not outputs.keys() <= actual:
        raise ValueError("Unexpected M4 file layout. Regenerate from a clean generated/default directory.")
    for name, digest in expected.items():
        text = outputs[name] if name in outputs else (source / name).read_text(encoding="utf-8")
        if sha256(text.encode()).hexdigest() != digest:
            raise ValueError(f"{name} differs from tested M4. Check SDK, manifest and clean codegen inputs.")
    print(f"[M4] Verified all {len(expected)} guest translation units against the tested build")


def build(source, dest):
    layout = json.loads((Path(__file__).with_name("m4-layout.json")).read_text("ascii"))
    units = layout["assignments"]
    cache = {}
    changed = {}

    def read(index):
        if index not in cache:
            path = source / f"fable_2_recomp.{index}.cpp"
            cache[index] = path.read_text(encoding="utf-8")
        return cache[index]

    # Validate callees too. A changed helper invalidates the inline replacement.
    for index, name, digest in native.plane_targets:
        native.plane_body(read(index), name, digest)
    for pc in [*scene.expected, *commands.expected, *outer]:
        index = units[pc]
        code = read(index)
        match, = re.finditer(r"^DEFINE_REX_FUNC\(\w+_" + pc + r"\)", code, re.M)
        start = match.end()
        body = code[start:].split("DEFINE_REX_FUNC", 1)[0]
        if pc in scene.expected:
            scene.verify(pc, body)
            if pc not in scene.targets:
                continue
            result = scene.transform(pc, body, True)
            headers = '#include "Scene.h"\n#include "probe.h"\n'
        else:
            result = instrument(pc, body)
            headers = '#include "CommandWriter.h"\n#include "StateScope.h"\n#include "producer.h"\n'
        if index in changed or result == body:
            raise ValueError(f"Unexpected M4 layout or missing transformation at {pc}")
        code = code[:start] + result + code[start + len(body):]
        if pc not in scene.expected:
            code = code.replace('#include "core/hotfunc/render/Packets.h"', '#include "Packets.h"')
        changed[index] = code.replace("\n", "\n" + headers, 1)

    # These hashes deliberately depend on the exact output from the previous passes.
    for index in native.units:
        changed[index], _ = native.transform(index, changed.get(index, read(index)))
    for index in native.scene_units:
        changed[index] = native.scene_transform(index, changed.get(index, read(index)))

    changed[286] = controls(read(286))
    outputs = {f"fable_2_recomp.{i}.cpp": text for i, text in changed.items()}
    outputs["registers.cpp"] = '#include "fable_2_pch.h"\n' + native.declarations(True)
    verify_sources(source, outputs)
    dest.mkdir(parents=True, exist_ok=True)
    for name, text in outputs.items():
        emit(dest / name, text)
    print(f"[M4] {len(changed)} reviewed units and {len(native.helpers)} register helpers")


if __name__ == "__main__":
    build(Path(sys.argv[1]), Path(sys.argv[2]))
