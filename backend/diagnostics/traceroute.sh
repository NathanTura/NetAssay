#!/usr/bin/env bash
# backend/diagnostics/traceroute.sh - the routers on the path to a host.
#
# Usage: bash traceroute.sh <target> [max_hops]
#   target    hostname, IPv4 or IPv6 address
#   max_hops  1-30 (default 20)
#
# Command: traceroute -n -w 2 -q 1 -m <max_hops> <target>
#   Sends probes with TTL 1, 2, 3, ...; each router that drops a probe because
#   its TTL reached 0 answers "time exceeded", which reveals that hop.
#   -n numeric output   -w 2 wait 2 s per probe   -q 1 one probe per hop
#   "*" means that router sent no answer (often filtered); it is reported as a
#   timeout, never filled in. Default UDP probes need no sudo.
# Fallback when traceroute is missing: tracepath -n -m <max_hops> <target>.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "diagnostics/traceroute"

target="${1:-}"
max_hops="${2:-20}"
[[ $# -le 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: traceroute.sh <target> [max_hops]"
nm_is_target "$target" || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "'$target' is not a valid hostname or IP address"
nm_is_int_in "$max_hops" 1 30 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "max_hops must be a whole number from 1 to 30"

limit=$((max_hops * 4 + 10))
if nm_has_tool traceroute; then
    tool="traceroute"
    command_line="traceroute -n -w 2 -q 1 -m $max_hops $target"
    nm_add_source "$command_line"
    output=$(timeout "$limit" traceroute -n -w 2 -q 1 -m "$max_hops" "$target" 2>&1)
    rc=$?
    # " 3  *"  or  " 2  172.20.10.1  5.274 ms"  or  "10  1.1.1.1  36.283 ms !H"
    hops=$(awk 'NR > 1 && $1 ~ /^[0-9]+$/ {
                if ($2 == "*") { printf "%s\t\t\t\n", $1 }
                else { note = ""; for (i = 5; i <= NF; i++) note = note $i " ";
                       printf "%s\t%s\t%s\t%s\n", $1, $2, $3, note } }' <<<"$output")
    destination=$(sed -n 's/^traceroute to [^ ]* (\([^)]*\)).*/\1/p' <<<"$output" | head -n 1)
elif nm_has_tool tracepath; then
    tool="tracepath"
    command_line="tracepath -n -m $max_hops $target"
    nm_add_source "$command_line"
    output=$(timeout "$limit" tracepath -n -m "$max_hops" "$target" 2>&1)
    rc=$?
    # " 1:  172.18.144.1   0.345ms"  or " 3:  no reply"
    hops=$(awk '$1 ~ /^[0-9]+:$/ { h = $1; sub(":", "", h);
                if ($2 == "no") { printf "%s\t\t\t\n", h }
                else { t = $3; sub("ms", "", t); printf "%s\t%s\t%s\t\n", h, $2, t } }' <<<"$output" \
           | awk -F'\t' '!seen[$1]++')
    destination=""
else
    nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "neither traceroute nor tracepath is installed; run: sudo apt install traceroute" "traceroute"
fi

if [[ $rc -eq 124 ]]; then
    nm_add_error "TIMEOUT" "$tool did not finish within $limit s; hops shown are the ones received"
fi
if [[ -z "$hops" ]]; then
    message=$(head -n 1 <<<"$output")
    nm_fail "$NM_EXIT_REMOTE" "TRACE_FAILED" "${message:-$tool produced no hops}"
fi

hops_json=$(printf '%s\n' "$hops" | jq -Rcs 'split("\n") | map(select(length > 0) | split("\t")
    | {hop: (.[0] | tonumber),
       address: (if (.[1] // "") == "" then null else .[1] end),
       rtt_ms: (if (.[2] // "") == "" then null else (.[2] | tonumber? // null) end),
       timeout: ((.[1] // "") == ""),
       note: (if ((.[3] // "") | gsub(" +$"; "")) == "" then null else ((.[3]) | gsub(" +$"; "")) end)})')

data=$(jq -cn --arg target "$target" --arg dest "$destination" --argjson max "$max_hops" \
    --arg tool "$tool" --argjson hops "$hops_json" --arg cmd "$command_line" '
    ($hops | map(select(.address != null)) | last | .address // null) as $lastAddr
    | {target: $target, destination: (if $dest == "" then null else $dest end), max_hops: $max,
       tool: $tool, command: $cmd, hops: $hops,
       answered_hops: ($hops | map(select(.timeout | not)) | length),
       silent_hops: ($hops | map(select(.timeout)) | length),
       reached: ($dest != "" and $lastAddr == $dest)}')

status="ok"
if [[ $(jq -r '.reached' <<<"$data") != "true" ]]; then
    nm_add_error "NOT_REACHED" "the destination did not answer within $max_hops hops"
    status="partial"
fi
nm_emit "$status" "$data"
exit "$NM_EXIT_OK"
