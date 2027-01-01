#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Install the version of Emscripten that builds the web page.
#
#   tools/setup-web.sh DIRECTORY
#
#   DIRECTORY   The place for Emscripten. Set EMSDK to this directory.
set -eu
directory=$1
version=$(cat "$(dirname "$0")/../web/emsdk-version.txt")
# A cache can have the correct version.
if [ -e "$directory/upstream/emscripten/emcc" ]; then
  exit 0
fi
git clone --depth 1 --branch "$version" https://github.com/emscripten-core/emsdk "$directory"
"$directory/emsdk" install "$version"
"$directory/emsdk" activate "$version"
rm -rf "$directory/downloads"
