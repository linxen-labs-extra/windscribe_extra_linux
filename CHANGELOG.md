# Changelog

All notable changes to this project are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Package versions are
`<Windscribe version>-ikev2.<n>` (see [docs/RELEASING.md](docs/RELEASING.md)).

## Unreleased

### Added
- **Fedora RPM.** Install the x86_64 build on Fedora Workstation 43 or 44 with DNF, including Fedora's
  strongSwan package. The RPM uses the same IKEv2 and Terminate Sockets binaries as the Debian build.
- **DNF repository.** Add the signed Fedora repository to receive new builds through DNF.
  See [docs/DNF.md](docs/DNF.md).
- **apt repository.** Each release is also a signed apt repository, so the build can be installed and
  updated with `apt`. A pin keeps the official package from replacing it. See [docs/APT.md](docs/APT.md).

## 2.26.4-ikev2.6 - 2026-11-28

### Added
- **Terminate Sockets** on Linux, as in the Windows app (*Preferences → Connection*). When the tunnel
  comes up, TCP connections opened before it are closed, so they reconnect through the tunnel. Connections
  to the local network are kept when *Allow LAN traffic* is on, loopback connections are always kept, and
  app split tunneling is respected. Like on Windows, the option is on by default.

### Changed
- Build workflow uses the current versions of the GitHub actions (checkout, cache, upload-artifact).

## 2.26.4-ikev2.5 - 2026-11-28

### Changed
- Based on Windscribe **v2.26.5** (package `2.26.4-ikev2.5`, because upstream's v2.26.5 tag still reports version 2.26.4). The patches were rebased; new patch 0008 adds the
  `wsikev2` interface to v2.26's NetworkManager drop-in and route-event filter.
- The repository moved to `linxen-labs-extra/windscribe_extra_linux`. The in-app update notice points to the new address.
- Repository reorganised for public use: README, license, contributing and security guides, issue and
  pull request templates, architecture and release docs.
- Install instructions use `apt install ./…deb`, which also installs the strongSwan dependencies.

### Fixed
- Unit tests that report "skipped" (exit code 77, as CTest does) are no longer counted as failures. v2.26's
  nftables controller test skips itself in the sealed container, where user namespaces are not available.
- The build no longer fails on v2.26: wstunnel's separate installer was removed upstream (it now comes from vcpkg).
- Build-failure issues could not be created after the move to an organization, because the workflow
  tried to assign them to the organization account.

## 2.25.8-ikev2.5 - 2026-11-27

### Changed
- The in-app updater no longer installs official updates, which would remove IKEv2. The app shows where
  to get updates of this build instead.
- Builds and tests run on GitHub Actions from the official source.

## 2.25.8-ikev2.4 - 2026-11-27

### Fixed
- DNS leak when the tunnel's DNS could not be applied: the connection is now refused.
- Stale kernel XFRM state after a `charon` crash.
- Package upgrade now reloads the systemd unit.

### Security
- Core dumps disabled for the helper and `charon`.
- Narrower kill-switch exception for IKE/ESP.

## 2.25.8-ikev2.3 - 2026-11-27

### Fixed
- Routes, DNS and the tunnel interface are cleaned up after a helper crash or package removal.
- A stale `wsikev2` interface is removed before another protocol starts.

### Security
- IPv6 is blocked while IKEv2 is connected, even with the firewall off.
- The `charon` log and VICI socket are readable by root only.
- PFS is required on rekey.

## 2.25.8-ikev2.2 - 2026-11-27

### Fixed
- The app treated its own `wsikev2` interface as a new network and reconnected with another protocol.
- DNS capture and failure classification (wrong password, untrusted certificate, rejected identity).

## 2.25.8 - 2026-11-27 (first IKEv2 build, no version suffix)

### Added
- IKEv2 on Linux, through a private strongSwan `charon` instance controlled over VICI, with an XFRM
  interface, app-managed routes and DNS, and kill-switch support.
- Unit tests and sealed end-to-end leak and safety tests (strongSwan 6.0 and 5.9).
