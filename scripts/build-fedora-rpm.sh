#!/bin/bash
# Run in Dockerfile.fedora-rpm with the freshly built custom Debian package as input.
set -euo pipefail

deb=${1:?Usage: build-fedora-rpm.sh PACKAGE.deb OUTPUT_DIRECTORY}
output=${2:?Usage: build-fedora-rpm.sh PACKAGE.deb OUTPUT_DIRECTORY}
repo=$(cd "$(dirname "$0")/.." && pwd)
version=$(dpkg-deb -f "$deb" Version)
if [[ $(dpkg-deb -f "$deb" Package) != windscribe || $(dpkg-deb -f "$deb" Architecture) != amd64 ||
      ! "$version" =~ ^([0-9]+\.[0-9]+\.[0-9]+)-(ikev2\.[0-9]+)$ ]]; then
    echo "Expected an amd64 Windscribe IKEv2 package, got $deb ($version)" >&2
    exit 1
fi
app_version=${BASH_REMATCH[1]}
# A numeric prefix makes the RPM newer than upstream's release 0 of the same app version.
release=1.${BASH_REMATCH[2]}

topdir=$(mktemp -d)
trap 'rm -rf "$topdir"' EXIT
mkdir -p "$topdir/SOURCES" "$topdir/payload" "$output"
dpkg-deb -x "$deb" "$topdir/payload"
tar -C "$topdir/payload" -cf "$topdir/SOURCES/windscribe.tar" .
rpmbuild -bb --target x86_64 --define "_topdir $topdir" --define "_rpmformat 4" \
    --define "app_version $app_version" --define "ikev2_release $release" "$repo/rpm/windscribe.spec"
cp "$topdir/RPMS/x86_64/windscribe-$app_version-$release.x86_64.rpm" "$output/"
