# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

"""Extract the first MODE1/2352 data track from a single-BIN TFX image."""

import re
import struct
import sys
from pathlib import Path

cue, output = map(Path, sys.argv[1:])
sheet = cue.read_text(encoding="utf-8-sig")
files = re.findall(r'^\s*FILE\s+"([^"\n]+)"\s+BINARY\s*$', sheet, re.I | re.M)
track = re.search(
    r"^\s*TRACK\s+01\s+MODE1/2352\s*\n\s*INDEX\s+01\s+00:00:00\s*$",
    sheet,
    re.I | re.M,
)
if len(files) != 1 or not track or Path(files[0]).name != files[0]:
    sys.exit("Expected one local BIN with a MODE1/2352 track starting at 00:00:00.")

bin_path = cue.with_name(files[0])
if not bin_path.is_file():
    matches = [p for p in cue.parent.iterdir() if p.name.casefold() == files[0].casefold()]
    if len(matches) != 1 or not matches[0].is_file():
        sys.exit(f"Cannot find the BIN named in {cue.name}: {files[0]}")
    bin_path = matches[0]

sector_size = 2352
with bin_path.open("rb") as source:
    source.seek(16 * sector_size + 16)
    pvd = source.read(2048)
    if len(pvd) != 2048 or pvd[:7] != b"\x01CD001\x01":
        sys.exit("The BIN does not contain the expected ISO 9660 data track.")
    sectors = struct.unpack_from("<I", pvd, 80)[0]
    if not 17 <= sectors <= bin_path.stat().st_size // sector_size:
        sys.exit("The BIN is too short for the ISO 9660 volume.")
    source.seek(0)
    with output.open("wb") as iso:
        for _ in range(sectors):
            iso.write(source.read(sector_size)[16:2064])
