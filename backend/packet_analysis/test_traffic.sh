#!/usr/bin/env bash
# backend/packet_analysis/test_traffic.sh - real traffic to look at in a capture.
#
# Usage: bash test_traffic.sh <interface>
#
# Ubuntu in WSL is often silent for seconds, and an empty capture teaches
# nothing. This sends a little ordinary traffic, spread over about 6 seconds:
#   ping -c 6 1.1.1.1                  ICMP
#   dig @1.1.1.1 example.com           DNS
#   curl http://example.com            TCP and HTTP, readable
#   curl https://example.com           TCP and TLS, encrypted
# On lo everything stays inside Ubuntu: a ping to 127.0.0.1 and a DNS question
# to the usual resolver. The targets are fixed; nothing typed by the user is used.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "packet_analysis/test_traffic"
[[ $# -eq 1 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: test_traffic.sh <interface>"
[[ "$1" =~ ^[A-Za-z0-9][A-Za-z0-9_.@-]{0,30}$ ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$1' is not a valid interface name"

sent=0; answered=0
try() { # try <tool> <args...>: counts it, and whether an answer came
    nm_has_tool "$1" || return
    nm_add_source "$*"
    sent=$((sent + 1))
    "$@" >/dev/null 2>&1 && answered=$((answered + 1))
}

if [[ "$1" == "lo" ]]; then
    try ping -c 3 -n 127.0.0.1
    try dig +time=2 +tries=1 example.com
    try ping -c 3 -n 127.0.0.1
else
    ping -c 6 -W 1 -n 1.1.1.1 >/dev/null 2>&1 &
    pinger=$!
    nm_add_source "ping -c 6 -W 1 -n 1.1.1.1"; sent=1
    sleep 0.8; try dig +time=2 +tries=1 @1.1.1.1 example.com
    sleep 0.8; try curl -s -o /dev/null --max-time 4 http://example.com
    sleep 0.8; try curl -s -o /dev/null --max-time 4 https://example.com
    wait "$pinger" && answered=$((answered + 1))
fi
[[ $sent -gt 0 ]] || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "ping, dig and curl are not installed" "ping"
nm_emit ok "$(jq -cn --argjson s "$sent" --argjson a "$answered" '{sent: $s, answered: $a}')"
