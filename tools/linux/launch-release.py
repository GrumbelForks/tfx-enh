# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Start the Linux SDL3 host with the pinned release's translated game code."""

import ctypes
import faulthandler
import os
from pathlib import Path
import sys
import tempfile

from release_image import ReleaseImage, x86_slice
from release_state import FixedSnapshotImage, StateSlot


def main():
    faulthandler.enable()
    binary_zip, library, objdump, *options = sys.argv[1:]
    frontend = ctypes.CDLL(library)
    with tempfile.TemporaryDirectory(prefix="tfx-release-") as directory:
        data = x86_slice(binary_zip)
        binary = Path(directory) / "tfx-x86"
        binary.write_bytes(data)
        try:
            release = FixedSnapshotImage(data, binary, objdump, frontend)
        except OSError as error:
            print(f"Save states unavailable: {error}", file=sys.stderr)
            release = ReleaseImage(data, binary, objdump, frontend)

    if isinstance(release, FixedSnapshotImage):
        slot = StateSlot(release)
        state_type = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_size_t,
                                     ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                                     ctypes.POINTER(ctypes.c_uint64))

        @state_type
        def exchange_state(save, core, host_size, store, game, flow, clock):
            path = Path(os.fsdecode(store)) / "quick.tfxstate"
            identity = [os.path.realpath(os.fsdecode(game)), os.fsdecode(flow or b"cd_demo")]
            try:
                if save:
                    slot.save(path, identity, core, clock[0])
                    print(f"State saved to {path}", file=sys.stderr)
                else:
                    clock[0], _ = slot.load(path, identity, core, host_size)
                    print(f"State loaded from {path}", file=sys.stderr)
            except (MemoryError, OSError, ValueError) as error:
                operation = "save" if save else "load"
                print(f"Could not {operation} state: {error}", file=sys.stderr)
                return 0
            return 1

        frontend.tfx_sdl_bind_state.argtypes = (state_type,)
        frontend.tfx_sdl_bind_state.restype = None
        frontend.tfx_sdl_bind_state(exchange_state)

    resolve_type = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_char_p)

    @resolve_type
    def resolve(name):
        try:
            return release.address(name.decode())
        except KeyError:
            print(f"Missing game function in the pinned release: {name.decode()}", file=sys.stderr)
            return None

    frontend.tfx_release_bind.argtypes = (resolve_type,)
    frontend.tfx_release_bind.restype = ctypes.c_int
    if not frontend.tfx_release_bind(resolve):
        return 1
    script_type = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p)

    @script_type
    def select_save_script(script):
        try:
            release.select_save_script(script)
            return 1
        except (OSError, ValueError) as error:
            print(error, file=sys.stderr)
            return 0

    frontend.tfx_release_bind_saves.argtypes = (resolve_type, script_type)
    frontend.tfx_release_bind_saves.restype = None
    frontend.tfx_release_bind_saves(resolve, select_save_script)
    poll = release.redirect("tfx_pointer_poll", frontend.tfx_release_pointer_poll,
                            bytes.fromhex("55 48 89 e5 53 50 48 89 fb 66 c7 45 f4 00 00"))
    update = release.redirect("tfx_pointer_update", frontend.tfx_release_pointer_update,
                              bytes.fromhex("55 48 89 e5 53 48 83 ec 18 48 89 fb"))
    frontend.tfx_release_bind_pointer.argtypes = (ctypes.c_void_p, ctypes.c_void_p)
    frontend.tfx_release_bind_pointer.restype = None
    frontend.tfx_release_bind_pointer(poll, update)
    release.bind_plan_zones()
    args = [os.fsencode(arg) for arg in ["tfx-sdl", *options]]
    argv = (ctypes.c_char_p * (len(args) + 1))(*args)
    frontend.tfx_linux_main.argtypes = (ctypes.c_int, ctypes.POINTER(ctypes.c_char_p))
    frontend.tfx_linux_main.restype = ctypes.c_int
    return frontend.tfx_linux_main(len(args), argv)


if __name__ == "__main__":
    raise SystemExit(main())
