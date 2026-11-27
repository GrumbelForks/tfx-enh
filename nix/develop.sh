# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

set -euo pipefail

command_name=${0##*/}
if [[ -z ${TFX_SOURCE:-} || -z ${TFX_DEV_RELEASE_CORE:-} ]]; then
    printf '%s: enter the development shell with nix develop\n' "$command_name" >&2
    exit 1
fi
if [[ ! -f "$TFX_SOURCE/tools/linux/launch-release.py" || ! -f "$TFX_SOURCE/CMakeLists.txt" ]]; then
    printf '%s: set TFX_SOURCE to the TFX Enhanced checkout or enter nix develop there\n' "$command_name" >&2
    exit 1
fi

config=(
    "CMAKE_BUILD_TYPE:STRING=${CMAKE_BUILD_TYPE:-Debug}"
    "TFX_SDL3:BOOL=ON"
    "TFX_RELEASE_CORE:BOOL=$TFX_DEV_RELEASE_CORE"
    "TFX_DEFAULT_SOUNDFONT:FILEPATH=$TFX_DEV_SOUNDFONT"
)

configure() {
    local entry
    local flags=()
    for entry in "${config[@]}"; do
        flags+=("-D$entry")
    done
    cmake --fresh -S "$TFX_SOURCE" -B "$TFX_BUILD_DIR" -G Ninja "${flags[@]}"
}

if [[ $command_name == tfx-configure ]]; then
    configure
    exit
fi

cache="$TFX_BUILD_DIR/CMakeCache.txt"
for entry in "CMAKE_HOME_DIRECTORY:INTERNAL=$TFX_SOURCE" "CMAKE_GENERATOR:INTERNAL=Ninja" "${config[@]}"; do
    if [[ ! -f "$cache" ]] || ! grep -Fxq -- "$entry" "$cache"; then
        configure
        break
    fi
done
cmake --build "$TFX_BUILD_DIR"

if [[ $command_name == tfx-build ]]; then
    exit
fi

if [[ $TFX_DEV_RELEASE_CORE == ON ]]; then
    launch=("$TFX_DEV_PYTHON" -B "$TFX_SOURCE/tools/linux/launch-release.py"
            "$TFX_DEV_RELEASE" "$TFX_BUILD_DIR/libtfx-sdl-release.so" "$TFX_DEV_OBJDUMP")
else
    launch=("$TFX_BUILD_DIR/tfx-sdl")
fi

if [[ $command_name == tfx-run-gdb ]]; then
    exec gdb -q -nh \
        -ex 'set pagination off' \
        -ex 'set print thread-events off' \
        -ex 'set debuginfod enabled off' \
        -ex 'set disable-randomization off' \
        -ex run \
        -ex 'python
code = gdb.parse_and_eval("$_exitcode")
if code.type.code != gdb.TYPE_CODE_VOID and int(code) == 0:
    gdb.execute("quit")
' \
        --args "${launch[@]}" "$@"
fi

exec "${launch[@]}" "$@"
