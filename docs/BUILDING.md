# Building from source

Build the Debian and Fedora packages and run the tests from a fresh upstream checkout. The v2.26.5
tag still reports version 2.26.4, so both packages use **2.26.4-ikev2.6**.

## Contents
| Path | What |
|---|---|
| `patches/0001…0009-*.patch` | `git format-patch v2.26.5..ikev2` — apply in order with `git am -3` on top of upstream tag `v2.26.5` (0008 adds the IKEv2 interface to the NetworkManager drop-in and route filter that 2.26 introduced; 0009 adds Terminate Sockets) |
| `docker/Dockerfile.builder-go125` | Go 1.25.14 overlay for the upstream builder image (`--build-arg BASE=<upstream image>`) |
| `docker/Dockerfile.host-like` | Test image: `ubuntu:26.10` + strongSwan 6.0.7 (`charon-systemd`) |
| `docker/Dockerfile.jammy` | Test image: `ubuntu:22.04` + strongSwan 5.9.5 (plain `charon` and `charon-systemd`) |
| `docker/Dockerfile.fedora-*` | RPM build image and Fedora 43/44 test image |
| `docker/Dockerfile.dnf` | Tooling for signing the Fedora RPM and generating DNF repository metadata |
| `rpm/windscribe.spec` | Fedora dependency declarations, package files and install scripts |
| `scripts/ci-build.sh` | Build the app and both packages, then run unit, install and leak tests |
| `tests/` | Standalone copies of the test harness (the same files are added to the repo by the patches under `tools/linux-ikev2-tests/`) |

## One command
```bash
WORKSPACE=$PWD/work ./scripts/ci-build.sh v2.26.5
```
The output in `work/out/` includes `windscribe_2.26.4-ikev2.6_amd64.deb`,
`windscribe-2.26.4-1.ikev2.6.x86_64.rpm`, and `SHA256SUMS`. Logs are in `work/logs/`. The command exits
with an error if a patch, build step or test fails.

Release signing and publication run separately in GitHub Actions. See [RELEASING.md](RELEASING.md).

## Build the RPM from an existing IKEv2 package

Put a verified project `.deb` for `amd64` in `work/out`. The RPM recipe takes the app payload from that
package and adds Fedora dependencies and installation scripts.

```bash
docker build -t ws-fedora-rpm -f docker/Dockerfile.fedora-rpm docker
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$PWD:/src:ro" -v "$PWD/work/out:/packages" ws-fedora-rpm \
    /src/scripts/build-fedora-rpm.sh /packages/windscribe_2.26.4-ikev2.6_amd64.deb /packages
```

## Exact steps (what the script runs)
```bash
git clone https://github.com/Windscribe/Desktop-App.git && cd Desktop-App
git checkout -b ikev2 v2.26.5                       # commit b3f0f96718074fb3ea23eff891358bc81b70390d
git -c user.name=ci -c user.email=ci@localhost am -3 ../patches/*.patch
git clone https://github.com/Windscribe/ws-vcpkg-registry.git ../ws-vcpkg-registry
docker build --network host -t ws-builder .         # upstream Dockerfile: ubuntu:22.04, CMake 3.29.6, Go 1.22.5
docker build --network host --build-arg BASE=ws-builder -t ws-builder-go125 -f docker/Dockerfile.builder-go125 docker
# in ws-builder-go125, workspace mounted at /w, HOME=/w/.dockerhome, VCPKG_ROOT=/w/vcpkg, as the runner's uid:
/w/ws-vcpkg-registry/install-vcpkg/vcpkg_install.sh /w/vcpkg
cd Desktop-App/tools/deps && ./install_wstunnel
cd Desktop-App/tools && ./build_all --dev-mode --build-tests
# unit tests (docker run --network none):
tools/linux-ikev2-tests/run_unit_tests.sh <build dir>
# leak/safety tests (docker run --network none --cap-add NET_ADMIN --cap-add SYS_ADMIN):
SRC=… ITEST_DIR=… OUT=… tools/linux-ikev2-tests/build_controller_itest.sh   # in the builder
docker run … ws-itest-host  bash /it/run_controller_itest.sh   (CHARON=/usr/sbin/charon-systemd)
docker run … ws-itest-jammy bash /it/run_controller_itest.sh   (CHARON=/usr/lib/ipsec/charon)
# Build the Fedora RPM from the Debian package as shown above.
# Install it in Fedora 43 and 44 using Dockerfile.fedora-test, then run the same sealed
# controller tests against the Fedora strongSwan package.
```

## Versions used for the current build
| Item | Version |
|---|---|
| Upstream | Windscribe/Desktop-App tag `v2.26.5` (lightweight, unsigned tag) |
| Builder base | `ubuntu:22.04` (upstream `Dockerfile`; digest at build time `sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb`) |
| Go | 1.25.14 (`a21ae5633a269bcd7e90cf767e48225633795e99d831742cbf3397064fee7712`) — **required**: upstream pins 1.22.5 but amneziawg-go needs ≥ 1.25 |
| CMake | 3.29.6 in the image; vcpkg additionally downloads CMake 4.4.3 for itself |
| vcpkg | Windscribe/ws-vcpkg-registry `3012065313af1adf459932c2b971d49ef25a49e3` → vcpkg commit `0699a19d0c6386247ce50d4dedbb8217d484d536` (Qt 6.12.0, Boost 1.92.0, …) |
| Test image (new) | `ubuntu:26.10` (`sha256:29ac5e68db830ab61b7d77c1ffdb78c73f0631de88a5d77bf4399868f64f38dd`), strongSwan 6.0.7-1ubuntu3, iproute2 7.2.0, nftables 1.1.6 |
| Test image (old) | `ubuntu:22.04`, strongSwan 5.9.5-2ubuntu2.8, iproute2 5.15.0 |

## Runner requirements and expectations
- Docker with permission to run `--cap-add NET_ADMIN --cap-add SYS_ADMIN` containers (GitHub-hosted
  `ubuntu-latest` runners allow this) and a kernel with XFRM interfaces (`CONFIG_XFRM_INTERFACE`).
- ~25 GB free disk. Cold build ≈ 45–60 min (Qt/Boost via vcpkg); with the vcpkg binary cache
  (`$WORKSPACE/.dockerhome/.cache/vcpkg`) restored, a few minutes. Cache that directory (and
  `$WORKSPACE/vcpkg/downloads`) between runs, e.g. with `actions/cache`.
- Outbound internet during the build (apt, vcpkg sources, Go modules). Tests run with networking off.
- The leak/safety tests take ≈ 6–8 min per test image (they include a 35 s rekey test and a
  ~45 s server-outage/DPD test).

## Caveats
- Patch **0006** makes the in-app updater refuse to install official updates (they would remove IKEv2)
  and shows: "This is a custom IKEv2 build. Get updates from
  https://github.com/linxen-labs-extra/windscribe_extra_linux/releases instead of installing the official update
  (that would remove IKEv2)." The GUI and CLI both show it.
- The package version suffix is set in `cmake/packaging_linux.cmake` (`WS_DEB_VERSION_SUFFIX "-ikev2.6"`).
- Upstream tags are not signed; verify the checkout by commit hash (above) if that matters.
- Local builds use `--dev-mode` and produce unsigned packages. GitHub Actions signs the release RPM
  when the project signing key is available.
