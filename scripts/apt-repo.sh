#!/bin/bash
# Turns a directory holding the release .deb into a signed flat apt repository:
# Packages, Packages.gz, Release, Release.gpg and InRelease next to the .deb.
#
# usage: APT_SIGNING_KEY="<armored private key>" scripts/apt-repo.sh <dir>
#
# The files are uploaded to each GitHub release, so the apt source
#   https://github.com/<owner>/<repo>/releases/latest/download ./
# always serves the newest build. See docs/APT.md.
set -euo pipefail

dir=${1:?usage: apt-repo.sh <dir>}
: "${APT_SIGNING_KEY:?APT_SIGNING_KEY (armored private key) is not set}"
cd "$dir"
ls ./*.deb > /dev/null

export GNUPGHOME
GNUPGHOME=$(mktemp -d)
trap 'gpgconf --kill gpg-agent 2>/dev/null || true; rm -rf "$GNUPGHOME"' EXIT
printf '%s\n' "$APT_SIGNING_KEY" | gpg --batch --quiet --import
key=$(gpg --batch --with-colons --list-secret-keys | awk -F: '/^fpr/ {print $10; exit}')
echo "signing with key $key"

apt-ftparchive packages . > Packages
gzip -9nc Packages > Packages.gz
apt-ftparchive \
    -o APT::FTPArchive::Release::Origin=windscribe_extra_linux \
    -o APT::FTPArchive::Release::Label=windscribe_extra_linux \
    -o APT::FTPArchive::Release::Suite=stable \
    -o APT::FTPArchive::Release::Codename=stable \
    -o APT::FTPArchive::Release::Architectures=amd64 \
    -o APT::FTPArchive::Release::Description="Windscribe for Linux with IKEv2 (unofficial)" \
    release . > Release.tmp
mv Release.tmp Release
rm -f InRelease Release.gpg
gpg --batch --yes --local-user "$key" --digest-algo SHA512 --clearsign -o InRelease Release
gpg --batch --yes --local-user "$key" --digest-algo SHA512 --armor --detach-sign -o Release.gpg Release

# Self-check: the signatures verify against the exported public key.
gpg --batch --export "$key" > "$GNUPGHOME/pub.gpg"
gpgv --keyring "$GNUPGHOME/pub.gpg" InRelease
gpgv --keyring "$GNUPGHOME/pub.gpg" Release.gpg Release
echo "apt repository files:"; ls -l Packages Packages.gz Release Release.gpg InRelease
