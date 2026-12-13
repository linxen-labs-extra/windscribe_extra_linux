# Architecture

This document describes how IKEv2 and Terminate Sockets are added to the Linux app. The code itself lives in the patches in
[`../patches`](../patches); file names below refer to the upstream source tree after the patches are applied.

## Overview

```
 GUI / CLI ──► engine ── IKEv2Connection_linux ──(helper IPC)──► windscribe-helper (root)
                                                                   │
                                                                   ├─ Ikev2Controller
                                                                   │    ├─ starts a private charon
                                                                   │    ├─ VICI client (own socket)
                                                                   │    └─ XFRM interface "wsikev2"
                                                                   ├─ routes  (0/1 + 128/1 → wsikev2)
                                                                   └─ DNS     (existing DNS scripts)
```

## Components

| Component | Where | Role |
|---|---|---|
| Protocol list | `src/client/client-common/types/protocol.cpp` | Enables IKEv2 on Linux, in the same order as on Windows and macOS |
| Engine connector | `src/client/engine/engine/connectionmanager/connectors/ikev2/ikev2connection_linux.*` | Drives the helper from a worker thread, maps failures to the app's connect errors, reports traffic statistics |
| Helper commands | `src/helper/common/helper_commands.h` | `startIkev2`, `stopIkev2`, `getIkev2Status`, `configureIkev2Network`, appended so existing command numbers don't change |
| Controller | `src/helper/linux/ikev2/` | Generates the strongSwan configuration, runs `charon`, talks VICI, applies routes and DNS, cleans up |
| VICI codec | `src/helper/linux/ikev2/` | A small, self-contained VICI encoder/decoder, so there is no `libvici` build dependency |
| Terminate Sockets | `src/helper/linux/close_tcp_connections.*` | Closes pre-tunnel TCP connections when the tunnel comes up (all protocols) |
| Tests | `tools/linux-ikev2-tests/` | Unit tests, and end-to-end leak and safety tests against a real strongSwan responder |

## Design decisions

**A private charon instance.** The helper starts its own `charon-systemd` (or `charon`) with a generated
`strongswan.conf`: random local IKE ports, its own VICI socket, no route installation, and DNS written
to a private file instead of `/etc/resolv.conf`. A system-wide strongSwan setup, if there is one, is left alone.

**The app owns routes and DNS.** Once the tunnel is up, the helper adds `0.0.0.0/1` and `128.0.0.0/1`
through `wsikev2`, pins the server address to the pre-VPN gateway, and applies DNS through the same
scripts the other protocols use. If the tunnel's DNS can't be applied, the connection is refused rather
than leaking DNS to the local network.

**Same cryptography as the official clients.** IKE proposals are `aes256gcm16-prfsha384-ecp384` and
`aes256gcm16-prfsha256-ecp384`. ESP is `aes256gcm16-ecp384` (PFS) or `aes256gcm16`. PFS is required on
rekey. Authentication is EAP-MSCHAPv2, which is what Windscribe's IKEv2 servers use. The server
certificate is checked against the system CA bundle.

**Kill switch.** With the app's firewall on, the only extra traffic allowed out is the IKEv2 daemon's
own packets (identified by a firewall mark) to the selected server, and only as UDP (IKE, NAT-T) or raw ESP.

**IPv6.** While IKEv2 is connected, IPv6 is blocked even if the firewall is off, because the tunnel
carries IPv4 only.

**Cleanup.** Routes, DNS, the `wsikev2` interface and kernel XFRM state are removed on disconnect, on a
helper or `charon` crash, before another protocol starts, and when the package is removed. The charon
log and VICI socket are readable by root only, and core dumps are disabled for the helper and charon.

**Terminate Sockets.** When a connection is established (and after an IP rotation or pin), the engine asks
the helper to close the TCP connections that were opened before the tunnel. The helper lists them with the
kernel's sock_diag interface and closes them with `SOCK_DESTROY`, as `ss -K` does, so applications get
`ECONNABORTED` and reconnect through the tunnel. Listening sockets, loopback connections, the app's own
connections (the engine's API calls, OpenVPN over TCP and the proxies that carry the tunnel) are kept, and
so are connections to LAN addresses when *Allow LAN traffic* is on. With app split tunneling, excluded apps
keep their connections, and in inclusive mode only the included apps' connections are closed. The kernel
needs `CONFIG_INET_DIAG_DESTROY`, which the supported Debian, Ubuntu, and Fedora kernels provide.
The helper logs a warning if the kernel lacks this support.

**Updates.** The official in-app updater would replace this build with one that has no IKEv2, so it is
disabled. Use the [APT](APT.md) or [DNF](DNF.md) repository to receive project updates through your
package manager.

## Known limitations

- There is a short reconnect window with the firewall turned off, as with every other protocol in the app.
- Certificate revocation (CRL/OCSP) is not checked, because nothing is fetched outside the tunnel setup.
- EAP-MSCHAPv2 is used because the Windscribe servers require it.
- Split tunneling together with IKEv2 has not been tested yet.
- The app binaries are built with `--dev-mode`. The release workflow signs the Fedora RPM when the
  project signing key is available.
