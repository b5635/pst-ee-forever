#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# The examine voice-over in the real Linux game, by real mouse clicks. Needs xdotool, a desktop (WSLg is one), a game
# folder with voiced examine texts (the PST Revoiced files) and the library (tools/linux/deploy.sh), and a HOME whose
# saves have 000700012 (the Mortuary at the start of the walkthrough) and whose window is 1024x768.
#   tests/linux/game_voice.sh GAME_DIR HOME_DIR [CUT]    CUT 0 = [voice] cut off: must FAIL (the toggle check)
# 1. a click on the corpse next to the Nameless One: strref 5045 is played, one voice on NARRATIO (channel 0)
# 2. a click on the slab while it plays: 5059, still one voice
# 3. a dialogue opens: the examine voice is cut. It closes: back in the world, no voice left.
root=$(cd "$(dirname "$0")/../.." && pwd); game=$1 home=$2 cut=${3:-1}
log="$game/pst_forever/logs/pst_forever.log"; dir=$(mktemp -d)
fail() { echo "TEST FAIL: $1"; tail -15 "$log"; stop; exit 1; }
stop() { kill -9 "$pid" 2>/dev/null; rm -rf "$dir"; }
cmd() { printf '%s\n' "$1" > "$dir/new"; mv "$dir/new" "$dir/cmd.lua"; }
# waits for a line that came after the last mark
mark() { from=$(wc -l < "$log"); }
await() { for ((i = 0; i < ${2:-40}; i++)); do tail -n +$((from + 1)) "$log" | grep -qE "$1" && return 0; sleep 0.1; done; return 1; }
voices() { mark; cmd "PSTF_Note('voices ' .. PSTF_VoiceCount(0))"; await 'voices [0-9]+' || fail "no answer from the game"
           tail -n +$((from + 1)) "$log" | grep -oE 'voices [0-9]+' | tail -1 | grep -oE '[0-9]+'; }
click() { xdotool mousemove --window "$win" "$1" "$2"; sleep 0.6; xdotool click 1; }
# The first click after a start may only give the window the focus: click until the text is read out, three times at most.
examine() { mark; for n in 1 2 3; do click "$1" "$2"; await "examine strref $3 .* played" 15 && return; done
            fail "$4 is not read out"; }

ini="$game/pst_forever/pst_forever.ini"
[ -f "$ini" ] && sed -i "s/^cut *=.*/cut = $cut/" "$ini"
PSTF_CMD_DIR=$dir bash "$root/tools/linux/launch.sh" "$game" --home "$home" --save 000700012 > "$dir/launch" \
  || { cat "$dir/launch"; echo 'TEST FAIL: the save did not load'; exit 1; }
pid=$(pgrep -nx Torment); win=$(xdotool search --pid "$pid" 2>/dev/null | tail -1)
[ -n "$win" ] || win=$(xdotool search --name Planescape | tail -1)
sleep 2
examine 760 556 5045 'the corpse'
n=$(voices); [ "$n" = 1 ] || fail "after the first click: $n voices"
examine 616 330 5059 'the slab'
n=$(voices); [ "$n" = 1 ] || fail "a new examine must cut the old one: $n voices"
mark; cmd "PSTF_Examine(828)"; await 'strref 828 .* played' || fail 'PSTF_Examine(828)'
mark; cmd "C:Eval('ActionOverride(\"Morte\",StartDialogOverride(\"DMORTE\",Protagonist))', 0)"
await 'dialogue started, examine voice cut' || fail 'the dialogue did not cut the examine voice'
n=$(voices); [ "$n" = 0 ] || fail "dialogue up: $n voices"
sleep 1; mark; click 516 736
await 'dialogue ended, dialogue voice cut' || fail 'the end of the dialogue was not noticed'
grep -qE 'CRASH|faulted' "$log" && fail 'a crash in the log'
echo 'game_voice: ok'; stop
