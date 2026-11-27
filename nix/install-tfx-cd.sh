# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

set -euo pipefail

mkdir cd drive
xorriso -osirrox on -indev "$PWD/tfx.iso" \
    -extract /INSTALL.EXE "$PWD/cd/INSTALL.EXE" \
    -extract /DISK1.DAT "$PWD/cd/DISK1.DAT" \
    -extract /DID.DAT "$PWD/cd/DID.DAT"

if ! sha256sum -c <<'HASHES'
097c824fb3f59f1ae21916a572b09e5d670d47a50730d48e54a53096578126d2  cd/INSTALL.EXE
6c8dc1c7b906e11571663f72460727ef9a646f66761ed38fe58cc28f3974f66b  cd/DISK1.DAT
e534c24868c45009f045232619a067f44f8a6d7019af44692dcc6c9872d9a2dd  cd/DID.DAT
HASHES
then
    echo "Automatic installation requires the supported Ocean TFX 2.01 CD." >&2
    exit 1
fi

SDL_AUDIODRIVER=dummy dosbox -conf /dev/null \
    -c "config -set cpu cycles=max" \
    -c "mount c $PWD/drive" -c "imgmount d $PWD/tfx.iso -t iso" \
    -c 'd:' -c 'install' -c 'exit' >dosbox.log 2>&1 &
dosbox_pid=$!
trap 'kill "$dosbox_pid" 2>/dev/null || true; wait "$dosbox_pid" 2>/dev/null || true' EXIT

game=drive/TFX
# Enter selects C:. The installer writes TFX.BAT after unpacking the
# payload and can then open its interactive configuration utility.
for ((i = 0; i < 240; i++)); do
    if [[ -s "$game/TFX.BAT" ]]; then
        break
    fi
    if ! kill -0 "$dosbox_pid" 2>/dev/null; then
        break
    fi
    xdotool key Return
    sleep 0.25
done

if [[ ! -s "$game/TFX.BAT" ]]; then
    cat dosbox.log >&2
    echo "The TFX CD installer did not finish." >&2
    exit 1
fi
kill "$dosbox_pid" 2>/dev/null || true
wait "$dosbox_pid" 2>/dev/null || true
trap - EXIT

sha256sum -c <<'HASHES'
1df51f7dacb6d6598830820566aed840ef56445a7b4e76a80ecb0da318123aa5  drive/TFX/TFX.DAT
c5a60c7791c971a872aaed1e19ef2638aab0b21eb1e039907b8d64eb8f8980d6  drive/TFX/START.EXE
HASHES

cp cd/DID.DAT "$game/DID.DAT"
cp -R "$game" "$out"
