"""Stage the recorded Windows M4 settings separately from normal launcher data."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FLAGS = {
    "FABLE2_AUDIO_STATS": "1",
    "FABLE2_CONSOLE": "1",
    "FABLE2_CPRINT_HOOK": "1",
    "FABLE2_FPS_METER": "1",
    "FABLE2_PRIMARY_SLOT_REMAP": "0",
    "FABLE2_STREAM_CACHE": "1",
    "FABLE2_STREAM_STATS": "0",
    "FABLE_N1_NO_PACING": "1",
    "FABLE_N1_PROFILE": "0",
    "FABLE_N3_MENU": "0",
    "FABLE_N4_CURVES": "1",
    "FABLE_N5_FX": "1",
    "FABLE_N5_MENU": "0",
    "FABLE_N5_PARTICLES": "1",
    "FABLE_N5_PATH": "0",
    "FABLE_N5_STREAM": "1",
    "FABLE_N6_CACHE": "1",
    "FABLE_N6_COPY": "1",
    "FABLE_N6_COPY_STATS": "0",
    "FABLE_N6_DRAW": "1",
    "FABLE_N6_F6": "1",
    "FABLE_N6_MENU": "1",
    "FABLE_N6_MENU_STATS": "0",
    "FABLE_N7_GC": "1",
    "FABLE_N7_LOOKUP": "1",
    "FABLE_N7_MENU": "1",
    "FABLE_N7_NPC": "1",
    "FABLE_N7_PADS": "1",
    "FABLE_N7_WORLD_GC": "1",
    "FABLE_N8_NAME_HASH": "1",
    "FABLE_N8_NPC_STATS": "1",
    "FABLE_N8_STREAM": "1",
    "FABLE_N8_SUBMIT": "1",
    "FABLE_N8_VULKAN": "1"
}
ARGS = [
    "--gpu_plugin=xenos-vulkan",
    "--gpu_sync_at_frame_start=false",
    "--fable_ring_progress=true",
    "--log_guest_fps=true",
    "--log_perf_gpu_passes=true",
    "--frame_recorder=2",
    "--audio_maxqframes=16",
    "--audio_worker_high_priority=true",
    "--xma_kick_wakes_worker=false",
    "--audio_volume_mask_yield=false",
    "--resolution_scale=1",
    "--frame_limit=60",
    "--host_frame_limit=60"
]
LAUNCHER = '''# Fable II Recomp Launcher configuration

resolution = ""
window_width = 1280
window_height = 720
resolution_scale = 1
anisotropic_override = -1
swap_post_effect = "none"
vsync = false
fullscreen = true
fullscreen_exclusive = true
frame_limit = 60
guest_vblank_pacing = false
host_frame_limit = 60
gpu_plugin = "xenos-vulkan"
log.levels.sys = "error"
audio_stereo_boost_percent = 160
'''
OVERRIDES = {
    "input": {
        "device_assignment": '"P1:gamepad1,P2:gamepad2"',
        "player1_device": '"gamepad1"', "player2_device": '"gamepad2"',
        "enable_coop": "true",
    },
    "patches": {"skip_intro_videos": "true", "disable_motion_blur": "true", "disable_msaa": "true"},
    "perf": {
        "menu_layout_cache": "true", "native_overlapping_copy": "true",
        "native_refcount": "true", "idle_yield_sleep_us": "500",
    },
    "photo_mode": {"toggle_key": '"P"'},
}


def game_config():
    text = (ROOT / "config/fable2_config.toml").read_text(encoding="utf-8-sig")
    for section, values in OVERRIDES.items():
        marker = f"[{section}]\n"
        if text.count(marker) != 1:
            raise ValueError(f"Expected one {section} table")
        prefix, block = text.split(marker)
        block, separator, tail = block.partition("\n[")
        for key, value in values.items():
            block, count = re.subn(rf"^{key}\s*=.*$", f"{key} = {value}", block, flags=re.M)
            if count != 1:
                raise ValueError(f"Expected one {section}.{key}")
        text = prefix + marker + block + separator + tail
    # These four later settings were absent in the recorded profile.
    # Let the game apply the same defaults as in that run.
    return re.sub(r"^(?:invert_camera|invert_aim|session_log|session_keep) = .*\n", "", text, flags=re.M)


def stage(profile):
    for subdir in ("saves", "cache", "perf", "logs"):
        (profile / subdir).mkdir(parents=True, exist_ok=True)
    for name, value in (("fable2_config.toml", game_config()), ("fable_2.toml", LAUNCHER)):
        path = profile / name
        if not path.exists():
            with path.open("x", encoding="utf-8", newline="\n") as out:
                out.write(value)
        elif path.read_text(encoding="utf-8-sig") != value:
            print(f"M4 kept customized {path}. Settings may differ from the reference.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=Path)
    parser.add_argument("--play", action="store_true", help="Run the experimental NPC and graphics profile")
    options = parser.parse_args()
    build = options.build_dir.resolve()
    profile = build / "m4-profile"
    stage(profile)
    if not options.play:
        return 0
    exe = build / "fable_2.exe"
    for path in (exe, ROOT / "default.xex", ROOT / "data/dir.manifest"):
        if not path.is_file():
            raise SystemExit(f"Missing {path}")
    env = os.environ.copy()
    env.update(FLAGS)
    env.pop("FABLE2_NATIVE_STATS", None)
    env.update(RECOMPLAUNCHER_DATA=str(profile), FABLE_N7_PAD_FILE=str(profile / "players.txt"),
               __GL_SHADER_DISK_CACHE_PATH=str(profile / "cache"),
               N8_BENCH_CSV=str(profile / "perf/benchmark.csv"))
    return subprocess.call([str(exe), f"--game_data_root={ROOT}", *ARGS], cwd=profile, env=env)


if __name__ == "__main__":
    sys.exit(main())
