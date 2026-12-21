"""Exercise the three N7 generators with tiny, synthetic translation units.

No generated directory is needed. Replace only the reviewed digests for a test,
leaving definition extraction, validation and the actual rewrites in place.
"""
from hashlib import sha256
from importlib import import_module
from pathlib import Path
import subprocess
import sys
from unittest.mock import patch

import pytest

TOOLS = Path(__file__).resolve().parents[2] / "tools"
BEFORE = b"// unrelated line\r\n"
AFTER = b"\nvoid unrelated() {}\n"


@pytest.fixture(autouse=True)
def import_tools(monkeypatch):
    monkeypatch.syspath_prepend(str(TOOLS))


def verify_repeat(generator, directory):
    # Rewriting identical bytes would still trigger an unnecessary rebuild.
    with patch.object(Path, "write_bytes", side_effect=AssertionError("unexpected rewrite")):
        assert generator.apply(directory) == 0


def verify_rejection(generator, directory):
    before = {p: p.read_bytes() for p in directory.iterdir()}
    with pytest.raises(ValueError):
        generator.apply(directory)
    assert {p: p.read_bytes() for p in directory.iterdir()} == before


@pytest.fixture(params=["n7_gc", "n7_world_gc"])
def gc(request):
    return import_module(request.param)


def make_gc_inputs(gc, directory, newline=b"\n"):
    """Let the root call a recursive leaf which also calls an external symbol."""
    leaf = gc.SOURCES[-2][1]
    bodies = []
    for number, name in gc.SOURCES:
        statement = "tick();"
        if name == leaf:
            statement = f"if (more()) {leaf}(ctx, base);\n\tother(ctx, base);"
        if name == gc.SOURCES[-1][1]:
            statement = f"{gc.SOURCES[0][1]}(ctx, base);\n\t{leaf}(ctx, base);"
        body = f"DEFINE_REX_FUNC({name}) {{\n\t{statement}\n}}".encode()
        bodies.append(body)
        path = directory / f"fable_2_recomp.{number}.cpp"
        path.write_bytes(BEFORE + body.replace(b"\n", newline) + AFTER)
    return path, sha256(b"\n".join(bodies)).hexdigest()


def describe_gc_inlining():
    @pytest.mark.parametrize("newline", [b"\n", b"\r\n"])
    def test_should_redirect_only_reviewed_edges_and_keep_the_original(gc, tmp_path, newline):
        target, digest = make_gc_inputs(gc, tmp_path, newline)
        originals = {p: p.read_bytes() for p in tmp_path.iterdir()}
        with patch.object(gc, "_DIGESTS", (digest,)):
            assert gc.apply(tmp_path) == 1
            verify_repeat(gc, tmp_path)

        root = gc.SOURCES[-1][1]
        leaf = gc.SOURCES[-2][1]
        namespace = f"fable_{gc.__name__}"
        block, original = target.read_bytes().split(f"DEFINE_REX_FUNC({root})".encode())
        assert block.startswith(BEFORE)
        helpers = block[len(BEFORE):].decode()
        assert f'std::getenv("FABLE_{gc.__name__.upper()}")' in helpers
        assert f"local_{leaf}(ctx, base);" in helpers
        assert f"local_{gc.SOURCES[0][1].lstrip('_')}(ctx, base);" in helpers
        assert f"if (more()) {leaf}(ctx, base);" in helpers
        assert "DECLARE_REX_FUNC(other);" in helpers
        assert "\tother(ctx, base);" in helpers
        assert "\n" not in helpers.replace(newline.decode(), "")
        guard = f"\tif ({namespace}::enabled()) return {namespace}::local_{root}(ctx, base);"
        assert original.startswith(b" {" + newline + guard.encode() + newline)
        assert original.replace(guard.encode() + newline, b"") == originals[target].split(
            f"DEFINE_REX_FUNC({root})".encode())[1]
        assert all(p.read_bytes() == data for p, data in originals.items() if p != target)

    def test_should_not_accept_unknown_bodies(gc, tmp_path):
        make_gc_inputs(gc, tmp_path)
        verify_rejection(gc, tmp_path)

    @pytest.mark.parametrize("damage", ["missing", "duplicate", "changed"])
    def test_should_validate_callees_before_writing(gc, tmp_path, damage):
        _, digest = make_gc_inputs(gc, tmp_path)
        callee = tmp_path / f"fable_2_recomp.{gc.SOURCES[0][0]}.cpp"
        data = callee.read_bytes()
        callee.write_bytes({"missing": b"", "duplicate": data * 2,
                            "changed": data.replace(b"tick()", b"tock()")}[damage])
        with patch.object(gc, "_DIGESTS", (digest,)):
            verify_rejection(gc, tmp_path)

    @pytest.mark.parametrize("damage", ["guard", "helper", "original"])
    def test_should_reject_edits_after_installation(gc, tmp_path, damage):
        target, digest = make_gc_inputs(gc, tmp_path)
        with patch.object(gc, "_DIGESTS", (digest,)):
            gc.apply(tmp_path)
            data = target.read_bytes()
            if damage == "guard":
                data = data.replace(gc._GUARD.encode(), b"")
            elif damage == "helper":
                data = data.replace(b"tick()", b"tock()", 1)
            else:
                data = data.replace(gc._GUARD.encode(), gc._GUARD.encode() + b"\ttock();\n")
            target.write_bytes(data)
            verify_rejection(gc, tmp_path)


