#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Get the headers and libraries of Debian 12, so that the program for Linux
# also operates on older systems.
#
#   tools/setup-linux-sysroot.sh DIR
#
#   DIR   The directory of the compiler. The files go to DIR/sysroots/linux-x64.
#
# A program needs the C library of the build or a newer one. Without this
# step, the build uses the libraries of this computer. The script needs Docker.
# Run it before tools/setup-toolchain.sh.
set -eu
out=${1:?usage: tools/setup-linux-sysroot.sh DIR}/sysroots/linux-x64
[ -d "$out" ] && exit 0
rm -rf "$out.new"
mkdir -p "$out.new"

# debian_files VERSION PACKAGES PATHS: install packages in a container of
# Debian, and copy the paths to the sysroot. The names have no spaces.
debian_files() {
  # The commands use the variables of the container.
  # shellcheck disable=SC2016
  docker run --rm --network host -e http_proxy -e https_proxy \
    -e packages="$2" -e paths="$3" "debian:$1" sh -ec '
      (apt-get update -qq && apt-get install -y -qq --no-install-recommends $packages) > /dev/null 2>&1
      # An absolute link would go to a library of this computer. Each one goes
      # to a file of the same directory, because /lib is the same as /usr/lib.
      find /usr/lib/x86_64-linux-gnu -maxdepth 1 -lname "/lib/x86_64-linux-gnu/*" |
        while read -r link; do ln -sf "$(basename "$(readlink "$link")")" "$link"; done
      ln -sf ../lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 /usr/lib64/ld-linux-x86-64.so.2
      tar -C / -c $paths
    ' | tar -C "$out.new" -x
}

debian_files 12 'libstdc++-12-dev libx11-dev libxkbcommon-dev' \
  'lib lib64 usr/include usr/lib/gcc usr/lib/x86_64-linux-gnu usr/lib64'
# MFC needs newer headers of Wayland. It loads the library when the program
# starts, and an old library is sufficient.
debian_files 13 libwayland-dev \
  'usr/include/wayland-client.h usr/include/wayland-client-core.h
   usr/include/wayland-client-protocol.h usr/include/wayland-cursor.h
   usr/include/wayland-util.h usr/include/wayland-version.h'
mv "$out.new" "$out"
