#!/usr/bin/env bash
# backend/packet_analysis/interfaces.sh - interfaces that can be captured.
#
# Usage: bash interfaces.sh       (no arguments, no sudo)
#
# Command: tshark -D    lists everything TShark could capture from.
# Only real network interfaces (present in /sys/class/net) and "any" are
# returned. TShark also lists helpers that are not network interfaces, among
# them "randpkt", a RANDOM PACKET GENERATOR: offering it would mean showing
# made-up traffic, so those are left out and only counted.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "packet_analysis/interfaces"

[[ $# -eq 0 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "interfaces takes no arguments"
nm_has_tool tshark || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "tshark is not installed; run: sudo apt install tshark" "tshark"
dumpcap=$(command -v dumpcap) || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "dumpcap is not installed; run: sudo apt install wireshark-common" "dumpcap"
if [[ ! -x "$dumpcap" ]]; then
    nm_fail "$NM_EXIT_PERMISSION" "PERMISSION_DENIED" "your user may not run dumpcap: join the wireshark group (sudo usermod -aG wireshark $(id -un)), then restart WSL"
fi

nm_add_source "tshark -D"
if ! raw=$(timeout 15 tshark -D 2>/dev/null); then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "COMMAND_FAILED" "tshark -D failed"
fi

rows=""; other=0
while read -r _ name _; do
    [[ -n "$name" ]] || continue
    if [[ "$name" == "any" ]]; then
        rows+="any"$'\t'"every interface at once"$'\n'
    elif [[ -e "/sys/class/net/$name" ]]; then
        if [[ "$name" == "lo" ]]; then desc="loopback: traffic inside Ubuntu only"; else desc="network interface"; fi
        rows+="$name"$'\t'"$desc"$'\n'
    else
        other=$((other + 1))
    fi
done <<<"$raw"
data=$(jq -Rcs --argjson other "$other" '{interfaces: (split("\n") | map(select(length > 0) | split("\t")
    | {name: .[0], description: .[1]})), left_out: $other}' <<<"$rows")
nm_emit ok "$data"
