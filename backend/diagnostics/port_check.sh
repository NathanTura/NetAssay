#!/usr/bin/env bash
# backend/diagnostics/port_check.sh - does one TCP port of one host accept connections?
#
# Usage: bash port_check.sh <host> <port>
#
# Command: Bash opens a TCP connection itself through /dev/tcp/<host>/<port>,
# with timeout(1) around it. No data is sent and the connection is closed at
# once. One host and one port per run: this is a check, not a port scanner.
#
# Results (exit 0, because each of them is an answer):
#   open      the connection was accepted
#   closed    the host refused it: it is there, but nothing listens at the port
#   silent    no answer within 5 s: a firewall drops it, or the host is off
# Exit 5 when the name cannot be resolved or the network cannot be reached.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "diagnostics/port_check"

[[ $# -eq 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: port_check.sh <host> <port>"
host="$1"; port="$2"
nm_is_target "$host" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$host' is not a valid hostname or IP address"
nm_is_int_in "$port" 1 65535 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the port must be a whole number from 1 to 65535"
port=$((10#$port))

command="timeout 5 bash -c 'exec 3<>/dev/tcp/$host/$port'"
nm_add_source "$command"
# Host and port reach the inner shell as arguments, never as part of its code.
started=$(date +%s%N)
message=$(LC_ALL=C timeout 5 bash -c 'exec 3<>"/dev/tcp/$1/$2"' _ "$host" "$port" 2>&1); rc=$?
elapsed=$(( ($(date +%s%N) - started) / 1000 ))

if [[ $rc -eq 0 ]]; then
    result="open"
elif [[ $rc -eq 124 ]]; then
    result="silent"
elif grep -qi 'refused' <<<"$message"; then
    result="closed"
elif grep -qiE 'name or service|not known|temporary failure|no address' <<<"$message"; then
    nm_fail "$NM_EXIT_REMOTE" "RESOLVE_FAILED" "the name $host could not be resolved"
elif grep -qi 'timed out' <<<"$message"; then
    result="silent"
else
    reason=$(head -n 1 <<<"$message" | sed 's/^.*: //')
    nm_fail "$NM_EXIT_REMOTE" "CONNECT_FAILED" "no connection to $host: ${reason:-exit code $rc}"
fi

nm_emit ok "$(jq -cn --arg h "$host" --argjson p "$port" --arg r "$result" --arg c "$command" --argjson us "$elapsed" \
    '{target: $h, port: $p, result: $r, command: $c,
      connect_ms: (if $r == "open" then ($us / 1000) else null end)}')"
