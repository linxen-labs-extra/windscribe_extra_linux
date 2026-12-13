# Contributing

Thanks for helping. This project is a small patch set on top of the official
[Windscribe desktop app](https://github.com/Windscribe/Desktop-App), so most contributions are changes to
the files in [`patches/`](patches).

## Ground rules

- Keep the patch set small and focused on IKEv2 on Linux and what it needs. General Windscribe bugs that
  also happen in the official app belong [upstream](https://github.com/Windscribe/Desktop-App/issues).
- Never weaken the leak protections (DNS, IPv6, kill switch, cleanup) to make something work.
- Don't commit credentials, server lists, logs with account data, or personal information.
- Be kind. This project follows the [Code of Conduct](CODE_OF_CONDUCT.md).

## Reporting bugs

Open an [issue](../../issues/new/choose) using the bug report form. Include the package version
(`dpkg-query -W windscribe` on Debian or Ubuntu, `rpm -q windscribe` on Fedora), your distribution, and the relevant lines from
`/var/log/windscribe/helper.log` and `/run/charon.windscribe.log`. Remove your username, IP addresses
and anything else personal before posting.

Security problems go through [SECURITY.md](SECURITY.md), not public issues.

## How the patches are organised

The patches are `git format-patch` output against an upstream version tag, applied in order with
`git am -3`. Each patch is one logical change with a descriptive commit message. The upstream tag they
apply to is the one used by the build (`scripts/ci-build.sh`, and [docs/BUILDING.md](docs/BUILDING.md)).

## Changing a patch

```bash
# 1. Get the upstream source at the version the patches are based on
git clone https://github.com/Windscribe/Desktop-App.git
cd Desktop-App
git checkout -b ikev2 v2.26.5

# 2. Apply the current patch set
git am -3 /path/to/windscribe_extra_linux/patches/*.patch

# 3. Make your change: either a new commit, or edit an existing one with
#    git rebase -i v2.26.5   (mark the commit as "edit", change, git commit --amend, git rebase --continue)

# 4. Export the series again, replacing the old files
rm /path/to/windscribe_extra_linux/patches/*.patch
git format-patch --zero-commit --no-signature -o /path/to/windscribe_extra_linux/patches v2.26.5
```

Then, in this repository:

1. Run the full build and tests: `WORKSPACE=$PWD/work ./scripts/ci-build.sh v2.26.5`. It needs Docker
   and about 25 GB of disk. All tests run in containers with networking turned off.
2. If the change matters to users, bump `WS_DEB_VERSION_SUFFIX` in `cmake/packaging_linux.cmake`
   (inside the patches) and add an entry under **Unreleased** in [CHANGELOG.md](CHANGELOG.md).
3. Open a pull request. The template lists what to include.

## Updating to a new Windscribe version

When a new upstream version breaks the patches, the build opens a `build-failure` issue naming the patch
and files that conflict. To fix it, check out the new tag, run `git am -3` on the patch set, resolve each
conflict, run `git am --continue`, and export the series against the new tag as above. Run the tests,
then open a pull request that mentions the issue.

## Pull requests

- One topic per pull request.
- Every pull request gets a test build. Please use *Actions → Build Windscribe with IKEv2 → Run workflow*
  on your branch, or say in the pull request that you'd like a maintainer to start one.
- Branch builds never publish releases. Only `main` does.
- By contributing, you agree that your contribution is licensed under the [GPL-2.0](LICENSE), the same
  license as the upstream project.

## Testing on a real connection

The automated tests use a local strongSwan responder inside sealed containers. Testing against real
Windscribe servers is done by hand on your own machine. Please describe what you tested (distribution,
firewall mode, which leak checks) in the pull request.
