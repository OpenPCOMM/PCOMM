#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Make the release for the version in CMakeLists.txt, if it does not exist.
#
#   tools/publish-release.sh FILES
#
#   FILES   The directory with the files and SHA256SUMS.
#
# GitHub Actions sets GITHUB_REPOSITORY, GITHUB_SHA and GH_TOKEN. Set DRY_RUN
# to show the command only.
set -euo pipefail
files=${1:?usage: tools/publish-release.sh FILES}
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^project(.* VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")
version=${version%.0}  # The name of version 1.0.0 is 1.0.
tag=v$version
export GH_REPO=${GITHUB_REPOSITORY:-OpenPCOMM/PCOMM}
if [ "${version%%.*}" = 0 ]; then
  echo "Version $version has no release."
  exit 0
fi
(cd "$files" && sha256sum --check --quiet SHA256SUMS)
if [ -z "${DRY_RUN:-}" ] && gh release view "$tag" > /dev/null 2>&1; then
  echo "The release $tag exists."
  exit 0
fi
notes=$(mktemp)
trap 'rm "$notes"' EXIT
cat "$root/.github/release.md" "$root/.github/release-files.md" > "$notes"
${DRY_RUN:+echo} gh release create "$tag" "$files"/* --target "${GITHUB_SHA:?}" --title "OpenPCOMM $version" \
  --notes-file "$notes" --latest
