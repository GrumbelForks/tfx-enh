# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Same-build checkpoints for the pinned x86-64 release core."""

import ctypes
import hashlib
import hmac
import json
import mmap
import os
from pathlib import Path
import struct
import sys
import tempfile

from release_image import ReleaseImage, image_metadata

RESTORE, SAVE, TRACE = range(3)


class SnapshotImage(ReleaseImage):
    """Run the core with a rewindable heap and a single-threaded fiber."""

    def resolve(self, library, name):
        if library == "libSystem" and name in {"_malloc", "_calloc", "_realloc", "_free", "_setjmp", "_longjmp"}:
            return ctypes.cast(getattr(self.helpers, "tfx_release_state" + name), ctypes.c_void_p).value
        return super().resolve(library, name)

    def map_arena(self, size):
        return mmap.mmap(-1, size)

    def __init__(self, data, binary, objdump, helpers):
        super().__init__(data, binary, objdump, helpers)
        self.arena = self.map_arena(512 * 1024 * 1024)
        self.arena_address = ctypes.addressof(ctypes.c_char.from_buffer(self.arena))
        helpers.tfx_release_state_arena_init.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
        helpers.tfx_release_state_arena_size.argtypes = ()
        helpers.tfx_release_state_arena_init.restype = None
        helpers.tfx_release_state_arena_size.restype = ctypes.c_size_t
        helpers.tfx_release_state_arena_init(self.arena_address, len(self.arena))
        self.writable = [slice(offset, offset + size)
                         for offset, size, _, _, prot in image_metadata(data)[0] if prot & 2]
        for function, prologue in (
            ("new", "55 48 89 e5 41 57 41 56 41 54 53 49 89 d6"),
            ("resume", "55 48 89 e5 41 57 41 56 41 54 53 48 83 ec 50"),
            ("yield", "55 48 89 e5 41 57 41 56 53 50 49 89 fe"),
            ("free", "48 85 ff 74 2c 55 48 89 e5 53 50 48 8d 47 20"),
        ):
            self.redirect("tfx_fiber_" + function, getattr(helpers, "tfx_release_state_fiber_" + function),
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
            size = self.helpers.tfx_release_state_arena_size()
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


class FixedSnapshotImage(SnapshotImage):
    """Exchange a trusted checkpoint while leaving host ASLR enabled."""

    def __init__(self, data, binary, objdump, helpers):
        self.map_at = helpers.tfx_release_state_map
        self.map_at.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
        self.map_at.restype = ctypes.c_void_p
        super().__init__(data, binary, objdump, helpers)
        digest = hashlib.sha256(data)
        digest.update(Path(helpers._name).read_bytes())
        self.build = digest.hexdigest()
        self.bindings = [
            [(offset - region.start, target) for offset, target in self.imports.items()
             if region.start <= offset < region.stop]
            for region in self.writable
        ]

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
        get_regions = self.helpers.tfx_release_state_fiber_regions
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
        return relocated

    def capture(self, core, clock, game):
        heap = self.arena[:self.helpers.tfx_release_state_arena_size()]
        header = {"version": 1, "build": self.build, "game": game, "core": core, "clock": clock,
                  "guard": self.guard.value, "heap": len(heap),
                  "fiber": self.fiber_regions(), "code": self.host_code()}
        return (json.dumps(header).encode() + b"\n" + bytes(heap) +
                b"".join(self.memory[region] for region in self.writable))

    def restore(self, data, core, game):
        header_bytes, sep, contents = data.partition(b"\n")
        if not sep:
            raise ValueError("State header is missing.")
        header = json.loads(header_bytes)
        if header["version"] != 1 or header["build"] != self.build or header["game"] != game:
            raise ValueError("State requires the same TFX build and game installation.")
        if header["core"] != core:
            raise ValueError("Game core address changed.")
        heap_size = header["heap"]
        image_size = sum(region.stop - region.start for region in self.writable)
        if not 0 < heap_size <= len(self.arena) or len(contents) != heap_size + image_size:
            raise ValueError("Invalid state length.")
        heap = bytearray(contents[:heap_size])
        relocated = self.relocate_fiber(heap, header["code"], header["fiber"])
        clock, guard = header["clock"], header["guard"]

        image = []
        offset = heap_size
        for region, bindings in zip(self.writable, self.bindings):
            end = offset + region.stop - region.start
            saved = bytearray(contents[offset:end])
            for relative, target in bindings:
                struct.pack_into("<Q", saved, relative, target)
            image.append(saved)
            offset = end

        # Prepare and validate the snapshot before overwriting live memory.
        self.guard.value = guard
        self.arena[:heap_size] = heap
        for region, saved in zip(self.writable, image):
            self.memory[region] = saved
        return clock, relocated

    def max_state_size(self):
        return len(self.arena) + sum(region.stop - region.start for region in self.writable) + 65536


class StateSlot:
    """A private, authenticated snapshot of native state for this user."""

    def __init__(self, release):
        self.release = release

    @staticmethod
    def write_temporary(path, *chunks):
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
            temporary = Path(stream.name)
            try:
                for chunk in chunks:
                    stream.write(chunk)
                stream.flush()
                os.fsync(stream.fileno())
            except BaseException:
                temporary.unlink()
                raise
        return temporary

    @staticmethod
    def read_key(path):
        with path.open("rb") as stream:
            return stream.read(33)

    def save(self, path, game, core, clock):
        key_path = path.with_name(path.name + ".key")
        try:
            key = self.read_key(key_path)
        except FileNotFoundError:
            temporary = self.write_temporary(key_path, os.urandom(32))
            try:
                try:
                    os.link(temporary, key_path)
                except FileExistsError:
                    pass
            finally:
                temporary.unlink()
            key = self.read_key(key_path)
        if len(key) != 32:
            raise ValueError("Invalid local state key.")
        data = self.release.capture(core, clock, game)
        tag = hmac.digest(key, data, "sha256")
        temporary = self.write_temporary(path, tag, data)
        try:
            os.replace(temporary, path)
        finally:
            temporary.unlink(missing_ok=True)

    def load(self, path, game, core, host_size):
        with path.open("rb") as stream:
            tag = stream.read(32)
            data = stream.read(self.release.max_state_size() + 1)
        if len(data) > self.release.max_state_size():
            raise ValueError("State exceeds the supported size.")
        key = self.read_key(path.with_name(path.name + ".key"))
        if len(key) != 32 or not hmac.compare_digest(tag, hmac.digest(key, data, "sha256")):
            raise ValueError("State failed its integrity check.")
        # The pinned tfx_create stores its copy of tfx_host at the start of tfx.
        host = ctypes.string_at(core, host_size)
        result = self.release.restore(data, core, game)
        ctypes.memmove(core, host, host_size)
        return result
