# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Run a headless Linux probe of the x86-64 TFX Enhanced v0.1 release."""

import argparse
import ctypes
import mmap
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

from release_image import ReleaseImage, image_metadata, x86_slice


STATE_CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int)


class SnapshotImage(ReleaseImage):
    """Run the core with a rewindable heap and a single-threaded fiber."""

    def resolve(self, library, name):
        if library == "libSystem" and name in {"_malloc", "_calloc", "_realloc", "_free"}:
            return ctypes.cast(getattr(self.helpers, "tfx_probe" + name), ctypes.c_void_p).value
        return super().resolve(library, name)

    def __init__(self, data, binary, objdump, helpers):
        super().__init__(data, binary, objdump, helpers)
        self.arena = mmap.mmap(-1, 128 * 1024 * 1024)
        self.arena_address = ctypes.addressof(ctypes.c_char.from_buffer(self.arena))
        helpers.tfx_probe_arena_init.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
        helpers.tfx_probe_arena_size.argtypes = ()
        helpers.tfx_probe_arena_init.restype = None
        helpers.tfx_probe_arena_size.restype = ctypes.c_size_t
        helpers.tfx_probe_arena_init(self.arena_address, len(self.arena))
        self.writable = [slice(offset, offset + size)
                         for offset, size, _, _, prot in image_metadata(data)[0] if prot & 2]
        for function, prologue in (
            ("new", "55 48 89 e5 41 57 41 56 41 54 53 49 89 d6"),
            ("resume", "55 48 89 e5 41 57 41 56 41 54 53 48 83 ec 50"),
            ("yield", "55 48 89 e5 41 57 41 56 53 50 49 89 fe"),
            ("free", "48 85 ff 74 2c 55 48 89 e5 53 50 48 8d 47 20"),
        ):
            self.redirect("tfx_fiber_" + function, getattr(helpers, "tfx_probe_fiber_" + function),
                          bytes.fromhex(prologue))
        self.snapshot = None

    def checkpoint(self, save):
        try:
            return self.update_checkpoint(save)
        except (MemoryError, OSError, ValueError) as error:
            print(f"Checkpoint failed: {error}", file=sys.stderr)
            return 0

    def update_checkpoint(self, save):
        if save:
            size = self.helpers.tfx_probe_arena_size()
            self.snapshot = self.arena[:size], [self.memory[region] for region in self.writable]
            total = size + sum(len(region) for region in self.snapshot[1])
            print(f"Saved {total / (1024 * 1024):.1f} MiB of heap, stack and writable image data",
                  flush=True)
        else:
            heap, image = self.snapshot
            self.arena[:len(heap)] = heap
            for region, saved in zip(self.writable, image):
                self.memory[region] = saved
        return 1


def build_harness(output):
    root = Path(__file__).resolve().parents[2]
    subprocess.run(
        [
            os.environ.get("CC", "cc"), "-std=c11", "-D_DEFAULT_SOURCE", "-shared", "-fPIC",
            "-Iinclude", "-Imac", "-Isrc", "tools/linux/probe-release.c",
            "src/sdl/release-stack-x86_64.S", "tools/linux/probe-state.c",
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
    parser.add_argument("--rewind", action="store_true", help="test a same-process checkpoint and replay")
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
        image_type = SnapshotImage if args.rewind else ReleaseImage
        release = image_type(data, binary, args.objdump, library)
        checkpoint = STATE_CALLBACK(release.checkpoint) if args.rewind else STATE_CALLBACK()
        run = library.tfx_probe_run
        run.argtypes = (ctypes.c_char_p, ctypes.c_char_p, STATE_CALLBACK, *[ctypes.c_void_p] * 5)
        run.restype = ctypes.c_int
        return run(
            os.fsencode(args.game),
            os.fsencode(args.frame) if args.frame else None,
            checkpoint,
            *(release.address(name) for name in (
                "tfx_create", "tfx_step", "tfx_frame", "tfx_destroy", "tfx_key",
            )),
        )


if __name__ == "__main__":
    raise SystemExit(main())
