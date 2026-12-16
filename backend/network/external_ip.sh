#!/usr/bin/env bash
# backend/network/external_ip.sh - the address this connection has on the internet.
#
# Usage: bash external_ip.sh       (no arguments, no sudo)
#
# Command: curl https://speed.cloudflare.com/cdn-cgi/trace
#   Behind a router or WSL no local command knows this address: only a server
#   outside sees it. Cloudflare answers with the address the request came from
#   and the country it belongs to. Nothing is sent except the request itself.
# The provider's name is not part of the answer, so it is not reported.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "network/external_ip"
[[ $# -eq 0 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "external_ip takes no arguments"
nm_has_tool curl || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "curl is not installed; run: sudo apt install curl" "curl"

url="https://speed.cloudflare.com/cdn-cgi/trace"
nm_add_source "curl $url"
errors=$(mktemp); trap 'rm -f "$errors"' EXIT
if ! answer=$(curl -fsS --connect-timeout 6 --max-time 12 "$url" 2>"$errors"); then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "COMMAND_FAILED" "$(head -n 1 "$errors" | sed 's/^curl: ([0-9]*) //')"
fi
field() { sed -n "s/^$1=//p" <<<"$answer" | head -n 1; }
ip=$(field ip); country=$(field loc)
[[ "$ip" =~ ^[0-9a-fA-F.:]{3,45}$ ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "PARSE_FAILED" "the answer holds no address"
[[ "$country" =~ ^[A-Z]{2}$ && "$country" != "XX" ]] || country=""
nm_emit ok "$(jq -cn --arg ip "$ip" --arg c "$country" '{ip: $ip, country: (if $c == "" then null else $c end)}')"
