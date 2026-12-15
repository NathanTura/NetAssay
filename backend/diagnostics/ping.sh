#!/usr/bin/env bash
# backend/diagnostics/ping.sh - ICMP echo test.
#
# Usage: bash ping.sh <target> <count>
#   target  hostname, IPv4 or IPv6 address
#   count   number of echo requests, 1-20
#
# Command: ping -c <count> -W 2 -n <target>
#   -c  stop after <count> requests      -W 2  wait at most 2 s for each reply
#   -n  print numeric addresses only (no reverse DNS for every reply)
# Needs no sudo here: ping has the cap_net_raw capability (see env_check).
#
# A host that does not answer is a real result (reachable=false, 100% loss),
# not an error. A name that cannot be resolved is an error (exit 5).

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "diagnostics/ping"

target="${1:-}"
count="${2:-4}"
[[ $# -le 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: ping.sh <target> <count>"
nm_is_target "$target" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$target' is not a valid hostname or IP address"
nm_is_int_in "$count" 1 20 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "count must be a whole number from 1 to 20"
nm_has_tool ping || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "ping is not installed; run: sudo apt install iputils-ping" "ping"

command_line="ping -c $count -W 2 -n $target"
nm_add_source "$command_line"
output=$(timeout $((count * 3 + 5)) ping -c "$count" -W 2 -n "$target" 2>&1)
rc=$?

if [[ $rc -eq 124 ]]; then
    nm_fail "$NM_EXIT_REMOTE" "TIMEOUT" "ping did not finish in time"
fi
if [[ $rc -eq 2 ]] && ! grep -q '^PING ' <<<"$output"; then
    # ping could not even start: usually the name does not resolve.
    message=$(head -n 1 <<<"$output")
    nm_fail "$NM_EXIT_REMOTE" "RESOLVE_FAILED" "${message:-ping failed (exit 2)}"
fi

# "PING example.com (104.20.23.154) 56(84) bytes of data."
resolved=$(sed -n 's/^PING [^ ]* (\([^)]*\)).*/\1/p' <<<"$output" | head -n 1)

# "64 bytes from 1.1.1.1: icmp_seq=1 ttl=56 time=21.6 ms" -> TSV rows
replies=$(sed -n 's/^[0-9]* bytes from \([^:]*\): icmp_seq=\([0-9]*\) ttl=\([0-9]*\) time=\([0-9.]*\) ms.*/\1\t\2\t\3\t\4/p' <<<"$output" \
    | jq -Rcs 'split("\n") | map(select(length > 0) | split("\t")
        | {from: .[0], seq: (.[1] | tonumber), ttl: (.[2] | tonumber), time_ms: (.[3] | tonumber)})')

# ICMP error replies, e.g. "From 172.18.144.1 icmp_seq=1 Destination Host Unreachable"
messages=$(grep '^From ' <<<"$output" | jq -Rcs 'split("\n") | map(select(length > 0))')

# "3 packets transmitted, 3 received, 0% packet loss, time 2004ms"
summary=$(grep 'packets transmitted' <<<"$output" | head -n 1)
transmitted=$(sed -n 's/^\([0-9]*\) packets transmitted.*/\1/p' <<<"$summary")
received=$(sed -n 's/.*transmitted, \([0-9]*\) received.*/\1/p' <<<"$summary")
loss=$(sed -n 's/.* \([0-9.]*\)% packet loss.*/\1/p' <<<"$summary")
elapsed=$(sed -n 's/.*time \([0-9]*\)ms.*/\1/p' <<<"$summary")

if [[ -z "$transmitted" || -z "$received" || -z "$loss" ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "PARSE_FAILED" "could not read ping statistics: $(tail -n 2 <<<"$output" | tr '\n' ' ')"
fi

# "rtt min/avg/max/mdev = 19.790/23.800/30.048/4.476 ms" (absent when nothing came back)
rtt='null'
rtt_line=$(grep '^rtt ' <<<"$output" | head -n 1)
if [[ -n "$rtt_line" ]]; then
    IFS=/ read -r rmin ravg rmax rmdev <<<"$(sed -n 's/.* = \([0-9./]*\) ms.*/\1/p' <<<"$rtt_line")"
    rtt=$(jq -cn --argjson a "$rmin" --argjson b "$ravg" --argjson c "$rmax" --argjson d "$rmdev" \
        '{min_ms: $a, avg_ms: $b, max_ms: $c, mdev_ms: $d}')
fi

data=$(jq -cn --arg target "$target" --arg resolved "$resolved" --argjson count "$count" \
    --argjson tx "$transmitted" --argjson rx "$received" --argjson loss "$loss" \
    --arg elapsed "$elapsed" --argjson rtt "$rtt" --argjson replies "$replies" \
    --argjson messages "$messages" --arg cmd "$command_line" \
    '{target: $target, resolved_address: (if $resolved == "" then null else $resolved end),
      count: $count, transmitted: $tx, received: $rx, loss_percent: $loss,
      time_ms: (if $elapsed == "" then null else ($elapsed | tonumber) end),
      reachable: ($rx > 0), rtt: $rtt, replies: $replies, icmp_messages: $messages, command: $cmd}')

nm_emit ok "$data"
exit "$NM_EXIT_OK"
