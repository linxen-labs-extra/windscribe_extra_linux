#!/bin/bash
set -euo pipefail
export LC_ALL=C

usage() {
    echo 'Usage: dnf-repo.sh {sign-rpm|verify-rpm} PACKAGE.rpm | make-metadata REPO_DIRECTORY RELEASE_ASSET_BASE_URL' >&2
    exit 2
}

mode=${1:-}
case "$mode" in
    sign-rpm|verify-rpm) [[ $# -eq 2 ]] || usage ;;
    make-metadata) [[ $# -eq 3 ]] || usage ;;
    *) usage ;;
esac
project=$(cd "$(dirname "$0")/.." && pwd)
public_key="$project/apt/windscribe-extra.asc"
export GNUPGHOME
GNUPGHOME=$(mktemp -d)
trap 'gpgconf --kill gpg-agent 2>/dev/null || true; rm -rf "$GNUPGHOME"' EXIT
if [[ "$mode" != verify-rpm ]]; then
    : "${APT_SIGNING_KEY:?Set APT_SIGNING_KEY to the armored project signing key}"
    fingerprint=$(gpg --batch --with-colons --show-keys "$public_key" | awk -F: '$1 == "fpr" && !seen {print $10; seen = 1}')
    [[ -n "$fingerprint" ]]
    printf '%s\n' "$APT_SIGNING_KEY" | gpg --batch --quiet --import
    unset APT_SIGNING_KEY
fi

rpm_db="$GNUPGHOME/rpmdb"
mkdir "$rpm_db"
rpmkeys --dbpath "$rpm_db" --import "$public_key"

verify_rpm() {
    local result
    result=$(rpmkeys --dbpath "$rpm_db" --checksig "$1") || return 1
    printf '%s\n' "$result"
    if [[ "$result" == *'digests OK' ]]; then
        echo 'The Fedora package is unsigned.' >&2
        return 3
    fi
    if [[ "$result" != *'signatures OK' ]]; then
        echo 'The Fedora package must have a valid project signature.' >&2
        return 1
    fi
    [[ $(rpm --dbpath "$rpm_db" -qp --qf '%{NAME}:%{ARCH}' "$1") == windscribe:x86_64 ]]
}

case "$mode" in
    verify-rpm) verify_rpm "$2" ;;
    sign-rpm)
        rpmsign --define '_openpgp_sign gpg' --define "_gpg_name $fingerprint" \
            --define '_gpg_digest_algo sha256' --addsign "$2"
        verify_rpm "$2"
        ;;
    make-metadata)
        shopt -s nullglob
        packages=("$2"/*.rpm)
        if [[ ${#packages[@]} -ne 1 ]]; then
            echo 'Expected exactly one Fedora package.' >&2
            exit 1
        fi
        verify_rpm "${packages[0]}"
        createrepo_c --no-database --checksum sha256 --baseurl "$3" "$2"
        metadata="$2/repodata/repomd.xml"
        gpg --batch --yes --local-user "$fingerprint" --digest-algo SHA512 \
            --armor --detach-sign --output "$metadata.asc" "$metadata"
        gpg --batch --dearmor < "$public_key" > "$GNUPGHOME/project.gpg"
        gpgv --keyring "$GNUPGHOME/project.gpg" "$metadata.asc" "$metadata"
        ;;
esac
