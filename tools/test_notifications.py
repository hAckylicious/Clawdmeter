#!/usr/bin/env python3
"""Native network/alert/poll/audio tests with fakes; never uses a device/account."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    args = parser.parse_args()
    build = args.build_dir.resolve()
    if build == ROOT or ROOT in build.parents:
        parser.error("Use a scratch directory outside the repository")
    build.mkdir(parents=True, exist_ok=True)
    compiler = shlex.split(args.cxx)
    flags = ["-std=c++17", "-UNDEBUG", "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined"]
    json_include = ROOT / "firmware/.pio/libdeps/waveshare_amoled_216_c6/ArduinoJson/src"
    if not json_include.is_dir():
        parser.error("Build the C6 firmware first to populate ArduinoJson headers")
    cases = [
        ("net", ["firmware/tests/net.cpp", "firmware/src/net.cpp"],
         ["-Ifirmware/tests/net_stubs"], [[]]),
        ("draw-buffers", ["firmware/tests/draw_buffers.cpp"], [], [[]]),
        ("notifications", ["firmware/tests/notifications.cpp", "firmware/src/notifications.cpp", "firmware/src/oauth_error.cpp"],
         ["-Ifirmware/tests/settings_stubs", "-I" + str(json_include)],
         [[]] + [[s] for s in ("boot-enabled", "boot-muted", "boot-night", "boot-unsynced",
                               "boot-unknown-day", "boot-unavailable", "boot-busy", "boot-memory")]),
        ("audio-backend", ["firmware/tests/audio_backend.cpp", "firmware/src/chime.cpp"],
         ["-Ifirmware/tests/audio_stubs"], [[s] for s in (
             "normal", "amp", "all-notices", "all-notices-amp", "boot-cancel", "boot-expire", "runtime-mute", "i2s-fail", "create-fail", "codec-fail", "volume-fail", "mute-fail")]),
        ("claude-poll", ["firmware/tests/claude_poll.cpp", "firmware/src/claude_poll.cpp"],
         ["-Ifirmware/tests/poll_stubs"], [[]]),
    ]
    for opt in ("-O0", "-O2"):
        for name, sources, includes, scenarios in cases:
            binary = build / f"{name}-{opt[1:]}"
            subprocess.run(compiler + flags + [opt] + includes + sources + ["-o", str(binary)], cwd=ROOT, check=True)
            for scenario in scenarios:
                subprocess.run([str(binary)] + scenario, check=True)


if __name__ == "__main__":
    main()
