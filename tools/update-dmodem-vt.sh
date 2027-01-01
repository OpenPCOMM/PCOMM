#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Copy the VT code and the file transfer code of D-Modem/gui into
# third_party/dmodem-vt.
#
#   tools/update-dmodem-vt.sh DIRECTORY
#
#   DIRECTORY  A clone of https://github.com/D-Modem/gui without changes.
#
# The files stay as they are in that project. Send corrections there, then
# start this script again.
set -eu
from=$1
to=$(dirname "$0")/../third_party/dmodem-vt
[ -z "$(git -C "$from" status --porcelain)" ] || { echo "error: $from has changes" >&2; exit 1; }
cp "$from"/core/src/vt*.c "$from/core/src/vtint.h" "$from"/core/src/xfer* "$from"/core/src/zstd_codec.* "$from/core/src/util.c" "$from/core/src/util.h" \
  "$from/core/include/dmodemctl.h" "$from/core/licenses/syncterm-fonts-LGPL-2.0.txt" "$to"
git -C "$from" rev-parse HEAD > "$to/COMMIT"
