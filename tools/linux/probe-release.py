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
import struct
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

    def map_arena(self, size):
        return mmap.mmap(-1, size)

    def __init__(self, data, binary, objdump, helpers):
        super().__init__(data, binary, objdump, helpers)
        self.arena = self.map_arena(128 * 1024 * 1024)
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
            self.snapshot = bytes(self.arena[:size]), [bytes(self.memory[region]) for region in self.writable]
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
    """Exchange a trusted checkpoint while leaving host ASLR enabled."""

    def __init__(self, data, binary, objdump, helpers, directory, mode):
        self.map_at = helpers.tfx_probe_map
        self.map_at.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
        self.map_at.restype = ctypes.c_void_p
        super().__init__(data, binary, objdump, helpers)
        self.directory = directory
        self.mode = mode

    def fixed_memory(self, address, size):
        if self.map_at(address, size) != address:
            raise OSError(f"Could not reserve the probe's address range at {address:#x}.")
        # The worker keeps these mappings until it exits.
        return memoryview((ctypes.c_ubyte * size).from_address(address)).cast("B")

    def map_image(self, size):
        return self.fixed_memory(0x400000000000, size)

    def map_arena(self, size):
        return self.fixed_memory(0x400010000000, size)

    @staticmethod
    def host_code():
        # Identify file-backed executable mappings by file identity and offset.
        with open("/proc/self/maps") as maps:
            code = {}
            for line in maps:
                fields = line.split(maxsplit=5)
                if len(fields) == 6 and "x" in fields[1] and fields[5].startswith("/"):
                    path = fields[5].strip()
                    if path.endswith(" (deleted)"):
                        continue
                    start, end = (int(address, 16) for address in fields[0].split("-"))
                    code[" ".join(fields[2:5]) + " " + path] = [start, end]
        return code

    def fiber_regions(self):
        regions = (ctypes.c_size_t * 4)()
        get_regions = self.helpers.tfx_probe_fiber_regions
        get_regions.argtypes = (ctypes.POINTER(ctypes.c_size_t),)
        get_regions.restype = ctypes.c_int
        if not get_regions(regions):
            raise ValueError("Could not locate the game fiber.")
        return list(regions)

    def relocate_fiber(self, heap, old_code, regions):
        new_code = self.host_code()
        translations = []
        for identity, (start, end) in old_code.items():
            if identity not in new_code:
                raise ValueError("A saved host executable mapping is missing.")
            new_start, new_end = new_code[identity]
            if end - start != new_end - new_start:
                raise ValueError("Host executable mapping changed size.")
            if new_start != start:
                translations.append((start, end, new_start - start))
        if not translations:
            raise ValueError("The probe did not observe relocated host code.")
        if regions != self.fiber_regions():
            raise ValueError("Game fiber layout changed.")

        # Only the native fiber may hold host return addresses. Treat aligned
        # words in these two regions as candidates for this pinned-build probe.
        relocated = 0
        for start, length in zip(regions[::2], regions[1::2]):
            if start + length > len(heap):
                raise ValueError("Invalid fiber region.")
            for offset in range(start, start + length - 7, 8):
                word, = struct.unpack_from("<Q", heap, offset)
                for low, high, delta in translations:
                    if low <= word < high:
                        struct.pack_into("<Q", heap, offset, word + delta)
                        relocated += 1
                        break
        if not relocated:
            raise ValueError("No host addresses were relocated in the saved fiber.")
        print(f"Relocated {relocated} candidate host addresses in the saved fiber.", flush=True)

    def update_checkpoint(self, action, pointer, length):
        capsule = self.directory / "checkpoint"
        trace_file = self.directory / "trace"
        if action == SAVE:
            super().update_checkpoint(action, pointer, length)
            heap, image = self.snapshot
            header = {"core": pointer, "guard": self.guard.value, "heap": len(heap),
                      "fiber": self.fiber_regions(), "code": self.host_code()}
            with capsule.open("xb") as stream:
                stream.write(json.dumps(header).encode() + b"\n")
                stream.write(heap)
                for region in image:
                    stream.write(region)
        elif action == RESTORE:
            with capsule.open("rb") as stream:
                header = json.loads(stream.readline())
                if header["core"] != pointer:
                    raise ValueError("Game core address changed.")
                heap_size = header["heap"]
                if not self.helpers.tfx_probe_arena_size() <= heap_size <= len(self.arena):
                    raise ValueError("Invalid checkpoint heap size.")
                heap = bytearray(stream.read(heap_size))
                image = [stream.read(region.stop - region.start) for region in self.writable]
                if (len(heap) != heap_size or
                    any(len(saved) != region.stop - region.start
                        for saved, region in zip(image, self.writable)) or stream.read(1)):
                    raise ValueError("Invalid checkpoint length.")
            self.relocate_fiber(heap, header["code"], header["fiber"])
            self.guard.value = header["guard"]
            self.snapshot = heap, image
            super().update_checkpoint(action, pointer, length)
            for offset, target in self.imports.items():
                struct.pack_into("<Q", self.memory, offset, target)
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
        mode = WRITE_CHECKPOINT if sys.stdin.read() == "save" else READ_CHECKPOINT
        return run_worker(args, args.restart_worker, mode)
    with tempfile.TemporaryDirectory(prefix="tfx-release-probe-") as directory:
        temp = Path(directory)
        (temp / "tfx-x86").write_bytes(x86_slice(args.release))
        build_harness(temp / "harness.so")
        if not args.restart:
            return run_worker(args, temp, LIVE)
        command = [
            sys.executable, "-X", "faulthandler", __file__,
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
