#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
#
# Install Ubuntu packages in CI. Keep the package files in a directory that
# the workflow puts in its cache.
#
#   tools/ci-packages.sh CACHE_DIR PACKAGE...
set -eu
cache=$1
shift
case " $* " in *:i386*) sudo dpkg --add-architecture i386 ;; esac
mkdir -p "$cache/partial"
sudo apt-get update -qq
sudo apt-get install -y -qq --no-install-recommends \
  -o Dir::Cache::archives="$cache" -o APT::Keep-Downloaded-Packages=true "$@"
sudo chown -R "$(id -u):$(id -g)" "$cache"
rm -rf "$cache/partial" "$cache/lock"
