# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Run a headless Linux probe of the x86-64 TFX Enhanced v0.1 release."""

import argparse
import ctypes
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

from release_image import ReleaseImage, x86_slice
from release_state import FixedSnapshotImage, RESTORE, SAVE, SnapshotImage, StateSlot, TRACE


STATE_CALLBACK = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_size_t)
LIVE, WRITE_CHECKPOINT, READ_CHECKPOINT = range(3)


class RestartImage(FixedSnapshotImage):
    def __init__(self, data, binary, objdump, helpers, directory, mode):
        super().__init__(data, binary, objdump, helpers)
        self.directory = directory
        self.mode = mode
        self.slot = StateSlot(self)

    def update_checkpoint(self, action, pointer, length):
        capsule = self.directory / "checkpoint"
        trace_file = self.directory / "trace"
        if action == SAVE:
            self.slot.save(capsule, "probe", pointer, 0)
            print(f"Saved {capsule.stat().st_size / (1024 * 1024):.1f} MiB of checkpoint data", flush=True)
        elif action == RESTORE:
            _, relocated = self.slot.load(capsule, "probe", pointer, length)
            if not relocated:
                raise ValueError("The probe did not observe relocated host code.")
            print(f"Relocated {relocated} candidate host addresses in the saved fiber.", flush=True)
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
            "src/sdl/release-stack-x86_64.S", "src/sdl/release-state.c",
            "src/sdl/release-jump-x86_64.S",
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
