"""M4 build checks that do not require a disc, compiler or running game."""
import json
from pathlib import Path
import sys
import tomllib

import pytest

TOOLS = Path(__file__).resolve().parents[2] / "tools"
sys.path.insert(0, str(TOOLS))
try:
    import m4_build
    import m4_link
    import m4_profile
finally:
    sys.path.pop(0)


def test_guest_layout_and_coverage():
    layout = json.loads((TOOLS / "m4-layout.json").read_text())
    hashes = json.loads((TOOLS / "m4-units.json").read_text())
    assert len(layout["assignments"]) == 60753
    assert set(layout["assignments"].values()) == set(range(295))
    assert set(hashes) == {f"fable_2_recomp.{i}.cpp" for i in range(295)} | {
        "fable_2_register.cpp", "fable_2_init.cpp", "registers.cpp"
    }
    assert len(m4_build.native.helpers) == 36


def test_reject_modified_guest(tmp_path):
    with pytest.raises(ValueError, match="controls input"):
        m4_build.controls("unexpected input")
    with pytest.raises(ValueError, match="file layout"):
        m4_build.verify_sources(tmp_path, {})
    with pytest.raises(ValueError, match="dispatcher"):
        m4_build.instrument("821C36E0", "different dispatcher")


def test_reject_incomplete_registration(tmp_path):
    registration = tmp_path / "register.cpp"
    registration.write_text("registrar->SetFunction(0x82170000, sub_82170000);")
    with pytest.raises(ValueError, match="registrations"):
        m4_link.verify(registration, tmp_path / "missing.map")


def test_build_only_stages_profile(tmp_path, monkeypatch):
    monkeypatch.setattr(sys, "argv", ["m4_profile", str(tmp_path)])
    monkeypatch.setattr(m4_profile.subprocess, "call", lambda *a, **k: pytest.fail("game started"))
    assert m4_profile.main() == 0
    profile = tmp_path / "m4-profile"
    assert (profile / "saves").is_dir()
    cfg = profile / "fable2_config.toml"
    settings = tomllib.loads(cfg.read_text(encoding="utf-8"))
    assert settings["perf"]["native_refcount"]
    assert settings["perf"]["native_overlapping_copy"]
    assert settings["perf"]["menu_layout_cache"]
    assert settings["perf"]["idle_yield_sleep_us"] == 500
    assert settings["patches"]["disable_msaa"]
    assert tomllib.loads((profile / "fable_2.toml").read_text())["gpu_plugin"] == "xenos-vulkan"
    cfg.write_text("# user setting")
    assert m4_profile.main() == 0
    assert cfg.read_text() == "# user setting"
