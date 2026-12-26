#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# One of the two Linux games of a multiplayer test (tools/mp/mp_lib.ps1 with PSTF_MP_LINUX=1).
#   mp_game.sh DIR [NAME=VALUE ..]   starts DIR/game with DIR/home as its home folder and stays until it closes
#   mp_game.sh DIR --stop            closes the game this script started there
dir=$1; shift
if [ "$1" = --stop ]; then
  pid=$(cat "$dir/pid" 2>/dev/null) || exit 0
  # only ours: the number may belong to something else by now
  [ "$(readlink "/proc/$pid/cwd")" = "$dir/game" ] && kill -9 "$pid"
  rm -f "$dir/pid"
  exit 0
fi
for v in "$@"; do export "$v"; done
export HOME="$dir/home" DISPLAY="${DISPLAY:-:0}"
[ -d /mnt/wslg ] && export GALLIUM_DRIVER=${GALLIUM_DRIVER:-d3d12} PULSE_SERVER=unix:/mnt/wslg/PulseServer
unset XDG_DATA_HOME
echo $$ > "$dir/pid"  # the start script and the game take this process over
exec "$dir/game/pst_forever.sh" > "$dir/out.txt" 2>&1
