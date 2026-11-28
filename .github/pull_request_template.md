## What this changes

<!-- A short description of the change and why it is needed. Link any related issue: "Fixes #123". -->

## Type of change

- [ ] Bug fix in the IKEv2 patches
- [ ] Patch update for a new Windscribe version
- [ ] New feature
- [ ] Build, workflow or test change
- [ ] Documentation

## Testing

<!-- Which checks did you run? -->

- [ ] `scripts/ci-build.sh` passes (unit tests and sealed leak tests), locally or in a branch build
- [ ] Tested on a real connection: <!-- distribution, firewall mode, what you checked -->

## Checklist

- [ ] Patches were regenerated with `git format-patch`, not edited by hand (unless only text changed)
- [ ] `WS_DEB_VERSION_SUFFIX` bumped if users should upgrade
- [ ] Entry added under **Unreleased** in `CHANGELOG.md`
- [ ] No credentials, logs with account data or personal information
