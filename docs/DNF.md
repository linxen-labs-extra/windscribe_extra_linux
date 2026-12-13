# The Fedora DNF repository

Use this repository on Fedora Workstation 43 or 44 on **x86_64**. DNF installs Windscribe and
Fedora’s strongSwan dependencies, then picks up new builds during normal upgrades.

## Add the repository

Run these commands once after the first signed Fedora release is available.

```bash
sudo curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/dnf/windscribe-extra.repo \
     -o /etc/yum.repos.d/windscribe-extra.repo
sudo dnf install --from-repo=windscribe-extra windscribe
```

DNF may prompt to import the project key for the repository metadata and the RPM. Check its fingerprint
before accepting it. The same key signs the [APT repository](APT.md).

```text
5E7B 0978 8236 0F05 1C43  D32F 2D8A 66C5 9AD7 E268
```

If a newer official Windscribe package is already installed, use
`sudo dnf downgrade --from-repo=windscribe-extra windscribe` to switch to the IKEv2 build.
Your desktop settings are kept.

## Update

```bash
sudo dnf upgrade --refresh windscribe
```

The repository serves `windscribe` only. Its priority makes DNF prefer the IKEv2 package over packages
from repositories with the default priority. The `.repo` file enables signature checks for both
the RPM and the repository metadata.

## Remove the repository

```bash
sudo rm /etc/yum.repos.d/windscribe-extra.repo
```

You can then install the official RPM as described in the [README](../README.md#going-back-to-the-official-app).

## For maintainers

The [build workflow](../.github/workflows/build.yml) signs the tested Fedora RPM before uploading it
to the GitHub release. The [DNF workflow](../.github/workflows/dnf.yml) verifies the release checksum
and RPM signature, generates signed metadata, and pushes it to the `dnf-repo` branch. That branch
serves the repository metadata. DNF gets the RPM from the corresponding GitHub release.

Both jobs use the existing `APT_SIGNING_KEY` Actions secret and the public key in
[`apt/windscribe-extra.asc`](../apt/windscribe-extra.asc). For a missing key, the release workflow
still publishes a manually installable RPM and the repository publication step skips its update.
Use **Actions → Publish the DNF repository → Run workflow** on `main` to rebuild metadata for the
latest signed release. To sign a release built without the key, set the secret and rebuild that
release on `main` with `force` enabled.
