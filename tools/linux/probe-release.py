# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Run a headless Linux probe of the x86-64 TFX Enhanced v0.1 release."""

import argparse
import ctypes
import os
from pathlib import Path
import platform
import subprocess
import tempfile

from release_image import ReleaseImage, x86_slice


def build_harness(output):
    root = Path(__file__).resolve().parents[2]
    subprocess.run(
        [
            os.environ.get("CC", "cc"), "-std=c11", "-D_DEFAULT_SOURCE", "-shared", "-fPIC",
            "-Iinclude", "-Imac", "-Isrc", "tools/linux/probe-release.c",
            "src/sdl/release-stack-x86_64.S",
            *[f"mac/{name}.c" for name in ("files", "pack", "cdaudio", "profile")],
            *[f"src/host/{name}.c" for name in (
                "profile", "dospath", "zip", "deflate", "sha256", "sha1", "cdaudio", "chd", "flac"
            )],
            "-lm", "-o", output,
        ],
        cwd=root, check=True,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release", type=Path, help="TFX-Enhanced-0.1-macos.zip")
    parser.add_argument("game", type=Path, help="installed TFX 2.01 CD folder")
    parser.add_argument("--objdump", default="llvm-objdump", help="path to llvm-objdump")
    parser.add_argument("--frame", type=Path, help="write the last frame as a PPM")
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        parser.error("This probe requires x86-64 Linux.")
    with tempfile.TemporaryDirectory(prefix="tfx-release-probe-") as directory:
        temp = Path(directory)
        data = x86_slice(args.release)
        binary = temp / "tfx-x86"
        binary.write_bytes(data)
        harness = temp / "harness.so"
        build_harness(harness)
        library = ctypes.CDLL(str(harness))
        release = ReleaseImage(data, binary, args.objdump, library)
        run = library.tfx_probe_run
        run.argtypes = (ctypes.c_char_p, ctypes.c_char_p, *[ctypes.c_void_p] * 5)
        run.restype = ctypes.c_int
        return run(
            os.fsencode(args.game),
            os.fsencode(args.frame) if args.frame else None,
            *(release.address(name) for name in (
                "tfx_create", "tfx_step", "tfx_frame", "tfx_destroy", "tfx_key",
            )),
        )


if __name__ == "__main__":
    raise SystemExit(main())
