#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Starts the Linux game with the library straight into a save and waits for a log line (tools\launch.ps1 for Linux).
#   tools/linux/launch.sh GAME_DIR [--home DIR] [--save PREFIX] [--lua FILE] [--until REGEX] [--timeout SEC] [--close]
#   --home DIR    another HOME (its own Baldur.lua and saves), so a test does not touch the player's
#   --save PREFIX the save to load: start of its folder name (left out: the one played last)
#   --lua FILE    run in the engine's Lua once the world is up
#   --until REGEX what to wait for in the log (left out: the script's end)
#   --close       end the game afterwards; without it the game stays open
# Variables for the game (PSTF_CMD_DIR, PSTF_SHOT_DIR ..) are handed on. Exit 0 = the line came, 1 = it did not,
# 2 = the game closed by itself.
game=$1; shift
save= lua= until='dev: autoload: done|dev: autoload: FAILED' timeout=90 close=
while [ $# -gt 0 ]; do
  case $1 in
    --home) export HOME=$2 XDG_DATA_HOME= ; shift 2;;
    --save) save=$2; shift 2;;
    --lua) lua=$(realpath "$2") || exit 1; shift 2;;
    --until) until=$2; shift 2;;
    --timeout) timeout=$2; shift 2;;
    --close) close=1; shift;;
    *) echo "launch: what is $1?" >&2; exit 1;;
  esac
done
[ -x "$game/pst_forever.sh" ] || { echo "launch: no pst_forever.sh in '$game', run tools/linux/deploy.sh" >&2; exit 1; }
user="$HOME/.local/share/Planescape Torment - Enhanced Edition"
if [ -n "$save" ]; then
  name=$(cd "$user/save" && ls -d "$save"* 2>/dev/null | head -1)
  [ -n "$name" ] || { echo "launch: no save $save in $user/save" >&2; exit 1; }
  sed -i "/'Last Save PST'/d" "$user/Baldur.lua"
  printf "SetPrivateProfileString('Game Options','Last Save PST','%s')\n" "${name//\'/\\\'}" >> "$user/Baldur.lua"
fi
log="$game/pst_forever/logs/pst_forever.log"
rm -f "$log"
[ -z "$XDG_DATA_HOME" ] && unset XDG_DATA_HOME
PSTF_AUTOLOAD=1 PSTF_RUN_LUA=$lua "$game/pst_forever.sh" > "$game/pst_forever.out" 2>&1 &
pid=$!
result=1
for ((i = 0; i < timeout * 5; i++)); do
  if grep -qE "$until" "$log" 2>/dev/null; then result=0; break; fi
  kill -0 $pid 2>/dev/null || { result=2; break; }
  sleep 0.2
done
cat "$log"
case $result in
  1) echo "launch: '$until' did not come in $timeout s";;
  2) wait $pid; echo "launch: the game closed by itself (exit $?)"; tail -5 "$game/pst_forever.out";;
esac
if [ -n "$close" ]; then
  kill $pid 2>/dev/null; for ((i = 0; i < 25; i++)); do kill -0 $pid 2>/dev/null || break; sleep 0.2; done
  kill -9 $pid 2>/dev/null
fi
exit $result
