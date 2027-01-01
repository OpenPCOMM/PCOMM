#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Put files into the pre-release "latest-build" of a repository.
#
#   publish.sh FILES NOTES
#
#   FILES   The directory with the files. The script adds SHA256SUMS.
#   NOTES   The file with the text of the release, in Markdown.
#
# GitHub Actions sets GITHUB_REPOSITORY and GITHUB_SHA. The script does
# nothing if the release already has the files of a newer commit.
set -euo pipefail
files=${1:?usage: publish.sh FILES NOTES}
notes=${2:?usage: publish.sh FILES NOTES}
tag=latest-build
export GH_REPO=$GITHUB_REPOSITORY
refs=repos/$GITHUB_REPOSITORY/git

# The API finds all tags that start with the name, so select the exact one.
published=$(gh api "$refs/matching-refs/tags/$tag" \
  --jq ".[] | select(.ref == \"refs/tags/$tag\") | .object.sha")
if [ -z "$published" ]; then
  gh api "$refs/refs" -f ref="refs/tags/$tag" -f sha="$GITHUB_SHA" --silent
else
  # The build of an older commit can end after the build of a newer one.
  state=$(gh api "repos/$GITHUB_REPOSITORY/compare/$published...$GITHUB_SHA" --jq .status)
  if [ "$state" = behind ]; then
    echo "The release already has the newer commit $published."
    exit 0
  fi
  gh api -X PATCH "$refs/refs/tags/$tag" -f sha="$GITHUB_SHA" -F force=true --silent
fi

(cd "$files" && rm -f SHA256SUMS && sha256sum -- * > ../SHA256SUMS && mv ../SHA256SUMS .)
title="Latest build, $(date -u +%Y-%m-%d) (${GITHUB_SHA:0:7})"
if ! gh release view "$tag" > /dev/null 2>&1; then
  gh release create "$tag" "$files"/* --verify-tag --prerelease --title "$title" --notes-file "$notes"
  exit 0
fi
gh release upload "$tag" "$files"/* --clobber
gh release edit "$tag" --prerelease --title "$title" --notes-file "$notes"

# Remove the files that the build does not make now.
gh release view "$tag" --json assets --jq '.assets[].name' | while read -r name; do
  [ -e "$files/$name" ] || gh release delete-asset "$tag" "$name" --yes
done
