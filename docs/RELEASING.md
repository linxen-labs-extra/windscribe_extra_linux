# Releasing

The [build workflow](../.github/workflows/build.yml) publishes the Debian and Fedora packages together,
then updates the APT and DNF repositories.

## When a release is made

- **Daily, at 04:23 UTC**, the workflow looks up the newest official Windscribe version. If upstream's
  latest release predates the version this project already ships, the workflow uses the version this
  project ships. If no release exists for the selected version with the current patches, it builds one.
- **By hand**: *Actions → Build Windscribe with IKEv2 → Run workflow*. `tag` picks a Windscribe version
  (for example `v2.25.8`; empty means the newest). `force` builds again even if that build already exists
  or already failed.

Only runs on `main` publish releases or open issues. Runs on other branches build and test only, so a
pull request can be checked safely.

## Release names and versions

- **Release tag**: `ikev2-<windscribe version>-p<hash>`, for example `ikev2-2.25.8-p1a2b3c4d`. The hash
  covers `patches/`, `docker/`, `scripts/ci-build.sh`, `scripts/build-fedora-rpm.sh`, `scripts/dnf-repo.sh`,
  `rpm/windscribe.spec`, and the project public key. Packaging or key changes produce a new release
  even for the same Windscribe version.
- **Package version**: `<windscribe version>-ikev2.<n>`, for example `2.25.8-ikev2.5`. `<n>` is set by
  `WS_DEB_VERSION_SUFFIX` in `cmake/packaging_linux.cmake` (patched), and goes up when the patches change
  in a way users should upgrade for. Because `2.25.8-ikev2.5` sorts above `2.25.8`, `apt` treats this
  package as newer than the official one of the same version.
- Fedora uses the same app version and prefixes the Debian revision with `1.`, for example
  `windscribe-2.26.4-1.ikev2.6.x86_64.rpm`. The numeric prefix sorts above the official RPM's `0` release.

## What a release contains

- `windscribe_<version>_amd64.deb`
- `windscribe-<version>-1.ikev2.<n>.x86_64.rpm`, signed when the project key is configured
- `SHA256SUMS`
- The signed apt repository files (`Packages`, `Release`, `InRelease`, `Release.gpg`) and the public key,
  added by the [apt workflow](../.github/workflows/apt.yml) (see [APT.md](APT.md))
- Release notes with install steps, test results and checksums, and a link to the [changelog](../CHANGELOG.md)

The [DNF workflow](../.github/workflows/dnf.yml) publishes signed metadata to the `dnf-repo` branch.
The metadata points to the signed RPM on the latest release. Forced rebuilds reuse an existing signed
RPM at that release URL so that earlier metadata continues to verify. See [DNF.md](DNF.md) for instructions.

## Checklist when changing the patches

1. Update the patches (see [CONTRIBUTING.md](../CONTRIBUTING.md)).
2. Bump `WS_DEB_VERSION_SUFFIX` if the change matters to users.
3. Add an entry under **Unreleased** in [CHANGELOG.md](../CHANGELOG.md).
4. Open a pull request. Its test build must pass.
5. After merging, the next daily run (or a manual run on `main`) publishes the release. Move the changelog
   entry under the new version.

## When a build fails

The workflow opens an issue labelled `build-failure` with the failing step and the end of the log. It does
not retry the same build every day until that issue is closed or a fix changes the patch hash. A
successful build of the same release closes the issue automatically.
