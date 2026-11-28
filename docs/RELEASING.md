# Releasing

Releases are made by the [build workflow](../.github/workflows/build.yml). Nobody uploads a `.deb` by hand.

## When a release is made

- **Daily, at 04:23 UTC**, the workflow looks up the newest official Windscribe version. If no release
  exists yet for that version with the current patches, it builds one.
- **By hand**: *Actions → Build Windscribe with IKEv2 → Run workflow*. `tag` picks a Windscribe version
  (for example `v2.25.8`; empty means the newest). `force` builds again even if that build already exists
  or already failed.

Only runs on `main` publish releases or open issues. Runs on other branches build and test only, so a
pull request can be checked safely.

## Release names and versions

- **Release tag**: `ikev2-<windscribe version>-p<hash>`, for example `ikev2-2.25.8-p1a2b3c4d`. The hash
  covers `patches/`, `docker/` and `scripts/ci-build.sh`, so any change to what gets built produces a new
  release, even for the same Windscribe version.
- **Package version**: `<windscribe version>-ikev2.<n>`, for example `2.25.8-ikev2.5`. `<n>` is set by
  `WS_DEB_VERSION_SUFFIX` in `cmake/packaging_linux.cmake` (patched), and goes up when the patches change
  in a way users should upgrade for. Because `2.25.8-ikev2.5` sorts above `2.25.8`, `apt` treats this
  package as newer than the official one of the same version.

## What a release contains

- `windscribe_<version>_amd64.deb`
- `SHA256SUMS`
- The signed apt repository files (`Packages`, `Release`, `InRelease`, `Release.gpg`) and the public key,
  added by the [apt workflow](../.github/workflows/apt.yml) (see [APT.md](APT.md))
- Release notes with install steps, test results and checksums, and a link to the [changelog](../CHANGELOG.md)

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
