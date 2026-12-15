#!/usr/bin/env bash
# backend/diagnostics/dns_lookup.sh - forward and reverse DNS lookups.
#
# Usage: bash dns_lookup.sh forward <hostname>     A and AAAA records
#        bash dns_lookup.sh reverse <ip-address>   PTR record
#
# Commands:
#   dig +noall +comments +answer +stats <TYPE> <name>
#       asks the configured DNS server directly and shows the answer section,
#       the status (NOERROR, NXDOMAIN, SERVFAIL...), the server and query time.
#   dig ... -x <address>      reverse lookup (PTR in in-addr.arpa / ip6.arpa)
#   getent ahosts <name>      what the system resolver (glibc, /etc/hosts
#                             included) returns: what programs really use.
# None of these need sudo.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "diagnostics/dns_lookup"

mode="${1:-}"
query="${2:-}"
[[ $# -eq 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: dns_lookup.sh forward|reverse <name-or-address>"
case "$mode" in
    forward) nm_is_hostname "$query" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$query' is not a valid hostname" ;;
    reverse) { nm_is_ipv4 "$query" || nm_is_ipv6 "$query"; } || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$query' is not an IP address" ;;
    *) nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "mode must be forward or reverse" ;;
esac

status="ok"

# dig_query <TYPE|-x> <name>: puts one JSON object into $answer.
# Not called as $(dig_query ...): in a subshell the recorded commands, errors and
# the status would be lost.
dig_query() {
    local type="$1" name="$2" out rc
    if [[ "$type" == "-x" ]]; then
        nm_add_source "dig +noall +comments +answer +stats -x $name"
        out=$(timeout 15 dig +time=3 +tries=2 +noall +comments +answer +stats -x "$name" 2>&1); rc=$?
        type="PTR"
    else
        nm_add_source "dig +noall +comments +answer +stats $type $name"
        out=$(timeout 15 dig +time=3 +tries=2 +noall +comments +answer +stats "$type" "$name" 2>&1); rc=$?
    fi
    local rstatus server qtime answers
    rstatus=$(sed -n 's/.*status: \([A-Z]*\),.*/\1/p' <<<"$out" | head -n 1)
    server=$(sed -n 's/^;; SERVER: \([^#]*\)#.*/\1/p' <<<"$out" | head -n 1)
    qtime=$(sed -n 's/^;; Query time: \([0-9]*\) msec.*/\1/p' <<<"$out" | head -n 1)
    # Answer lines: "example.com.  346  IN  A  104.20.23.154"
    answers=$(awk '$0 !~ /^;/ && NF >= 5 && $3 == "IN" {
                     v = $5; for (i = 6; i <= NF; i++) v = v " " $i;
                     printf "%s\t%s\t%s\t%s\n", $1, $2, $4, v }' <<<"$out" \
        | jq -Rcs 'split("\n") | map(select(length > 0) | split("\t")
                   | {name: .[0], ttl: (.[1] | tonumber), type: .[2], value: .[3]})')
    if [[ -z "$rstatus" ]]; then
        # dig could not reach any server ("connection timed out; no servers could be reached")
        rstatus="NO_ANSWER"
        nm_add_error "DNS_UNREACHABLE" "$type query for $name: $(grep -m1 -v '^$' <<<"$out" | sed 's/^;; //')"
        status="partial"
    fi
    answer=$(jq -cn --arg type "$type" --arg st "$rstatus" --arg server "$server" --arg q "$qtime" \
           --argjson answers "$answers" --argjson rc "$rc" \
        '{type: $type, status: $st, server: (if $server == "" then null else $server end),
          query_time_ms: (if $q == "" then null else ($q | tonumber) end),
          answers: $answers, exit_code: $rc}')
}

queries='[]'
if nm_has_tool dig; then
    if [[ "$mode" == "forward" ]]; then
        dig_query A "$query"; a="$answer"
        dig_query AAAA "$query"; aaaa="$answer"
        queries=$(jq -cn --argjson a "$a" --argjson b "$aaaa" '[$a, $b]')
    else
        dig_query -x "$query"; ptr="$answer"
        queries=$(jq -cn --argjson a "$ptr" '[$a]')
    fi
else
    nm_add_error "MISSING_TOOL" "dig is not installed (sudo apt install bind9-dnsutils); only the system resolver was asked" "dig"
    status="partial"
fi

# System resolver view (forward only): unique addresses getent returns.
system='[]'
if [[ "$mode" == "forward" ]] && nm_has_tool getent; then
    nm_add_source "getent ahosts $query"
    system=$(timeout 15 getent ahosts "$query" 2>/dev/null | awk '{print $1}' | awk '!seen[$0]++' \
             | jq -Rcs 'split("\n") | map(select(length > 0))')
fi

data=$(jq -cn --arg mode "$mode" --arg q "$query" --argjson queries "$queries" --argjson system "$system" '
    {mode: $mode, query: $q, queries: $queries, system_resolver: $system,
     server: ([$queries[].server | select(. != null)] | first // null),
     found: (([$queries[].answers[]] | length) > 0 or ($system | length) > 0),
     addresses: ([$queries[].answers[] | select(.type == "A" or .type == "AAAA") | .value] | unique),
     names: ([$queries[].answers[] | select(.type == "PTR" or .type == "CNAME") | .value]),
     nxdomain: any($queries[]; .status == "NXDOMAIN")}')

nm_emit "$status" "$data"
exit "$NM_EXIT_OK"
