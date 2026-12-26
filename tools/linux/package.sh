#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the Linux release: a .tar.gz laid out like the game folder (tools/package.ps1 for Linux). The files are the ones
# deploy.sh copies, minus what never goes into a release (BG2's voice sets, the Diablo heroes' art).
#   tools/linux/package.sh VERSION [BUILD_DIR] [OUT_DIR]    (defaults: build-linux, build/package)
# The preview clips of the options window come from tools/linux/make_clips.py (needs ffmpeg); without them it shows stills.
# Used by .github/workflows/release.yml. The updater looks for exactly this file name (core/update_logic.cpp).
root=$(cd "$(dirname "$0")/../.." && pwd) || exit 1
version=$1 build=${2:-$root/build-linux} out=${3:-$root/build/package}
[ -n "$version" ] || { echo "package: which version? (package.sh v1.2.3)" >&2; exit 1; }
for f in libpst_forever.so pst_forever_config; do
  [ -f "$build/$f" ] || { echo "package: no $f in '$build', build it first" >&2; exit 1; }
done
stage=$(mktemp -d) || exit 1
trap 'rm -rf "$stage"' EXIT
touch "$stage/Torment"  # what deploy.sh knows the game folder by
bash "$root/tools/linux/deploy.sh" "$stage" "$build" > /dev/null || exit 1
rm -r "$stage/Torment" "$stage/pst_forever/assets/voicesets" "$stage/pst_forever/assets/chargen" || exit 1
strip --strip-debug "$stage/libpst_forever.so" "$stage/pst_forever_config" || exit 1
cp "$root/COPYING" "$stage/pst_forever/COPYING"
mkdir -p "$stage/pst_forever/licenses"  # the notices of the MIT/BSD code have to travel with it
for f in "$root"/third_party/*/LICENSE*; do cp "$f" "$stage/pst_forever/licenses/$(basename "$(dirname "$f")").txt"; done
cat > "$stage/pst_forever/README.txt" <<TXT
pst_forever $version for Planescape: Torment: Enhanced Edition (GOG 3.2.2.0, the native Linux game)

Install: unpack everything into the game folder, the one with the Torment file:
  tar -xzf pst_forever-linux-$version.tar.gz -C "/path/to/the/game folder"
Start the game with ./pst_forever.sh in that folder. The game's own start script still runs it without the mod.
Options: run ./pst_forever_config in the game folder (it needs Cairo and Pango, which nearly every desktop has).
Updating: unpack over the old version. Your settings in pst_forever/pst_forever.ini are kept.
Remove: delete libpst_forever.so, pst_forever.sh, pst_forever_config, the pst_forever folder
and override/PF*.* (and PORTRT6.BMP, PORTRT7.BMP, PORTRT8.BMP) from the game folder.
Log: pst_forever/logs/pst_forever.log.
TXT
mkdir -p "$out" || exit 1
file=$out/pst_forever-linux-$version.tar.gz
tar -czf "$file" --owner=0 --group=0 --sort=name -C "$stage" . || exit 1
echo "package: $file"
