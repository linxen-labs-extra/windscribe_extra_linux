#!/bin/bash
# Builds the custom Windscribe IKEv2 packages from a fresh upstream checkout and tests them.
# Meant for a CI runner with Docker (e.g. GitHub Actions ubuntu-latest).
#
#   scripts/ci-build.sh [UPSTREAM_TAG]        default tag: v2.26.5 (the base the patches were made on)
#
# Environment:
#   WORKSPACE   where to check out and build (default: ./work). ~25 GB free space recommended.
#
# Output: $WORKSPACE/out/ contains the .deb, .rpm and SHA256SUMS. Logs are in $WORKSPACE/logs/.
set -euo pipefail

TAG="${1:-v2.26.5}"
EXPORT="$(cd "$(dirname "$0")/.." && pwd)"
W="$(mkdir -p "${WORKSPACE:-$PWD/work}" && cd "${WORKSPACE:-$PWD/work}" && pwd)"
LOGS="$W/logs"
mkdir -p "$LOGS" "$W/out" "$W/testbin" "$W/.dockerhome"
PACKAGES=$(mktemp -d "$W/packages.XXXXXX")
trap 'rm -rf "$PACKAGES"' EXIT

step() { echo; echo "==> $*"; }

step "Upstream source $TAG + IKEv2 patch set"
rm -rf "$W/Desktop-App"
git clone --quiet https://github.com/Windscribe/Desktop-App.git "$W/Desktop-App"
git -C "$W/Desktop-App" checkout --quiet -b ikev2 "$TAG"
git -C "$W/Desktop-App" -c user.name="ci" -c user.email="ci@localhost" am -3 --quiet "$EXPORT"/patches/*.patch
echo "applied $(ls "$EXPORT"/patches/*.patch | wc -l) patches"

step "vcpkg registry"
[ -d "$W/ws-vcpkg-registry" ] || git clone --quiet https://github.com/Windscribe/ws-vcpkg-registry.git "$W/ws-vcpkg-registry"

step "Builder image: upstream Dockerfile (ubuntu:22.04) + Go 1.25 overlay"
docker build --network host -t ws-builder "$W/Desktop-App" > "$LOGS/01-docker-builder.log" 2>&1
docker build --network host --build-arg BASE=ws-builder -t ws-builder-go125 \
    -f "$EXPORT/docker/Dockerfile.builder-go125" "$EXPORT/docker" > "$LOGS/02-docker-go.log" 2>&1

# Runs a command in the builder as the current user. The workspace is mounted both at /w (vcpkg paths)
# and at its own path (so git worktrees/absolute paths resolve). --network host avoids creating a
# docker bridge interface; the build needs internet for vcpkg/go downloads.
inb() {
    docker run --rm --network host --user "$(id -u):$(id -g)" -e HOME=/w/.dockerhome -e VCPKG_ROOT=/w/vcpkg \
        -v "$W:/w" -v "$W:$W" -w /w ws-builder-go125 /bin/bash -c "$*" </dev/null
}

step "vcpkg"
inb "/w/ws-vcpkg-registry/install-vcpkg/vcpkg_install.sh /w/vcpkg" > "$LOGS/03-vcpkg.log" 2>&1

# Up to v2.25 wstunnel had its own installer; from v2.26 it comes from vcpkg with the other libraries.
if [ -x "$W/Desktop-App/tools/deps/install_wstunnel" ]; then
    step "wstunnel dependency"
    inb "cd $W/Desktop-App/tools/deps && ./install_wstunnel" > "$LOGS/04-wstunnel.log" 2>&1
else
    step "wstunnel dependency: provided by vcpkg in this version"
fi

step "Build (build_all --dev-mode --build-tests)"
inb "cd $W/Desktop-App/tools && ./build_all --dev-mode --build-tests" > "$LOGS/05-build.log" 2>&1
DEB=$(ls "$W"/Desktop-App/build-exe/windscribe_*_amd64.deb | head -1)
VER=$(dpkg-deb -f "$DEB" Version)
cp "$DEB" "$PACKAGES/windscribe_${VER}_amd64.deb"

T="$W/Desktop-App/tools/linux-ikev2-tests"

step "Unit tests (sealed: --network none)"
# The test binaries link shared libraries from vcpkg (e.g. OpenSSL's libcrypto). Their run paths can point
# at /w (where the builder sees the workspace), so mount the workspace there too, and also put every
# directory that holds such a library on LD_LIBRARY_PATH.
TEST_LIBS=$( { find "$W" -name 'lib*.so*' -not -path '*/debug/*' -not -path '*/buildtrees/*' \
    -not -path '*/packages/*' -not -path "$W/.dockerhome/*" -not -path "$W/testbin/*" \
    -printf '%h\n' 2>/dev/null || true; } | sort -u | paste -sd: -)
echo "test library path: ${TEST_LIBS:-(none found)}"
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp -e LD_LIBRARY_PATH="$TEST_LIBS" \
    -v "$W:/w" -v "$W:$W" ws-builder-go125 \
    bash "$T/run_unit_tests.sh" "$W/Desktop-App/build" </dev/null 2>&1 | tee "$LOGS/06-unit-tests.log" \
    | grep -E "^=== |FAILED|SKIPPED|unit tests:|Totals|all tests passed"

step "IKEv2 leak/safety tests (sealed: --network none, own network namespaces)"
inb "SRC=$W/Desktop-App/src ITEST_DIR=$T OUT=/w/testbin bash $T/build_controller_itest.sh" > "$LOGS/07-itest-build.log" 2>&1
docker build --network host -t ws-itest-host -f "$T/Dockerfile.host-like" "$T" > "$LOGS/08-itest-image-host.log" 2>&1
docker build --network host -t ws-itest-jammy -f "$T/Dockerfile.jammy" "$T" > "$LOGS/08-itest-image-jammy.log" 2>&1
rc=0
for img in host jammy; do
    charon=/usr/sbin/charon-systemd
    [ "$img" = jammy ] && charon=/usr/lib/ipsec/charon
    if docker run --rm --network none --cap-add NET_ADMIN --cap-add SYS_ADMIN -e CHARON=$charon \
           -v "$W/testbin:/t:ro" -v "$T:/it:ro" "ws-itest-$img" bash /it/run_controller_itest.sh \
           </dev/null > "$LOGS/09-itest-$img.log" 2>&1; then
        echo "$img: $(grep -c 'ITEST .* PASSED' "$LOGS/09-itest-$img.log") scenarios passed"
    else
        echo "$img: FAILED"; grep -E 'ITEST|FAILED line' "$LOGS/09-itest-$img.log" || true
        rc=1
    fi
done
if [ "$rc" -ne 0 ]; then
    exit "$rc"
fi

step "Build the Fedora RPM"
docker build --network host -t ws-fedora-rpm -f "$EXPORT/docker/Dockerfile.fedora-rpm" "$EXPORT/docker" \
    > "$LOGS/10-fedora-build-image.log" 2>&1
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$EXPORT:/src:ro" -v "$PACKAGES:/packages" ws-fedora-rpm \
    /src/scripts/build-fedora-rpm.sh "/packages/windscribe_${VER}_amd64.deb" /packages \
    > "$LOGS/11-fedora-rpm.log" 2>&1

step "Fedora RPM installation and sealed IKEv2 tests"
for fedora in 43 44; do
    docker build --network host -t "ws-fedora-test:$fedora" --build-arg "FEDORA_VERSION=$fedora" \
        --build-context "packages=$PACKAGES" -f "$EXPORT/docker/Dockerfile.fedora-test" "$EXPORT/docker" \
        > "$LOGS/12-fedora-$fedora-install.log" 2>&1
    if docker run --rm --network none --cap-add NET_ADMIN --cap-add SYS_ADMIN \
           -v "$W/testbin:/t:ro" -v "$T:/it:ro" "ws-fedora-test:$fedora" bash -ec '
               rpm -V windscribe
               test -x /usr/sbin/charon-systemd
               systemctl is-enabled --quiet windscribe-helper.service
               for bin in Windscribe helper windscribe-cli windscribeopenvpn windscribewstunnel; do
                   libraries=$(ldd "/opt/windscribe/$bin")
                   if [[ "$libraries" == *"not found"* ]]; then
                       printf "%s\n%s\n" "$bin" "$libraries" >&2
                       exit 1
                   fi
               done
               bash /it/run_controller_itest.sh
               rpm -e windscribe
               test ! -e /usr/bin/windscribe-cli
           ' </dev/null > "$LOGS/13-fedora-$fedora-itest.log" 2>&1; then
        echo "Fedora $fedora: $(grep -c 'ITEST .* PASSED' "$LOGS/13-fedora-$fedora-itest.log") scenarios passed"
    else
        echo "Fedora $fedora: FAILED"
        tail -60 "$LOGS/13-fedora-$fedora-itest.log"
        rc=1
    fi
done
if [ "$rc" -ne 0 ]; then
    exit "$rc"
fi

(cd "$PACKAGES" && sha256sum ./*.deb ./*.rpm > SHA256SUMS && cat SHA256SUMS)
rm -f "$W/out/"windscribe_*_amd64.deb "$W/out/"windscribe-*-1.ikev2.*.x86_64.rpm
mv "$PACKAGES/"* "$W/out/"
