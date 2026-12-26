#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Starts the Linux game with PST EE Forever. Lies next to Torment; the plain ./Torment is the game without the mod.
here=$(cd "$(dirname "$0")" && pwd) || exit 1
cd "$here" || exit 1
if [ ! -f "$here/libpst_forever.so" ]; then
  echo "pst_forever.sh: libpst_forever.so is missing from $here, starting the game without the mod" >&2
  exec ./Torment "$@"
fi
LD_PRELOAD="$here/libpst_forever.so${LD_PRELOAD:+:$LD_PRELOAD}" exec ./Torment "$@"
