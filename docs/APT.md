# The apt repository

Every release of this project is also a signed apt repository, so the IKEv2 build can be installed
and updated with `apt` on Debian and Ubuntu. Fedora users can use the [DNF repository](DNF.md).

## Setup

```bash
curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt/setup.sh | sudo sh
```

After that, `sudo apt update && sudo apt upgrade` installs new builds as they are released.

The script ([`apt/setup.sh`](../apt/setup.sh)) does the following, which you can also do by hand:

```bash
sudo install -d -m 0755 /etc/apt/keyrings
sudo curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt/windscribe-extra.asc \
     -o /etc/apt/keyrings/windscribe-extra.asc
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/windscribe-extra.asc] https://github.com/linxen-labs-extra/windscribe_extra_linux/releases/latest/download ./" \
     | sudo tee /etc/apt/sources.list.d/windscribe-extra.list
sudo curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt/windscribe-extra.pref \
     -o /etc/apt/preferences.d/windscribe-extra
sudo apt-mark unhold windscribe     # only needed if you held the package earlier
sudo apt update
sudo apt install --allow-downgrades windscribe
```

## Why the official package never replaces this one

[`apt/windscribe-extra.pref`](../apt/windscribe-extra.pref) pins the `windscribe` package to this
repository (priority 1001) and gives every other source priority -1. Even if Windscribe's official
repository is configured and offers a higher version, apt keeps the IKEv2 build. New Windscribe
versions arrive here automatically after the daily build has tested them.

## Signing key

| | |
|---|---|
| Key | `apt/windscribe-extra.asc` (RSA 4096, expires 2031-11-27) |
| Fingerprint | `5E7B 0978 8236 0F05 1C43  D32F 2D8A 66C5 9AD7 E268` |

apt checks the `InRelease` signature against this key and the package checksums against `InRelease`,
so it refuses anything not published by this project's build.

## Removing it

```bash
sudo rm /etc/apt/sources.list.d/windscribe-extra.list /etc/apt/preferences.d/windscribe-extra \
        /etc/apt/keyrings/windscribe-extra.asc
sudo apt update
```

## For maintainers

The [apt workflow](../.github/workflows/apt.yml) runs after each published build. It downloads the
release's `.deb`, creates `Packages`, `Release`, `InRelease` and `Release.gpg` with
[`scripts/apt-repo.sh`](../scripts/apt-repo.sh), and uploads them to the same release. Because the
source points at `releases/latest/download`, apt always sees the newest release.

The private signing key is the repository secret `APT_SIGNING_KEY` (ASCII-armored, no passphrase).
Without it the workflow only logs a warning and nothing is published. To publish the files for an
existing release, run *Actions → Publish the apt repository → Run workflow*. If the key is ever
replaced, update `apt/windscribe-extra.asc` and the fingerprint above in the same change.
