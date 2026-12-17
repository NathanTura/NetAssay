#!/usr/bin/env bash
# Installs the Unix tools that NetAssay uses. Started by "Prepare Ubuntu.cmd"
# in a visible window, because sudo asks for the password of the Ubuntu user.
#
# The only script of NetAssay that needs sudo: it installs software, and it lets
# this user capture packets (member of the group wireshark).
set -o nounset -o pipefail

packages=(jq iproute2 iputils-ping traceroute bind9-dnsutils curl tshark)
missing=()
for p in "${packages[@]}"; do
    dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q 'install ok installed' || missing+=("$p")
done
user=$(id -un)
in_group=false
[[ "$user" == root ]] || id -nG "$user" | tr ' ' '\n' | grep -qx wireshark && in_group=true

if [[ ${#missing[@]} -eq 0 && "$in_group" == true ]]; then
    echo "Everything is there already. Nothing to install."
    exit 0
fi

[[ ${#missing[@]} -eq 0 ]] || echo "To install: ${missing[*]}"
[[ "$in_group" == true ]] || echo "To allow:   $user may capture packets of this Ubuntu (group wireshark)"
echo
echo "Ubuntu now asks for your Ubuntu password. Nothing appears while you type it."
sudo -v || { echo "No permission, so nothing was changed."; exit 1; }

if [[ ${#missing[@]} -gt 0 ]]; then
    # Answers the question of the tshark package: members of the group may capture.
    echo 'wireshark-common wireshark-common/install-setuid boolean true' | sudo debconf-set-selections
    sudo apt-get update || { echo "The package lists could not be loaded. Is the internet working?"; exit 1; }
    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y "${missing[@]}" || { echo "The installation failed."; exit 1; }
fi
if [[ "$in_group" != true ]]; then
    sudo groupadd -f wireshark
    sudo usermod -aG wireshark "$user" || { echo "The user could not be added to the group wireshark."; exit 1; }
fi
echo
echo "The tools are installed."
