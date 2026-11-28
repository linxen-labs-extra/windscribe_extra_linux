# Security policy

This build adds a VPN protocol to an app that runs a privileged helper, so security reports are taken
seriously.

## Supported versions

Only the [latest release](../../releases/latest) is supported. Fixes are released as a new build, not
backported.

## What to report here

Problems introduced by this project's patches, for example:

- traffic, DNS or IPv6 leaving outside the tunnel while IKEv2 is connected or connecting
- the kill switch letting traffic through that it shouldn't
- state left behind after disconnect, a crash or uninstall (routes, DNS, the `wsikev2` interface, XFRM state)
- privilege problems in the helper's IKEv2 code, or secrets exposed through logs, files or sockets
- weaknesses in how the IKEv2 connection is configured or the server certificate is checked

Vulnerabilities in the official Windscribe app that also exist without these patches should go to
Windscribe directly.

## How to report

Please **do not open a public issue** for a vulnerability.

Use GitHub's private reporting: open the [Security tab](../../security) and choose
**Report a vulnerability**. If that button isn't available, open an issue titled
"Security contact request" with no details, and a maintainer will reply with a private channel.

Include the package version, your distribution, steps to reproduce, and what you expected. Remove any
account details or IP addresses from logs.

## What to expect

- An acknowledgement within a few days.
- A fix in a new release as soon as it is ready, with credit in the changelog if you want it.
- Public details only after a fixed release is available.

## Known limitations

These are documented and not treated as vulnerabilities: see
[docs/ARCHITECTURE.md#known-limitations](docs/ARCHITECTURE.md#known-limitations).
