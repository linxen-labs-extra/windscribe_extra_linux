# Linux IKEv2 tests (custom build)

Everything here runs in Docker containers started with `--network none`, so no test can reach
or change the host network. Paths assume the workspace is `~/windscribe-fork` mounted at `/w`
(see `~/windscribe-fork/run-in-builder.sh`).

| What | How |
|---|---|
| Unit tests (VICI codec, config, parsers) | `ikev2config.test`, built with `build_all --build-tests` or standalone with g++ |
| Engine unit tests (protocol list, error mapping) | `ikev2connection.test`, `connectionattemptstrategy.test` |
| All unit tests of a build, sealed | `run_unit_tests.sh <build dir>` in the builder image with `--network none` |
| VICI client against a real charon | `vici_itest.cpp` in `Dockerfile.host-like` (strongSwan 6.0) / `Dockerfile.jammy` (5.9) |
| Real helper `Ikev2Controller` end to end | `build_controller_itest.sh`, then `run_controller_itest.sh` in either image with `--cap-add NET_ADMIN --cap-add SYS_ADMIN` |

The end-to-end test creates a test CA, a strongSwan responder in a second network namespace of the
container, and checks: tunnel up with virtual IP and pushed DNS, routes, ping through the tunnel,
traffic counters, the kill-switch output mark, wrong password -> auth error, untrusted server
certificate -> certificate error, rejected identity -> not reported as a password error, and a
clean teardown (no interface, routes, SAs or charon left behind).

`Dockerfile.builder-go125` extends the upstream `Dockerfile` image: amneziawg-go at v2.25.8 needs
Go >= 1.25 but upstream pins 1.22.5.
