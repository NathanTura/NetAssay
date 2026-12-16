#!/usr/bin/env bash
# backend/diagnostics/web_check.sh - does a website answer, and with what page?
#
# Usage: bash web_check.sh <host>
#
# Command: curl -L https://<host>/   and, when that cannot connect, http://<host>/
# The page is asked for by NAME, as a browser does. One server often holds many
# websites and chooses by the name in the request, so the same server asked by
# its bare address can show a different page or "404 Not Found".
#
# Results (exit 0, because both are answers):
#   page   something answered: HTTP status, title, final address, time
#   none   no web server could be reached; "reason" is curl's own message
# The page is read for its title only and is not kept.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "diagnostics/web_check"

[[ $# -eq 1 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: web_check.sh <host>"
host="$1"
nm_is_target "$host" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$host' is not a valid hostname or IP address"
nm_has_tool curl || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "curl is not installed; run: sudo apt install curl" "curl"

[[ "$host" == *:* ]] && place="[$host]" || place="$host"   # an IPv6 address in a URL
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
sep=$'\x1f'
reason=""; code="000"
for scheme in https http; do
    url="$scheme://$place/"
    nm_add_source "curl -L $url"
    answer=$(curl -sS -L -g --proto '=http,https' --max-redirs 5 --connect-timeout 6 --max-time 12 --max-filesize 5000000 \
        -o "$work/page" -w "%{http_code}$sep%{time_total}$sep%{url_effective}$sep%{remote_ip}" "$url" 2>"$work/error")
    IFS="$sep" read -r code seconds final ip <<<"$answer"
    [[ "$code" =~ ^[1-9][0-9][0-9]$ ]] && break
    # The reason for https is kept: it says more than the failure of the fallback.
    [[ -n "$reason" ]] || reason=$(head -n 1 "$work/error" | sed 's/^curl: ([0-9]*) //')
done

if [[ ! "$code" =~ ^[1-9][0-9][0-9]$ ]]; then
    nm_emit ok "$(jq -cn --arg h "$host" --arg r "${reason:-no answer}" '{target: $h, result: "none", reason: $r}')"
    exit 0
fi
title=$(head -c 300000 "$work/page" 2>/dev/null | tr '\r\n\t\0' '    ' | iconv -f UTF-8 -t UTF-8 -c 2>/dev/null |
    grep -o -i -m 1 '<title[^>]*>[^<]*' | head -n 1 | sed 's/^<[^>]*>//; s/  */ /g; s/^ //; s/ $//' | cut -c 1-200)
nm_emit ok "$(jq -cn --arg h "$host" --argjson c "$code" --arg s "$seconds" --arg u "$final" --arg i "$ip" --arg t "$title" \
    '{target: $h, result: "page", status: $c, time_ms: (($s | tonumber) * 1000), url: $u, address: $i,
      title: (if $t == "" then null else $t end)}')"
