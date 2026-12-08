#!/usr/bin/env python3
"""Build a headless LVGL settings preview with synthetic preferences only.

Requires a C/C++ compiler and existing PlatformIO LVGL dependencies. No SDL,
board, network, accounts or saved device credentials are used. Output and
object files stay in an explicitly chosen scratch directory, outside the repo.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import shlex
import struct
import subprocess
import zlib

ROOT = Path(__file__).resolve().parents[1]


def png_from_ppm(path):
    with path.open("rb") as f:
        assert f.readline() == b"P6\n"
        width, height = map(int, f.readline().split())
        assert f.readline() == b"255\n"
        pixels = f.read()
    assert len(pixels) == width * height * 3
    raw = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.with_suffix(".png").write_bytes(
        b"\x89PNG\r\n\x1a\n" +
        chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
        chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--cxx", default=os.environ.get("CXX", "c++"))
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    build = args.build_dir.resolve()
    if build == ROOT or ROOT in build.parents:
        parser.error("Use a scratch directory outside the repository")
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    build.mkdir(parents=True, exist_ok=True)
    lvgl = ROOT / "firmware/.pio/libdeps/waveshare_amoled_216_c6/lvgl"
    if not (lvgl / "src").is_dir():
        parser.error("Build the C6 firmware first to populate its LVGL dependency")
    cc, cxx = shlex.split(args.cc), shlex.split(args.cxx)
    flags = ["-O1", "-DLV_CONF_SKIP", "-DLV_COLOR_DEPTH=16", "-DLV_USE_LOG=0", "-I" + str(lvgl)]
    sources = list((lvgl / "src").rglob("*.c"))
    sources += [ROOT / f"firmware/src/font_{name}.c" for name in ("tiempos_34", "styrene_28", "styrene_20", "styrene_16", "styrene_14")]
    # Include header content in the cache key so config/LVGL changes rebuild.
    headers = sorted(lvgl.rglob("*.h"))
    header_hash = hashlib.sha256(b"".join(p.read_bytes() for p in headers)).digest()
    signature = repr((cc, flags)).encode() + header_hash
    def compile_c(source):
        digest = hashlib.sha256(signature + str(source).encode() + source.read_bytes()).hexdigest()
        obj = build / (digest + ".o")
        if not obj.is_file():
            subprocess.run(cc + flags + ["-w", "-c", str(source), "-o", str(obj)], check=True)
        return obj
    print(f"Building/reusing {len(sources)} LVGL/font objects (no device or network)", flush=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        objects = list(pool.map(compile_c, sources))
    program = build / "settings-preview"
    cpp = ["firmware/tests/settings_ui_preview.cpp", "firmware/src/settings_ui.cpp", "firmware/src/settings.cpp", "firmware/src/brightness.cpp", "firmware/src/idle.cpp", "firmware/src/night_clock.cpp", "firmware/src/splash.cpp", "firmware/src/notifications.cpp"]
    command = cxx + flags + ["-UNDEBUG", "-std=c++17", "-Ifirmware/tests/settings_stubs"]
    command += cpp + [str(p) for p in objects] + ["-lm", "-o", str(program)]
    subprocess.run(command, cwd=ROOT, check=True)
    for width, height in ((480, 480), (368, 448)):
        output = build / f"{width}x{height}"
        output.mkdir(exist_ok=True)
        subprocess.run([str(program), str(width), str(height), str(output)], check=True)
        legacy = build / f"{width}x{height}-legacy-buffers"
        legacy.mkdir(exist_ok=True)
        subprocess.run([str(program), str(width), str(height), str(legacy), "legacy-buffers"], check=True)
        for ppm in output.glob("*.ppm"):
            if ppm.read_bytes() != (legacy / ppm.name).read_bytes():
                raise RuntimeError(f"Single-strip rendering differs from legacy buffers: {ppm.name}")
            png_from_ppm(ppm)
        print(f"PASS: {width}x{height} single-strip captures pixel-identical to legacy double-buffer captures")
    print(f"Screenshots: {build}/{{480x480,368x448}}/*.png")


if __name__ == "__main__":
    main()
