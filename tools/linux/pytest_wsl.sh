#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs pytest in WSL (as root) with an X socket folder of its own: WSLg's is read-only and Xvfb can't use it.
#   tools/linux/pytest_wsl.sh BUILD_DIR [PYTEST ARGS..]
cd "$(dirname "$0")/../.." || exit 1
build=$1; shift
export PSTF_LINUX_LIB=$build/libpst_forever.so PSTF_LINUX_CONFIG=$build/pst_forever_config PYTHONDONTWRITEBYTECODE=1
exec unshare -m bash -c 'mount -t tmpfs tmpfs /tmp/.X11-unix && chmod 1777 /tmp/.X11-unix && exec python3 -m pytest -p no:cacheprovider --basetemp=/var/tmp/pstf-pytest "$@"' _ "$@"
