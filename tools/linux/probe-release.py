# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Run a headless Linux probe of the x86-64 TFX Enhanced v0.1 release."""

import argparse
import ctypes
import json
import mmap
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

from release_image import ReleaseImage, image_metadata, x86_slice


STATE_CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_size_t)
RESTORE, SAVE, TRACE = range(3)
LIVE, WRITE_CHECKPOINT, READ_CHECKPOINT = range(3)


class SnapshotImage(ReleaseImage):
    """Run the core with a rewindable heap and a single-threaded fiber."""

    def resolve(self, library, name):
        if library == "libSystem" and name in {"_malloc", "_calloc", "_realloc", "_free", "_setjmp", "_longjmp"}:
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

    def checkpoint(self, action, pointer, size):
        try:
            return self.update_checkpoint(action, pointer, size)
        except (MemoryError, OSError, ValueError) as error:
            print(f"Checkpoint failed: {error}", file=sys.stderr)
            return 0

    def update_checkpoint(self, action, pointer, length):
        if action == SAVE:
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


class RestartImage(SnapshotImage):
    """Exchange a trusted checkpoint between two identically mapped workers."""

    def __init__(self, data, binary, objdump, helpers, directory, mode):
        super().__init__(data, binary, objdump, helpers)
        self.directory = directory
        self.mode = mode

    def layout(self, core):
        # A native stack contains pointers into the core, helpers and libc.
        # Check mappings before letting the saved continuation execute.
        with open("/proc/self/maps") as maps:
            executable = []
            for line in maps:
                fields = line.split(maxsplit=5)
                path = fields[5].strip() if len(fields) == 6 else ""
                if "x" in fields[1]:
                    identity = fields[3:5] if path.startswith("/") and path != "/dev/zero (deleted)" else []
                    executable.append([*fields[:3], *identity, path])
        return {
            "core": core,
            "image": self.base,
            "arena": self.arena_address,
            "guard": ctypes.addressof(self.guard),
            "executable": executable,
        }

    def update_checkpoint(self, action, pointer, length):
        capsule = self.directory / "checkpoint"
        trace_file = self.directory / "trace"
        if action == SAVE:
            super().update_checkpoint(action, pointer, length)
            heap, image = self.snapshot
            header = {"layout": self.layout(pointer), "guard": self.guard.value, "heap": len(heap)}
            with capsule.open("xb") as stream:
                stream.write(json.dumps(header).encode() + b"\n")
                stream.write(heap)
                for region in image:
                    stream.write(region)
        elif action == RESTORE:
            with capsule.open("rb") as stream:
                header = json.loads(stream.readline())
                layout = self.layout(pointer)
                changed = [name for name, value in layout.items() if header["layout"][name] != value]
                if changed:
                    raise ValueError(f"Worker address layout changed ({', '.join(changed)}).")
                heap_size = header["heap"]
                if not self.helpers.tfx_probe_arena_size() <= heap_size <= len(self.arena):
                    raise ValueError("Invalid checkpoint heap size.")
                heap = stream.read(heap_size)
                image = [stream.read(region.stop - region.start) for region in self.writable]
                if (len(heap) != heap_size or
                    any(len(saved) != region.stop - region.start
                        for saved, region in zip(image, self.writable)) or stream.read(1)):
                    raise ValueError("Invalid checkpoint length.")
            self.guard.value = header["guard"]
            self.snapshot = heap, image
            super().update_checkpoint(action, pointer, length)
        elif action == TRACE:
            trace = ctypes.string_at(pointer, length)
            if self.mode == WRITE_CHECKPOINT:
                with trace_file.open("xb") as stream:
                    stream.write(trace)
            elif trace_file.read_bytes() != trace:
                raise ValueError("Fresh-process replay differs from the saving process.")
        return 1


def build_harness(output):
    root = Path(__file__).resolve().parents[2]
    subprocess.run(
        [
            os.environ.get("CC", "cc"), "-std=c11", "-D_DEFAULT_SOURCE", "-shared", "-fPIC",
            "-Iinclude", "-Imac", "-Isrc", "tools/linux/probe-release.c",
            "src/sdl/release-stack-x86_64.S", "tools/linux/probe-state.c",
            "tools/linux/probe-jump-x86_64.S",
            *[f"mac/{name}.c" for name in ("files", "pack", "cdaudio", "profile")],
            *[f"src/host/{name}.c" for name in (
                "profile", "dospath", "zip", "deflate", "sha256", "sha1", "cdaudio", "chd", "flac"
            )],
            "-lm", "-o", output,
        ],
        cwd=root, check=True,
    )


def run_worker(args, directory, mode):
    binary = directory / "tfx-x86"
    harness = directory / "harness.so"
    data = binary.read_bytes()
    library = ctypes.CDLL(str(harness))
    if mode != LIVE:
        release = RestartImage(data, binary, args.objdump, library, directory, mode)
    elif args.rewind:
        release = SnapshotImage(data, binary, args.objdump, library)
    else:
        release = ReleaseImage(data, binary, args.objdump, library)
    checkpoint = STATE_CALLBACK(release.checkpoint) if isinstance(release, SnapshotImage) else STATE_CALLBACK()
    run = library.tfx_probe_run
    run.argtypes = (ctypes.c_char_p, ctypes.c_char_p, STATE_CALLBACK, ctypes.c_int,
                    *[ctypes.c_void_p] * 5)
    run.restype = ctypes.c_int
    return run(
        os.fsencode(args.game),
        os.fsencode(args.frame) if args.frame and mode != WRITE_CHECKPOINT else None,
        checkpoint, mode,
        *(release.address(name) for name in (
            "tfx_create", "tfx_step", "tfx_frame", "tfx_destroy", "tfx_key",
        )),
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release", type=Path, help="TFX-Enhanced-0.1-macos.zip")
    parser.add_argument("game", type=Path, help="installed TFX 2.01 CD folder")
    parser.add_argument("--objdump", default="llvm-objdump", help="path to llvm-objdump")
    parser.add_argument("--frame", type=Path, help="write the last frame as a PPM")
    options = parser.add_mutually_exclusive_group()
    options.add_argument("--rewind", action="store_true", help="test a same-process checkpoint and replay")
    options.add_argument("--restart", action="store_true", help="test replay after a process restart")
    options.add_argument("--restart-worker", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        parser.error("This probe requires x86-64 Linux.")
    if args.restart_worker:
        # Keep argv and the environment identical across the two execs.
        mode = WRITE_CHECKPOINT if sys.stdin.read() == "save" else READ_CHECKPOINT
        return run_worker(args, args.restart_worker, mode)
    with tempfile.TemporaryDirectory(prefix="tfx-release-probe-") as directory:
        temp = Path(directory)
        (temp / "tfx-x86").write_bytes(x86_slice(args.release))
        build_harness(temp / "harness.so")
        if not args.restart:
            return run_worker(args, temp, LIVE)
        command = [
            "setarch", "x86_64", "-R", sys.executable, "-X", "faulthandler", __file__,
            str(args.release), str(args.game), "--objdump", args.objdump,
            "--restart-worker", directory,
        ]
        if args.frame:
            command.extend(("--frame", str(args.frame)))
        for phase in ("save", "load"):
            worker = subprocess.run(command, input=phase, text=True)
            if worker.returncode:
                return worker.returncode if worker.returncode > 0 else 128 - worker.returncode
        print("Process restart passed: both workers produced the same replay trace.")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