@pytest.fixture
def lookup(tmp_path, monkeypatch):
    generator = import_module("n7_lookup")
    body = (generator._HEAD + b"\tprepare();\n" + generator._ANCHOR
            + b"\twalk();\nloc_822285A8:\n\tsearch();\n}")
    patched = body.replace(generator._ANCHOR, generator._GUARD + generator._ANCHOR)
    monkeypatch.setattr(generator, "_HASHES", {sha256(body).hexdigest(): sha256(patched).hexdigest()})
    return generator, tmp_path / generator._FILE, body, patched


def describe_lookup():
    @pytest.mark.parametrize("newline", [b"\n", b"\r\n"])
    def test_should_only_insert_a_guard_before_the_walk(lookup, newline):
        generator, target, body, patched = lookup
        # The same anchor outside the function must be left alone.
        prefix = BEFORE + generator._ANCHOR
        target.write_bytes(prefix + body.replace(b"\n", newline) + AFTER)
        assert generator.apply(target.parent) == 1
        assert target.read_bytes() == prefix + patched.replace(b"\n", newline) + AFTER
        assert b'std::getenv("FABLE_N7_LOOKUP")' in patched
        assert b"if (n7_lookup) goto loc_822285A8;" in patched
        verify_repeat(generator, target.parent)

    @pytest.mark.parametrize("damage", ["changed", "duplicate", "partial", "mixed", "wrong_hash"])
    def test_should_reject_invalid_input_or_output(lookup, damage):
        generator, target, body, patched = lookup
        if damage == "changed":
            body = body.replace(b"search()", b"changed()")
        elif damage == "duplicate":
            body *= 2
        elif damage == "partial":
            body = patched.replace(b"goto", b"broken")
        elif damage == "mixed":
            body = body.replace(b"\n", b"\r\n", 1)
        elif damage == "wrong_hash":
            generator._HASHES[sha256(body).hexdigest()] = "0" * 64
        target.write_bytes(body)
        verify_rejection(generator, target.parent)


@pytest.fixture
def driver(monkeypatch, tmp_path):
    module = import_module("apply_recomp_patches")
    monkeypatch.setattr(module, "GENERATED_DIR", str(tmp_path))
    monkeypatch.setattr(module, "PATCHES", [])
    monkeypatch.delenv("FABLE2_RECOMP_PATCHES", raising=False)
    return module


def describe_patch_driver():
    def test_should_leave_an_unrelated_profile_untouched(driver, tmp_path):
        shared = tmp_path / "fable_2_recomp.95.cpp"
        shared.write_bytes(BEFORE)
        assert driver.main() == 0
        assert shared.read_bytes() == BEFORE

    @pytest.mark.parametrize("partition", [125, 177, 274])
    def test_should_fail_on_an_incomplete_target_unless_disabled(driver, tmp_path, monkeypatch, partition):
        target = tmp_path / f"fable_2_recomp.{partition}.cpp"
        target.write_bytes(BEFORE)
        assert driver.main() == 1
        assert target.read_bytes() == BEFORE
        monkeypatch.setenv("FABLE2_RECOMP_PATCHES", "0")
        assert driver.main() == 0
        assert target.read_bytes() == BEFORE

    def test_should_install_all_three_together_once(driver, lookup, tmp_path, monkeypatch):
        _, target, body, patched = lookup
        target.write_bytes(body)
        for name in ("n7_gc", "n7_world_gc"):
            generator = import_module(name)
            _, digest = make_gc_inputs(generator, tmp_path)
            monkeypatch.setattr(generator, "_DIGESTS", (digest,))
        assert driver.main() == 0
        assert target.read_bytes() == patched
        for partition, switch in ((177, b"FABLE_N7_GC"), (125, b"FABLE_N7_WORLD_GC")):
            assert switch in (tmp_path / f"fable_2_recomp.{partition}.cpp").read_bytes()
        with patch.object(Path, "write_bytes", side_effect=AssertionError("unexpected rewrite")):
            assert driver.main() == 0


def describe_full_build():
    def test_should_require_native_guards_in_a_command_line_build(driver, tmp_path):
        target = tmp_path / "fable_2_recomp.95.cpp"
        target.write_bytes(BEFORE)
        result = subprocess.run(
            [sys.executable, "-B", driver.__file__, str(tmp_path)],
            capture_output=True, timeout=30,
        )
        assert result.returncode == 1
        assert b"Missing animation helper" in result.stderr
        assert target.read_bytes() == BEFORE

    def test_should_run_all_stages_around_the_lua_patches(driver, tmp_path, monkeypatch):
        (tmp_path / "fable_2_pch.h").write_bytes(BEFORE)
        (tmp_path / "fable_2_recomp.95.cpp").write_bytes(BEFORE)
        calls = []

        def observe(name):
            def record(*args):
                calls.append(name)
                return 0
            return record

        steps = ["apply_n1", "apply_n3_time", "apply_n4_spans", "apply_n4_curve"]
        for name in ["verify_blend_helpers", "apply_native_loop", *steps]:
            monkeypatch.setattr(driver, name, observe(name))
        modules = ["n5_menu", "n5_path", "n5_particle", "n6_menu",
                   "n7_gc", "n7_world_gc", "n7_lookup", "n7_occlusion"]
        for name in modules:
            monkeypatch.setattr(import_module(name), "apply", observe(name))
        assert driver.main() == 0
        assert calls == (["verify_blend_helpers"] + ["apply_native_loop"] * len(driver.NATIVE_LOOPS)
                         + steps + modules)
