#!/bin/sh
# Adds the IKEv2 build of Windscribe to apt, so `sudo apt upgrade` keeps it up to date.
# Run with: curl -fsSL https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt/setup.sh | sudo sh
set -eu

REPO=https://github.com/linxen-labs-extra/windscribe_extra_linux
RAW=https://raw.githubusercontent.com/linxen-labs-extra/windscribe_extra_linux/main/apt

if [ "$(id -u)" -ne 0 ]; then
    echo "Please run this with sudo." >&2
    exit 1
fi

# The repository signing key. apt only accepts packages signed with it.
install -d -m 0755 /etc/apt/keyrings
curl -fsSL "$RAW/windscribe-extra.asc" -o /etc/apt/keyrings/windscribe-extra.asc
chmod 0644 /etc/apt/keyrings/windscribe-extra.asc

# The repository: always the newest release of this project.
echo "deb [arch=amd64 signed-by=/etc/apt/keyrings/windscribe-extra.asc] $REPO/releases/latest/download ./" \
    > /etc/apt/sources.list.d/windscribe-extra.list

# Prefer this build over the official package, even when the official one has a higher version,
# so an upgrade never replaces it with a build without IKEv2.
curl -fsSL "$RAW/windscribe-extra.pref" -o /etc/apt/preferences.d/windscribe-extra
chmod 0644 /etc/apt/preferences.d/windscribe-extra

# A hold set earlier to stop official updates would also stop these.
apt-mark unhold windscribe >/dev/null 2>&1 || true

apt-get update
apt-get install -y --allow-downgrades windscribe
echo
echo "Done. Updates now arrive with 'sudo apt update && sudo apt upgrade'."
