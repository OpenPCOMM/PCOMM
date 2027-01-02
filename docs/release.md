# Releases

Each commit on `main` changes the files of the pre-release
[latest-build](https://github.com/OpenPCOMM/PCOMM/releases/tag/latest-build).
A new version also makes a release that does not change.

## Make a release

1. Change the version in `CMakeLists.txt` and in
   `core/include/openpcomm/version.h`. If the web page changed, change `web/VERSION`.
2. Change the text in `.github/release.md` if it is necessary.
3. Merge the pull request.

CI builds all programs, tests them and makes the release with the tag
`vVERSION`. It does nothing if the release exists. Versions before 1.0 have no
release.

## Examine a file

Each release has the checksums in `SHA256SUMS`. GitHub also has an attestation
for each file. It shows the workflow and the commit that made the file:

    gh attestation verify openpcomm-setup.exe --repo OpenPCOMM/PCOMM

## Sign the Windows files

The Windows files have no signature until the repository has a signing
account. Then CI signs the programs, the DLLs, the setup program and the
uninstaller. It uses
[Azure Artifact Signing](https://learn.microsoft.com/azure/artifact-signing/).

1. Make an Artifact Signing account and a certificate profile for public
   trust in Azure. Microsoft examines your identity first.
2. Register an application in Microsoft Entra. Add a federated credential for
   the repository `OpenPCOMM/PCOMM` and the branch `main`. The repository keeps
   no secret.
3. Give the application the role `Artifact Signing Certificate Profile Signer`
   for the profile.
4. Add these variables to the repository, in `Settings > Secrets and variables
   > Actions > Variables`:

| Variable | Value |
| --- | --- |
| `SIGNING_ENDPOINT` | The address of the region without `https://`, for example `eus.codesigning.azure.net` |
| `SIGNING_ACCOUNT` | The name of the signing account |
| `SIGNING_PROFILE` | The name of the certificate profile |
| `SIGNING_CLIENT` | The number of the application (client ID) |
| `SIGNING_TENANT` | The number of the directory (tenant ID) |
| `SIGNING_SUBSCRIPTION` | The number of the Azure subscription |

5. Remove the sentence about the missing signature from `.github/release.md`
   and `.github/latest-build.md`.

To sign files on your computer, refer to `tools/sign-windows.sh`. It also uses
a key file, which is sufficient for a test.

## Licenses

[THIRD-PARTY.md](../THIRD-PARTY.md) has a list of the code from other projects.
`tools/collect-licenses.sh` puts the full texts into each package. When you add
a library, change the two files.
