#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Sign programs and DLLs for Windows.
#
#   tools/sign-windows.sh FILE...
#
# It needs Java, and these variables:
#
#   SIGN_KEYSTORE     The address of Azure Artifact Signing, for example
#                     eus.codesigning.azure.net, or the path of a key file.
#   SIGN_ALIAS        ACCOUNT/PROFILE, or the name of the key in the file.
#   SIGN_PASSWORD     The access token of Azure, or the password of the file.
#   SIGN_STORETYPE    The type of the keystore. Without it, Azure.
#   SIGN_TIMESTAMP    The timestamp server. "none" is only for a test.
#
# The script gets the program Jsign and does not use it if its checksum is not
# correct. Refer to docs/release.md.
set -euo pipefail
[ $# -gt 0 ] || { echo "usage: tools/sign-windows.sh FILE..." >&2; exit 2; }
: "${SIGN_KEYSTORE:?}" "${SIGN_ALIAS:?}" "${SIGN_PASSWORD:?}"
version=7.7
checksum=61045bff112a523422fc0a8aa90b45c3606666608ad07b180809adc25dea4db1
jar=${RUNNER_TEMP:-${TMPDIR:-/tmp}}/jsign-$version.jar
if ! echo "$checksum  $jar" | sha256sum --check --status 2>/dev/null; then
  curl -fsSL --retry 3 -o "$jar" "https://github.com/ebourg/jsign/releases/download/$version/jsign-$version.jar"
  echo "$checksum  $jar" | sha256sum --check --status || { echo "error: $jar is not correct" >&2; exit 1; }
fi
time=(--tsaurl "${SIGN_TIMESTAMP:-http://timestamp.acs.microsoft.com}" --tsmode RFC3161)
[ "${SIGN_TIMESTAMP:-}" != none ] || time=()
# The variable keeps the password out of the list of processes.
export SIGN_PASSWORD
java -jar "$jar" --storetype "${SIGN_STORETYPE:-TRUSTEDSIGNING}" --keystore "$SIGN_KEYSTORE" --alias "$SIGN_ALIAS" \
  --storepass env:SIGN_PASSWORD --alg SHA-256 --name OpenPCOMM --url https://openpcomm.github.io \
  "${time[@]}" "$@"
