# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: MIT

set -euo pipefail

if (( $# )); then
    exec "$TFX_SDL" "$@"
fi

state_home=${XDG_STATE_HOME-}
if [[ "$state_home" != /* ]]; then
    state_home="$HOME/.local/state"
fi
state="$state_home/tfx-enh/dos-cd-2.01"
umask 077
mkdir -p "$state"
exec 9>"$state/lock"
if ! flock -n 9; then
    echo "TFX is already running from $state." >&2
    exit 1
fi

if [[ ! -d "$state/drive" ]]; then
    temporary=$(mktemp -d "$state/drive.XXXXXX")
    trap 'rm -rf -- "$temporary"' EXIT
    mkdir "$temporary/TFX"
    cp -R --no-preserve=mode "$TFX_GAME/." "$temporary/TFX"
    chmod -R u+rwX "$temporary/TFX"
    mv -T -- "$temporary" "$state/drive"
    trap - EXIT
fi

echo "Starting TFX 2.01 in DOSBox. Game files and saves are in $state/drive/TFX." >&2
cd "$state/drive"
exec dosbox -conf /dev/null -c 'mount c .' -c 'c:' -c 'cd TFX' -c 'start tfx' -c 'exit'
