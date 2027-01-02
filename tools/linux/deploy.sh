#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copies the built library, its start script and the mod's data into the Linux game's folder (tools\deploy.ps1 for Linux:
# the same files go to the same places, tests/tools/test_linux_package.py compares the two lists).
#   tools/linux/deploy.sh GAME_DIR [BUILD_DIR]    (BUILD_DIR: default build-linux)
#   tools/linux/deploy.sh --remove GAME_DIR       takes it out again; the pst_forever folder (ini, logs, art) stays
root=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
if [ "$1" = "--remove" ]; then
  game=$2
  [ -f "$game/Torment" ] || { echo "deploy: no Torment in '$game'" >&2; exit 1; }
  rm -f "$game/libpst_forever.so" "$game/pst_forever.sh" "$game/pst_forever_config" || exit 1
  for f in "$root"/data/override/*; do rm -f "$game/override/$(basename "$f")"; done
  rm -rf "$game/pst_forever/assets/containers" "$game/pst_forever/assets/footsteps"
  rm -rf "$game/pst_forever/assets/needle"
  rm -f "$game/pst_forever/assets/hires/effects/PFG2HORR.HDS" "$game/pst_forever/assets/hires/effects/PFG2CONF.HDS" \
        "$game/pst_forever/assets/hires/effects/PFFIREH.HDS" "$game/pst_forever/assets/hires/effects/PFFIREL.HDS" \
        "$game/pst_forever/assets/hires/effects/PFELECH.HDS" "$game/pst_forever/assets/hires/effects/PFELECL.HDS" \
        "$game/pst_forever/assets/hires/effects/PFCOLDH.HDS" "$game/pst_forever/assets/hires/effects/PFCOLDL.HDS" \
        "$game/pst_forever/assets/hires/effects/PFACIDH.HDS" \
        "$game/pst_forever/assets/vfx/vfxmod.tsv" "$game/pst_forever/assets/statusfx/statusfx_bg2.bin" \
        "$game/pst_forever/assets/statusfx/statusfx_bg2_hd.bin"
  echo "deploy: removed from $game"
  exit
fi
game=$1 build=${2:-$root/build-linux}
[ -f "$game/Torment" ] || { echo "deploy: no Torment in '$game'" >&2; exit 1; }
[ -f "$build/libpst_forever.so" ] || { echo "deploy: no libpst_forever.so in '$build', build it first" >&2; exit 1; }
# A new file put in place: a running game keeps the one it has mapped.
put() { cp "$1" "$2.new" && chmod +x "$2.new" && mv "$2.new" "$2"; }
put "$build/libpst_forever.so" "$game/libpst_forever.so" || exit 1
if [ -f "$build/pst_forever_config" ]; then put "$build/pst_forever_config" "$game/pst_forever_config" || exit 1; fi
tr -d '\r' < "$root/tools/linux/pst_forever.sh" > "$game/pst_forever.sh" && chmod +x "$game/pst_forever.sh" || exit 1

to() {  # to FOLDER FILE.. : copies what is there and newer
  local dir=$game/$1 f; shift
  mkdir -p "$dir" || exit 1
  for f in "$@"; do [ -e "$f" ] && { cp -ru "$f" "$dir/" || exit 1; }; done
}
d=$root/data
to pst_forever/sounds "$root"/sounds/*.wav
to pst_forever/assets "$d/pvrz_warm.txt"
to pst_forever/assets/vfx "$d/vfxlight.tsv" "$d/fireframes.tsv" "$d/vfxglow.tsv" "$d/vfxmod.tsv"
to pst_forever/assets/sprites "$d/bamshadow.tsv"
to pst_forever/assets/sprites/body "$d"/shadowbody/*.DEP
to pst_forever/assets/lighting "$d/arealights.tsv" "$d/nightlamps.tsv" "$d/nightlamps.bin" "$d/animlights.tsv" "$d/fog.tsv" "$d/particles.tsv"
to pst_forever/assets/dice "$d/d20_numbers.bin"
to pst_forever/assets/gore "$d/hitmat.2da" "$d/hitarmor.tsv"
to pst_forever/assets/deaths "$d/deaths/gibs.bin"
to pst_forever/assets/statusfx "$d/statusfx_atlas.bin" "$d/vfx_atlas.bin" "$d/spellwarp.tsv"
rm -f "$game/pst_forever/assets/statusfx/statusfx_bg2.bin" "$game/pst_forever/assets/statusfx/statusfx_bg2_hd.bin"
to pst_forever/assets/hires/effects "$d"/hires/effects/*.HDS
to pst_forever/assets/menu "$d"/menu/*
to pst_forever/assets/containers "$d"/containers/*
to pst_forever/assets/footsteps "$d"/footsteps/*
to pst_forever/assets/needle "$d"/needle/*
to pst_forever/assets/ui "$d"/ui/*
to pst_forever/mp "$d/mp/mp_ui.menu"
to pst_forever/chargen "$d/chargen/races.tsv"
to pst_forever/assets/chargen_ui "$d"/chargen/ui/*
to pst_forever/assets/voicesets "$d"/voicesets/*
to pst_forever/assets/chargen "$d"/chargen/heroes/*.BAM "$d"/chargen/heroes/*.MOS "$d"/chargen/heroes/*.PVRZ
to pst_forever/config_media "$d"/config_media/*.jpg "$d"/config_media/*.png "$root"/build/linux_media/*.mjpg  # clips: make_clips.py
to pst_forever/lang "$d"/lang/*
to override "$d"/override/*
echo "deploy: $game: start pst_forever.sh"
