# Windscribe with IKEv2 for Linux

A private, personal build of the official [Windscribe desktop app](https://github.com/Windscribe/Desktop-App)
with the IKEv2 protocol added to the Linux version, the way it works on Windows.

## Getting the newest build

1. Open the [Releases](../../releases) page. The top one, marked **Latest**, is the newest build.
2. Download the `.deb` file from it.
3. Install it:
   ```
   sudo dpkg -i ~/Downloads/windscribe_*-ikev2*_amd64.deb
   ```
4. In Windscribe, go to **Preferences → Connection**, set the mode to **Manual**, pick **IKEv2**, and connect.

If the app ever offers to install an official update, say no. The official version doesn't have IKEv2.

## How it stays up to date

Every day GitHub checks whether Windscribe has released a new version. When it has, GitHub:

1. downloads the official Windscribe source for that version,
2. puts the IKEv2 changes from [`patches/`](patches) on top of it,
3. builds the `.deb`,
4. runs the unit tests and the leak tests, which are completely sealed off from any network,
5. publishes it here as a new release, but only if every step passed.

If the IKEv2 changes don't fit a new Windscribe version, or a test fails, nothing is published. Instead,
an [issue](../../issues) named "Build failed" is opened and you get an email from GitHub. Your installed
version keeps working. Send the issue link to Claude to get it fixed.

To build by hand, open **Actions → Build Windscribe with IKEv2 → Run workflow**.

## Going back to the official app

Download the official `.deb` from [windscribe.com](https://windscribe.com/download) and install it the same way.

## What's in here

| Path | What |
|---|---|
| `patches/` | The IKEv2 changes, applied in order on top of the official source |
| `scripts/ci-build.sh` | Builds and tests everything from a fresh official checkout |
| `docker/` | The build container and the two sealed test containers (strongSwan 6.0 and 5.9) |
| `tests/` | The sealed leak and safety tests |
| `NOTES.md` | Exact versions and technical details |
