# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Load the pinned macOS x86-64 game code in a Linux process."""

import ctypes
import hashlib
import mmap
import os
import re
import struct
import subprocess
import zipfile

BASE = 0x100000000
RELEASE_SHA256 = "cc38f9c25e77931fe59470f16a8a3e81f7562b816b62473d4dd8946251947986"
UNPACK = struct.unpack_from


def x86_slice(release):
    with zipfile.ZipFile(release) as archive:
        image = archive.read("TFX.app/Contents/MacOS/TFX")
    if hashlib.sha256(image).hexdigest() != RELEASE_SHA256:
        raise ValueError("Expected the macOS executable from TFX Enhanced v0.1.")
    _, count = UNPACK(">II", image)
    for i in range(count):
        cpu, _, offset, size, _ = UNPACK(">IIIII", image, 8 + 20 * i)
        if cpu == 0x01000007:
            return image[offset:offset + size]
    raise ValueError("No x86-64 Mach-O slice found.")


def image_metadata(data):
    segments, symbols = [], {}
    cursor = 32
    count, = UNPACK("<I", data, 16)
    for _ in range(count):
        command, size = UNPACK("<II", data, cursor)
        if command == 0x19:  # LC_SEGMENT_64
            _, address, length, file_off, file_size, _, prot = UNPACK(
                "<16sQQQQii", data, cursor + 8
            )
            if file_size:
                segments.append((address - BASE, length, file_off, file_size, prot))
        if command == 2:  # LC_SYMTAB
            symoff, nsyms, stroff, _ = UNPACK("<IIII", data, cursor + 8)
            for i in range(nsyms):
                index, kind, _, _, address = UNPACK("<IBBHQ", data, symoff + i * 16)
                if index and kind & 0x0e:
                    pos = stroff + index
                    symbols[data[pos:data.index(b"\0", pos)].decode()] = address - BASE
        cursor += size
    return segments, symbols


def fixups(objdump, binary, table):
    output = subprocess.check_output([objdump, "--macho", table, binary], text=True)
    for line in output.splitlines():
        match = re.search(r"\b0x([0-9a-fA-F]+)\s+(.*)", line)
        if match:
            yield int(match[1], 16) - BASE, match[2].split()


