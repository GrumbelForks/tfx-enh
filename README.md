# TFX Enhanced

A native Windows version of **TFX** (*Tactical Fighter Experiment*), Digital
Image Design's DOS flight simulator, published by Ocean Software. It runs the
game directly on Windows, with no DOS emulator, from your own copy of the
game, and adds a few things the original never had.

> TFX Enhanced contains **no part of the game**: no files, pictures, sounds,
> music, missions or data of the original. You need your own installed copy
> of TFX. TFX and its content belong to their owners; this project is not
> affiliated with or endorsed by Digital Image Design, Ocean Software or
> their successors.

## Download

Get `tfx.exe` from the [latest release](../../releases/latest). It is a
single 64-bit program for Windows 10 and 11; nothing to install.

## Playing through a launcher

Two launchers can install TFX Enhanced and start it with your game folder.
Neither contains or downloads the game: you need your own installed TFX
either way.

- **[RecompLauncher](https://recomplauncher.com)**: install TFX Enhanced
  there (it takes the latest release), pick your game folder once and press
  Play. The folder is your installed TFX 2.0 (Ocean's CD edition), the one
  that holds `TFX.DAT` and `DID.DAT`; Play starts `tfx.exe --game <folder>`.
  Full screen, scaling and Enhanced 3D are settings on the game's page.
  Pilots and settings are in `SAVE\` beside the program, and the page opens
  that folder. On a Mac (the macOS zip of 26 November 2026 or later) Play
  starts `TFX.app` the same way; there the pilots and settings are in
  `~/Library/Application Support/TFX/Game`.
- **[sp00nznet's recomp-launcher](https://github.com/sp00nznet/recomp-launcher)**
  (Windows): from the next tagged version on, the release carries
  `TFX-Enhanced-Installer-windows-x64.exe`. It finds or asks for your game
  folder, downloads this project's latest Windows release and shows a Play
  button. Until then, `launcher\setup.ps1 -Game "<folder>"`, run by hand
  from a copy of this repository, does the same and leaves
  `TFX (recomp).cmd` in the repository's root.

## Enhanced 3D on the fly

Ctrl+Shift+G switches between the original 320 × 200 3D and the enhanced 3D
drawn at the window's resolution, while the game runs:

![Switching between the original and the enhanced 3D in flight](docs/media/OnTheFlyGraphicsSwitch.gif)

## What it does

- **Runs the original game natively.** The game's own logic, flight models,
  missions and pictures, frame for frame as under DOS, at the original
  320 × 200 shown at the 4:3 shape of a VGA monitor (or integer, stretched or
  square pixels), windowed or fullscreen (Alt+Enter).
- **Enhanced 3D** (Ctrl+Shift+G): the 3D world drawn at your window's
  resolution instead of 320 × 200; cockpit, HUD and screens stay original.
- **Settings in the game** (Ctrl+Shift+C): the setup program's choices
  (controls, detail, model, sound and music devices, joystick calibration)
  in a native window, without leaving the game.
- **Sound without DOS**: the AdLib / Sound Blaster FM music synthesized, the
  Sound Blaster and UltraSound effects mixed, the Roland (MT-32 / SCC-1)
  music sent to any Windows MIDI device, and the CD's music tracks played
  from your CD image.
- **Self-contained**: on the first start it packs the game's files it needs
  into `GAME\TFX.ZIP` and converts your CD image into `GAME\TFX.CHD` (a
  standard MAME CHD) beside the program, then runs from those. Saves stay in
  `SAVE` beside the program (or in `%LOCALAPPDATA%\TFX` when that folder
  cannot be written). Your original files are only ever read.
- Keyboard, mouse and joystick; light and dark Windows modes; an About box
  in the window menu.

See the **[user guide](docs/USER_GUIDE.md)** for the first start, the keys,
the settings and every command-line option.

## What you need

- Windows 10 or 11, 64-bit.
- Your installed TFX, version 2.0 (the CD edition, patched): its folder
  holds `TFX.DAT`, `DID.DAT` and `START.EXE`. The program checks the folder
  and tells you exactly what is missing or different.
- Optional: the TFX CD as a CUE/BIN image, for the CD music.

## This repository

The source published here is the project's own code around the game:

| Path | What it is |
| --- | --- |
| `src/win/` | the Windows program: window, input, sound output, settings view, the GAME / SAVE folders, light and dark mode, About |
| `src/host/` | portable host code: deflate / zip, FLAC, CHD v5 for CDs, SHA-1 / SHA-256, CUE/BIN reading, presentation, scan codes, the sound mixer, the settings and user-file rules, the content check |
| `src/audio/opl2.*` | an OPL2 (YM3812) FM synthesizer |
| `include/tfx/core.h` | the interface between the host and the game core |
| `mac/` | the macOS host |
| `tests/test_pack.c` | tests of the file formats (deflate, FLAC, zip, CHD) |
| `recomplauncher.json` | what RecompLauncher reads: the game folder to pick, how Play starts the program, the settings, the saves folder; a copy is in every release archive |
| `launcher/` | `launcher.json` and `setup.ps1` for sp00nznet's recomp-launcher: the setup downloads the latest Windows release and writes `TFX (recomp).cmd` |
| `.github/workflows/installer.yml` | builds that launcher's installer; a `v*` tag attaches it to the tag's release |

Upstream publishes the translated game code inside its release binaries.
This repository builds the portable host libraries and their tests from
source:

```
cmake -S . -B build
cmake --build build
ctest --test-dir build
```

On Linux, `nix build` builds and tests the host libraries and compiles the
SDL3 frontend. On x86-64 the Nix launcher loads the translated x86-64 game
code from the pinned TFX Enhanced v0.1 macOS release into a Linux process.
The SDL3 host supplies the window, input, audio and file access. DOSBox is
used only to extract the original game files from a CD input.

The SDL3 frontend presents the original framebuffer in a resizable 4:3
window and provides keyboard, mouse and stereo audio. Alt+Enter toggles
fullscreen. On x86-64 Linux, run `nix run . -- --game /path/to/game`.
The game path can be an installed folder
or ZIP. Use `--store DIR` for an explicit save and configuration
directory, `--fullscreen` to start fullscreen, or `--no-audio` to mute
playback. Start Enhanced 3D with `--enhanced` or toggle it in game with
Ctrl+Shift+G. The positional form `tfx-sdl PATH [SAVE_DIR]` also works.
Use `--scale aspect` for a 4:3 picture, `integer` for whole 320×240
multiples, `stretch` to fill the window, or `square` for square pixels.
The cursor drawn by the game follows the desktop pointer over the game
image. The desktop cursor reappears when you move outside the image.
Press Ctrl+Shift+M to capture or release the mouse for flight. Switching
away from the window releases capture.

Press Ctrl+Shift+C to pause the game and edit controls, detail, flight model,
sound, music, and stick type. Use the arrow keys to edit, Enter to save and
restart the game, or Escape to resume. Pass `--settings` to edit these
settings without starting gameplay. Settings are written to the usual
user configuration path or to the directory supplied with `--store`.

SDL3 uses the first available joystick or gamepad. For a raw joystick,
axes 1–4 map to roll, pitch, rudder and throttle, and the first four
buttons map to the DOS game port. A mapped gamepad uses the left stick,
right stick X, right trigger, and face buttons. Select joystick control
in the game's settings when using a controller.

For separate HOTAS devices, run `nix run . -- --list-controllers` to see
their SDL GUIDs and zero-based indices. Run
`nix run . -- --calibrate SELECTOR:AXIS` to measure an axis. Use its output
in a text profile, then start the game with `--controllers FILE`:

```text
# role    device axis    min center   max invert
roll         0    0   -29000    100  30100  0
pitch        0    1   -30000   -200  29000  1
rudder       2    0   -28000      0  28000  0
throttle     1    0   -32000 -32000  32000  0
# role    device button
button1      0    0
```

Each device field accepts a GUID or a listed index. Use GUIDs for uniquely
identified devices that should reconnect after unplugging. Use indices
to distinguish devices with identical GUIDs. Axis and button numbers
start at zero. Set the last axis field to `1` to invert the axis.

The Linux host defaults to Sound Blaster effects and SB/CD music when
there is no `TFX.CFG`. It uses the CUE from a BIN/CUE flake input for CD
music. To supply audio separately, pass `--cd /path/to/TFX.cue` or a CHD.
LAPC1 and SCC1 music play through FluidSynth with the packaged GeneralUser
GS bank. Use `--soundfont FILE` to choose a bank or `--midi CLIENT:PORT` to
route the original MIDI messages to an ALSA sequencer destination, such
as an MT-32 emulator. The software bank uses General MIDI instruments.

Use `--log FILE` to append startup information and runtime diagnostics to
a file. The startup guide remains visible on stdout.

To move saves between platforms, run `nix run . -- --game PATH --export DIR`
to copy pilots, pilot logs, settings, high scores, and recordings to a
separate directory. Export validates each file and leaves existing destination
files in place. To install a file, run
`nix run . -- --game PATH --import FILE`. Import validates against the
selected game edition and retains a previous version when replacing a file.
Keep the original game filenames, such as `TFXSAV.0`. Both commands accept
`--store DIR` and exit without opening the game.

Use `nix run . -- --help` to list options and
`nix run . -- --check --game /path/to/game` to validate game files.
Help and validation are available in the public build.

The Linux host recognizes the original reference installation and the
Ocean 2.01 CD with the verified resource archive. Install 2.01 from the
CD, then copy `DID.DAT` from the CD root into the installed folder.
The Linux host selects the `tfx` startup script for this edition. Its
default state and configuration live in a `cd-2.01` subdirectory of the
usual XDG paths.

The optional `tfxgame` flake input accepts an installed folder or a folder
containing one Ocean 2.01 CUE sheet and its BIN:

```sh
nix run --override-input tfxgame "path:/absolute/path/to/TFX_CD" . -- --check
```

For a disc image, Nix extracts the data track, runs the original installer
unattended in DOSBox during the build, and adds `DID.DAT` from the disc.
For an installed copy, point the input at the folder containing
`DID.DAT`, `TFX.DAT` and `START.EXE`. Nix copies the input into its store.
Saves and configuration use the usual writable paths. On x86-64, omit
`--check` to play. Pass `--game PATH` to select a
different installed copy for one run.

A flake that supplies a Linux core package can use it in place of the
release binary bridge, including on AArch64:

```nix
packages.${system}.default = tfx-enh.lib.mkPackage {
  inherit system;
  tfxCore = corePackage;
};
```

With that package, use `nix run . -- --game /path/to/game`. The core package
provides `lib/libtfx_core.a` in its library output and the private
`config/` and `core/` headers in its development output. With CMake
directly, pass `-DTFX_SDL3=ON` and point the `TFX_CORE_LIBRARY` and
`TFX_CORE_INCLUDE_DIR` cache entries at those files. A core-enabled build
also installs `tfx_headless`, which can run 100 frames with
`tfx_headless /path/to/game - 100`.

On Linux, the default user paths are:

- Savegames, pilot logs, scores, recordings, and their history go in
  `$XDG_STATE_HOME/tfx-enh` (default `$HOME/.local/state/tfx-enh`).
- `TFX.CFG` and its history go in `$XDG_CONFIG_HOME/tfx-enh`
  (default `$HOME/.config/tfx-enh`). The original copy is the fallback.

Replace `-` with a directory to use an explicit store for all writable
game files, for example when running a test with scratch saves.


### Linux development with Nix

From the checkout, build and launch against your installed game files:

```sh
nix develop -c tfx-run --game /path/to/game
nix develop -c tfx-run-gdb --game /path/to/game
```

Both commands rebuild from the live checkout before launching and pass
arguments through to the game. The development shell also provides
`tfx-configure` to configure from scratch and `tfx-build` to build
incrementally. The default is a Debug build in `build/nix` with Ninja.
Set `TFX_BUILD_DIR` or `CMAKE_BUILD_TYPE` to override those defaults.
Set `TFX_SOURCE` to point at the live checkout when entering the shell
from elsewhere. You can supply game data with `TFX_GAME` or the
`tfxgame` flake input as with the packaged launcher.

On x86-64 Linux, GDB runs the Python loader that loads the locally built
SDL3 bridge and pinned game core. It starts the program automatically and
returns to the debugger on a signal or nonzero exit. It quits on exit
status zero. The helper skips your home GDB init files so the Nix session
can start independently of local debugger plugins. For a breakpoint in
the bridge at the GDB prompt, use
`set breakpoint pending on`, then `break tfx_linux_main` and `run`.
On AArch64 the shell builds the host-only frontend, which supports help
and game data validation.

## Licence

The project's own code is under the [MIT licence](LICENSE). TFX, its program
and its data belong to their owners and are not part of this software.

Made by Onur BUYUKCAGLAR, with Anthropic Claude AI assistance.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="40"></picture></a> <a href="https://recompstore.com/dev/buyukcaglar"><img alt="Verified developer on RecompStore" src="https://recompstore.com/assets/press/verified-dark.svg" height="40"></a> <a href="https://playported.com/ports/2626-tfx/"><img alt="Listed on PlayPorted" src="https://playported.com/badge.svg" height="40"></a>
