#!/usr/bin/env bash
# backend/monitoring/monitor.sh - continuous reachability checks for several hosts.
#
# Usage: bash monitor.sh <interval_s> <timeout_s> <duration_s> <host> [host ...]
#   interval_s  seconds between rounds, 2-300
#   timeout_s   seconds to wait for each reply, 1-10 (less than interval_s)
#   duration_s  stop after this many seconds, 2-3600 (the app restarts it)
#   host        1-20 hostnames or IP addresses
#
# Output: NDJSON, one JSON object per line, written as soon as it is known:
#   {"type":"started", ...}                once
#   {"type":"check", "host":..., "online":true, "rtt_ms":12.3, ...}   per host per round
#   {"type":"round", "round":N, ...}       after each round
#   {"type":"finished", "reason":"duration", ...}   when the duration is reached
# Invalid input prints a normal error envelope (lib/common.sh) and exits 2.
#
# Each check is: ping -c 1 -W <timeout_s> -n <host>   (no sudo: cap_net_raw)
# Hosts of one round are checked in parallel; each check writes its line with
# a single printf, which the kernel delivers whole (lines are < 4 KB).

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "monitoring/monitor"

usage="usage: monitor.sh <interval_s> <timeout_s> <duration_s> <host> [host ...]"
[[ $# -ge 4 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "$usage"
interval="$1"; timeout_s="$2"; duration="$3"; shift 3
nm_is_int_in "$interval" 2 300 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "interval must be 2-300 seconds"
nm_is_int_in "$timeout_s" 1 10 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "timeout must be 1-10 seconds"
(( 10#$timeout_s < 10#$interval )) || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "timeout must be shorter than the interval"
nm_is_int_in "$duration" 2 3600 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "duration must be 2-3600 seconds"
[[ $# -le 20 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "at most 20 hosts"
for h in "$@"; do
    nm_is_target "$h" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$h' is not a valid hostname or IP address"
done
nm_has_tool ping || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "ping is not installed" "ping"

now() { date -u +%Y-%m-%dT%H:%M:%S.%3NZ; }

check_host() { # check_host <host> <round>
    local host="$1" round="$2" out rc rtt addr err online
    out=$(ping -c 1 -W "$timeout_s" -n "$host" 2>&1); rc=$?
    rtt=$(sed -n 's/.* time=\([0-9.]*\) ms.*/\1/p' <<<"$out" | head -n 1)
    addr=$(sed -n 's/^PING [^ ]* (\([^)]*\)).*/\1/p' <<<"$out" | head -n 1)
    online=false
    err=""
    if [[ $rc -eq 0 && -n "$rtt" ]]; then
        online=true
    elif [[ $rc -eq 1 ]]; then
        err=$(grep -m1 '^From ' <<<"$out")
        [[ -n "$err" ]] || err="no reply within ${timeout_s} s"
    else
        err=$(head -n 1 <<<"$out")       # e.g. "ping: x: Name or service not known"
    fi
    printf '%s\n' "$(jq -cn --arg host "$host" --argjson round "$round" --arg t "$(now)" \
        --argjson online "$online" --arg rtt "$rtt" --arg addr "$addr" --arg err "$err" --argjson rc "$rc" \
        '{type: "check", host: $host, round: $round, time: $t, online: $online,
          rtt_ms: (if $rtt == "" then null else ($rtt | tonumber) end),
          address: (if $addr == "" then null else $addr end),
          resolved: ($addr != ""), exit_code: $rc,
          error: (if $err == "" then null else $err end)}')"
}

hosts_json=$(printf '%s\n' "$@" | jq -Rcs 'split("\n") | map(select(length > 0))')
jq -cn --arg t "$(now)" --argjson i "$interval" --argjson w "$timeout_s" --argjson d "$duration" \
       --argjson hosts "$hosts_json" \
    '{type: "started", time: $t, interval_s: $i, timeout_s: $w, duration_s: $d, hosts: $hosts,
      command: "ping -c 1 -W \($w) -n <host>"}'

start=$SECONDS
round=0
while (( SECONDS - start < 10#$duration )); do
    round=$((round + 1))
    round_start=$SECONDS
    for h in "$@"; do
        check_host "$h" "$round" &
    done
    wait
    printf '%s\n' "$(jq -cn --argjson r "$round" --arg t "$(now)" '{type: "round", round: $r, time: $t}')"
    elapsed=$((SECONDS - round_start))
    remaining=$((10#$interval - elapsed))
    if (( remaining > 0 && SECONDS - start + remaining < 10#$duration )); then
        sleep "$remaining"
    elif (( SECONDS - start + remaining >= 10#$duration )); then
        break
    fi
done

jq -cn --arg t "$(now)" --argjson r "$round" '{type: "finished", reason: "duration", rounds: $r, time: $t}'
exit 0