class ReleaseImage:
    def map_image(self, size):
        return mmap.mmap(-1, size, prot=mmap.PROT_READ | mmap.PROT_WRITE)

    def __init__(self, data, binary, objdump, helpers):
        segments, self.symbols = image_metadata(data)
        span = max(offset + size for offset, size, *_ in segments)
        self.memory = self.map_image(span)
        self.base = ctypes.addressof(ctypes.c_char.from_buffer(self.memory))
        self.guard = ctypes.c_uint64(int.from_bytes(os.urandom(8), "little"))
        self.traps = []
        self.gateways = []
        self.libraries = (ctypes.CDLL(None), ctypes.CDLL("libm.so.6"))
        self.helpers = helpers
        for offset, _, start, size, _ in segments:
            self.memory[offset:offset + size] = data[start:start + size]

        for offset, fields in fixups(objdump, binary, "--rebase"):
            if fields != ["pointer"]:
                raise ValueError(f"Unexpected rebase type: {fields}")
            pointer, = UNPACK("<Q", self.memory, offset)
            struct.pack_into("<Q", self.memory, offset, pointer + self.base - BASE)

        self.imports = {}
        for table in ("--bind", "--lazy-bind"):
            for offset, fields in fixups(objdump, binary, table):
                library, name = fields[-2:]
                address = self.resolve(library, name)
                self.imports[offset] = address
                struct.pack_into("<Q", self.memory, offset, address)

        self.protect = self.libraries[0].mprotect
        self.protect.argtypes = (ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int)
        for offset, size, _, _, prot in segments:
            if self.protect(self.base + offset, size, prot):
                raise OSError("Could not set Mach-O segment permissions.")

    def redirect(self, name, replacement, prologue):
        """Redirect a known function while keeping its original entry callable."""
        offset = self.symbols["_" + name]
        address = self.base + offset
        if self.memory[offset:offset + len(prologue)] != prologue:
            raise ValueError(f"Unexpected entry instructions for {name}.")

        def jump(target):
            return b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"

        # These prologues contain only complete, position-independent instructions.
        gateway = mmap.mmap(-1, mmap.PAGESIZE, prot=mmap.PROT_READ | mmap.PROT_WRITE)
        gateway_address = ctypes.addressof(ctypes.c_char.from_buffer(gateway))
        original = prologue + jump(address + len(prologue))
        gateway[:len(original)] = original
        execute = mmap.PROT_READ | mmap.PROT_EXEC
        if self.protect(gateway_address, mmap.PAGESIZE, execute):
            raise OSError("Could not make the original function entry executable.")
        self.gateways.append(gateway)

        code = jump(ctypes.cast(replacement, ctypes.c_void_p).value)
        code = code.ljust(len(prologue), b"\x90")
        page = address & -mmap.PAGESIZE
        span = (address + len(code) - 1 - page) // mmap.PAGESIZE * mmap.PAGESIZE + mmap.PAGESIZE
        if self.protect(page, span, mmap.PROT_READ | mmap.PROT_WRITE):
            raise OSError("Could not update the release's menu pointer entry.")
        self.memory[offset:offset + len(code)] = code
        if self.protect(page, span, execute):
            raise OSError("Could not restore the release's code permissions.")
        return gateway_address

    def resolve(self, library, name):
        if name == "____chkstk_darwin":
            return ctypes.cast(self.helpers.tfx_release_chkstk, ctypes.c_void_p).value
        if name == "___stack_chk_guard":
            return ctypes.addressof(self.guard)
        if library == "libSystem" and name.startswith("_"):
            native = {"___bzero": "bzero", "___error": "__errno_location"}.get(name, name[1:])
            for handle in self.libraries:
                symbol = getattr(handle, native, None)
                if symbol:
                    return ctypes.cast(symbol, ctypes.c_void_p).value

        @ctypes.CFUNCTYPE(None)
        def unsupported():
            os.write(2, f"Unsupported macOS import reached: {library} {name}\n".encode())
            os._exit(85)

        self.traps.append(unsupported)
        return ctypes.cast(unsupported, ctypes.c_void_p).value

    def address(self, name):
        return self.base + self.symbols["_" + name]

    def bind_plan_zones(self):
        # The planner's zone records still have the DOS layout: two 16-bit
        # bounds and two 32-bit guest string addresses. The pinned native
        # lookup treats them as 24-byte records with native string pointers.
        read_byte = ctypes.CFUNCTYPE(ctypes.c_uint8, ctypes.c_void_p, ctypes.c_uint32)(
            self.address("tfx_plan_rd8"))
        guest_pointer = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p,
                                        ctypes.c_uint32, ctypes.c_uint32)(
            self.address("tfx_plan_p"))
        zone_record = ctypes.c_uint32 * 3

        @ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_int)
        def zone_name(plan, x, y):
            map_address = ctypes.c_uint32.from_address(plan + 0x2ec).value
            tile = (x & 3) * 10000 + y * 50 + (x >> 2)
            zone = read_byte(plan, map_address + 0x30f + tile)
            table = ctypes.c_void_p.from_address(plan + 0xf68).value
            for bounds, _, hover_name in (zone_record * 8).from_address(table):
                if (bounds & 0xffff) <= zone <= (bounds >> 16):
                    return guest_pointer(plan, hover_name, 1)
            # The two fallback labels in the pinned image.
            return self.base + (0x1a90ce if 0xc0 <= zone <= 0xcb else 0x1a90dc)

        self.plan_zone_name = zone_name
        self.redirect("tfx_plan_zone_name", zone_name,
                      bytes.fromhex("55 48 89 e5 53 50 48 89 fb 89 f0 83 e0 03"))

    def select_save_script(self, script):
        # The macOS host's validator looks up this literal when reading
        # the pilot layout. The retail CD runs tfx.par instead.
        offset = 0x1a51da
        baseline = b"C:\\TFX\\cd_demo.par\0"
        retail = b"C:\\TFX\\tfx.par\0".ljust(len(baseline), b"\0")
        if script not in (b"tfx", b"cd_demo"):
            raise ValueError("Unsupported pilot script for the pinned release.")
        if self.memory[offset:offset + len(baseline)] not in (baseline, retail):
            raise ValueError("Could not identify the pinned release's pilot script path.")
        address = self.base + offset
        page = address & -mmap.PAGESIZE
        if self.protect(page, mmap.PAGESIZE, mmap.PROT_READ | mmap.PROT_WRITE):
            raise OSError("Could not update the pilot validator's script path.")
        self.memory[offset:offset + len(baseline)] = retail if script == b"tfx" else baseline
        if self.protect(page, mmap.PAGESIZE, mmap.PROT_READ | mmap.PROT_EXEC):
            raise OSError("Could not restore the pilot validator's page permissions.")
