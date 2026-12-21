"""Verify the N7 Windows launch contract with a local argument recorder."""
import os
from pathlib import Path
import shutil
import subprocess

import pytest

ROOT = Path(__file__).resolve().parents[2]
START = ROOT / "n7" / "windows" / "Start-N7.ps1"
PS = shutil.which("powershell.exe")
CSC = Path(os.environ.get("SystemRoot", "")) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
pytestmark = pytest.mark.skipif(
    os.name != "nt" or not PS or not CSC.is_file(),
    reason="Windows PowerShell and .NET Framework compiler required",
)


@pytest.fixture
def installation(tmp_path):
    binary = tmp_path / "test bin"
    content = tmp_path / "game content"
    profile = tmp_path / "test profile"
    binary.mkdir()
    scripts = content / "data/scripts/recomp"
    scripts.mkdir(parents=True)
    for path in [binary / "rexruntime.dll", binary / "rexgpu-xenos-vulkan.dll",
                 content / "default.xex", content / "data/dir.manifest",
                 scripts / "n7_villagers.lua"]:
        path.touch()
    recorder = tmp_path / "Record.cs"
    recorder.write_text("""
using System;
using System.IO;
using System.Threading;
class Record {
    static void Main(string[] args) {
        File.WriteAllLines("args.txt", args);
        using (var output = File.CreateText("options.txt")) {
            foreach (var key in new[] {"RECOMPLAUNCHER_DATA", "FABLE_N7_PADS", "FABLE_N7_NPC",
                    "FABLE_N7_MENU", "FABLE2_STREAM_CACHE", "FABLE_N7_WORLD_GC", "FABLE_N6_F6"})
                output.WriteLine(key + "=" + Environment.GetEnvironmentVariable(key));
        }
        Thread.Sleep(1700);
    }
}
""", encoding="utf-8")
    subprocess.run([str(CSC), "/nologo", "/target:winexe", "/out:" + str(binary / "fable_2.exe"),
                    str(recorder)], cwd=tmp_path, check=True)

    def invoke(*options, ok=True):
        result = subprocess.run(
            [PS, "-NoProfile", "-NonInteractive", "-File", str(START),
             "-Bin", str(binary), "-Content", str(content), "-Profile", str(profile), *options],
            cwd=tmp_path, env=dict(os.environ, FABLE_N7_NPC="1", FABLE_N7_PADS="1"),
            capture_output=True, timeout=30,
        )
        assert (result.returncode == 0) == ok, (result.stdout, result.stderr)
        return result

    return invoke, profile, content


def test_standard_then_coop(installation):
    launch, profile, content = installation
    launch("-CheckOnly")
    assert not profile.exists()
    launch()
    args = (profile / "args.txt").read_text(encoding="utf-8-sig").splitlines()
    assert "--game_data_root=" + str(content) in args
    assert "--frame_limit=60" in args and "--gpu_sync_at_frame_start=false" in args
    options = (profile / "options.txt").read_text(encoding="utf-8-sig").splitlines()
    for key in ["FABLE_N7_MENU", "FABLE2_STREAM_CACHE", "FABLE_N7_WORLD_GC"]:
        assert key + "=1" in options
    assert "RECOMPLAUNCHER_DATA=" + str(profile) in options
    assert "FABLE_N7_NPC=" in options and "FABLE_N7_PADS=" in options
    launch("-Villagers", ok=False)
    launch("-Coop", "-SynchronizedGpu")
    assert "--gpu_sync_at_frame_start=true" in (profile / "args.txt").read_text(encoding="utf-8-sig")
    assert "enable_coop = true" in (profile / "fable2_config.toml").read_text(encoding="utf-8-sig")
    assert "FABLE_N6_F6=1" in (profile / "options.txt").read_text(encoding="utf-8-sig")


def test_launcher_graphics_and_separate_rules(installation):
    launch, profile, _ = installation
    profile.mkdir()
    video = profile / "fable_2.toml"
    video.write_text('gpu_plugin = "xenos-vulkan"\nframe_limit = 30\n', encoding="utf-8")
    (profile / "saves").mkdir()
    launch("-UseProfileGraphics", "-Villagers", ok=False)
    assert not (profile / ".n7-profile").exists()
    (profile / "saves").rmdir()
    launch("-UseProfileGraphics", "-Villagers")
    assert "FABLE_N7_NPC=1" in (profile / "options.txt").read_text(encoding="utf-8-sig")
    assert "--frame_limit" not in (profile / "args.txt").read_text(encoding="utf-8-sig")
    assert "frame_limit = 30" in video.read_text(encoding="utf-8")
    launch("-UseProfileGraphics", ok=False)
