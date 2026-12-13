# Windscribe for Linux, with IKEv2

[![Build](https://github.com/linxen-labs-extra/windscribe_extra_linux/actions/workflows/build.yml/badge.svg)](https://github.com/linxen-labs-extra/windscribe_extra_linux/actions/workflows/build.yml)
[![Latest release](https://img.shields.io/github/v/release/linxen-labs-extra/windscribe_extra_linux?label=release)](https://github.com/linxen-labs-extra/windscribe_extra_linux/releases/latest)
[![License: GPL v2](https://img.shields.io/badge/license-GPL--2.0-blue.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-Linux%20x86__64%20(.deb%20%7C%20.rpm)-lightgrey)

An unofficial build of the [Windscribe desktop app](https://github.com/Windscribe/Desktop-App) for Debian, Ubuntu, and Fedora
that adds the **IKEv2** protocol and **Terminate Sockets**, which the official Linux app does not offer. IKEv2 shows up in the
protocol list and works the same way it does in the Windows and macOS apps.

This repository holds only a small set of patches and the build tooling. Every release is built
automatically from the official, unmodified Windscribe source with those patches on top, then tested
before it is published.

> [!IMPORTANT]
> This project is not affiliated with, endorsed by, or supported by Windscribe Limited.
> "Windscribe" is a trademark of its owner and is used here only to describe what the software is built from.
> Please report problems with these builds [here](../../issues), not to Windscribe support.

## Contents

- [Features](#features)
- [Requirements](#requirements)
- [Installation](#installation)
- [Usage](#usage)
- [Updating](#updating)
- [Going back to the official app](#going-back-to-the-official-app)
- [How it works](#how-it-works)
- [Repository layout](#repository-layout)
- [Building from source](#building-from-source)
- [Contributing](#contributing)
- [Security](#security)
- [License](#license)

## Features

- **IKEv2** in *Preferences → Connection → Protocol*, using the same IKE proposals as the Windows and macOS apps.
- Works with the app's **firewall / kill switch**: only the IKE and ESP traffic to the chosen server is let through while connecting.
- **No DNS leaks**: the app keeps control of DNS, and refuses to connect if the tunnel's DNS can't be applied.
- **No IPv6 leaks** while IKEv2 is up, even with the firewall turned off.
- **Clean teardown**: routes, DNS, the tunnel interface and kernel state are removed after a disconnect,
  a crash of the helper or IKE daemon, or an uninstall.
- **Terminate Sockets**, as on Windows (*Preferences → Connection*): when the VPN connects, TCP connections
  opened before it are closed, so they reconnect through the tunnel instead of carrying on outside it.
  Works with every protocol.
- Everything else is the official app, unchanged: all other protocols, split tunneling, R.O.B.E.R.T., and so on.

## Requirements

- An **x86_64** system running Debian, Ubuntu 22.04 or newer, or Fedora Workstation 43 or 44.
- **strongSwan** packages, installed automatically by `apt` or `dnf`.
- A Windscribe account.

## Installation

### Debian and Ubuntu with apt

Adds this project as an apt repository, so `sudo apt upgrade` keeps the IKEv2 build up to date and
never swaps it for the official package:

```bash
curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt/setup.sh | sudo sh
```

See [docs/APT.md](docs/APT.md) for what this changes and how to do it by hand.

### Debian and Ubuntu with a downloaded package

1. Download the `.deb` and `SHA256SUMS` from the [latest release](../../releases/latest).
2. Check the download (optional, recommended):
   ```bash
   cd ~/Downloads
   sha256sum -c SHA256SUMS --ignore-missing
   ```
3. Install it. Use `apt` rather than `dpkg -i`, so the strongSwan dependencies are installed too:
   ```bash
   sudo apt install ./windscribe_*-ikev2*_amd64.deb
   ```
   This replaces the official Windscribe app if it is installed. Your settings are kept.

### Fedora with DNF

Add the signed repository once, then install Windscribe through DNF.

```bash
sudo curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/dnf/windscribe-extra.repo \
     -o /etc/yum.repos.d/windscribe-extra.repo
sudo dnf install --from-repo=windscribe-extra windscribe
```

See the [DNF setup guide](docs/DNF.md) for the signing key fingerprint, updates, and removal.

### Fedora with a downloaded package

Download the `.x86_64.rpm` and `SHA256SUMS` from the [latest release](../../releases/latest). From the
download directory, verify the checksum and install the RPM.

```bash
sha256sum -c SHA256SUMS --ignore-missing
sudo dnf install ./windscribe-*-1.ikev2.*.x86_64.rpm
```

DNF installs Fedora's `strongswan` package. Windscribe starts its own private strongSwan daemon.
If the official app is installed, the RPM replaces it and keeps your desktop settings.

## Usage

Open Windscribe, go to **Preferences → Connection**, set **Connection Mode** to **Manual**, choose
**IKEv2**, and connect.

If a connection fails, the logs are in `/var/log/windscribe/helper.log` and `/run/charon.windscribe.log`
(both readable by root only).

## Updating

New Windscribe versions are picked up automatically (see [How it works](#how-it-works)). With the apt
repository, run `sudo apt update && sudo apt upgrade`. On Fedora with the DNF repository, run
`sudo dnf upgrade --refresh windscribe`. For a manual install, download each new release and install
it the same way as above.

> [!WARNING]
> If the app offers to install an official Windscribe update, decline it. The official package would
> replace this one and remove IKEv2. This build shows a notice pointing here instead.

## Going back to the official app

Download the official `.deb` from [windscribe.com](https://windscribe.com/download) and install it with
the command below. `--allow-downgrades` is needed when the official version number is the same as or
lower than this build's (for example `2.26.4` versus `2.26.4-ikev2.6`). Your settings are kept.

```bash
sudo apt install --allow-downgrades ./windscribe_<version>_amd64.deb
```

On Fedora, [remove the DNF repository](docs/DNF.md#remove-the-repository) if you added it. Download
the official `.rpm` and close Windscribe. If the official package is the same app version or older,
use `sudo dnf downgrade ./windscribe_<version>_amd64_fedora.rpm`. For a newer official version, use
`sudo dnf install ./windscribe_<version>_amd64_fedora.rpm`.

## How it works

```
Windscribe source + patches  ──►  app build  ──►  .deb and Fedora .rpm  ──►  tests  ──►  GitHub release
```

A [GitHub Actions workflow](.github/workflows/build.yml) runs every day. When Windscribe tags a new
version, it:

1. checks out the official source for that version,
2. applies the patches in [`patches/`](patches) with `git am`,
3. builds the `.deb` in the upstream build container and runs the unit and sealed leak tests,
4. packages the same binaries as a Fedora RPM and tests DNF installation and sealed IKEv2 on Fedora,
5. publishes both packages after all checks pass, then updates the APT and DNF repositories.

If the patches no longer apply to a new Windscribe version, or a test fails, nothing is published and
an issue labelled [`build-failure`](../../issues?q=label%3Abuild-failure) is opened instead. Existing
releases are unaffected.

On the IKEv2 side, the app's privileged helper runs its own private strongSwan `charon` instance with a
generated configuration, controls it over VICI, and binds the tunnel to an XFRM interface (`wsikev2`).
The app, not strongSwan, owns routes and DNS. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for details.

## Repository layout

| Path | Contents |
|---|---|
| [`patches/`](patches) | The changes on top of the official source, as `git format-patch` files applied in order |
| [`scripts/ci-build.sh`](scripts/ci-build.sh) | Builds and tests everything from a fresh official checkout |
| [`docker/`](docker) | Build container overlays and sealed test images |
| [`rpm/`](rpm) | Fedora RPM dependencies, files, and systemd integration |
| [`tests/`](tests) | Reference copy of the test harness (the patches add the same files under `tools/linux-ikev2-tests/`) |
| [`apt/`](apt) | apt repository setup script, signing key and pin |
| [`dnf/`](dnf) | Fedora DNF repository configuration |
| [`docs/`](docs) | [Architecture](docs/ARCHITECTURE.md), [building](docs/BUILDING.md), [releasing](docs/RELEASING.md), [APT](docs/APT.md), and [DNF](docs/DNF.md) |
| [`.github/`](.github) | Build workflow, issue and pull request templates |

## Building from source

You need Docker, about 25 GB of free disk space, and an internet connection for the build (the tests
themselves run offline).

```bash
git clone https://github.com/linxen-labs-extra/windscribe_extra_linux.git
cd windscribe_extra_linux
WORKSPACE=$PWD/work ./scripts/ci-build.sh v2.26.5
```

The packages land in `work/out/`. Exact versions, steps and caveats are in [docs/BUILDING.md](docs/BUILDING.md).

## Contributing

Bug reports, fixes and patch updates for new Windscribe versions are welcome. Please read
[CONTRIBUTING.md](CONTRIBUTING.md) first, and follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Security

Please don't report vulnerabilities in public issues. See [SECURITY.md](SECURITY.md).

## License

Windscribe's desktop app is licensed under the GNU General Public License v2.0, and so are the patches
and tooling in this repository. See [LICENSE](LICENSE).
