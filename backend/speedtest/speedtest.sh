#!/usr/bin/env bash
# backend/speedtest/speedtest.sh - download, upload and latency, from real transfers.
#
# Usage: bash speedtest.sh <max_mb> <seconds>
#   max_mb   data limit PER DIRECTION in MB (1 MB = 1,000,000 bytes), 2-90
#   seconds  how long each main transfer should last, 2-15
#
# Method (one TCP connection at a time, server: speed.cloudflare.com):
#   latency   5 TCP handshakes with the server; the median is reported
#   download  a small probe estimates the speed, then ONE transfer sized to
#             last about <seconds>, never more than max_mb including the probe
#   upload    the same, sending zeros (sent over TLS, which does not compress)
#   Mbps = bytes * 8 / seconds / 1,000,000     (megaBITS; 1 MB/s = 8 Mbps)
#   "seconds" runs from the request being sent to the last byte (download) or
#   the server's answer (upload), so connection set-up is not counted.
# An upload that does not finish gives NO figure: part of it may only have
# reached a local buffer. A download cut off by the time limit does give one,
# because every counted byte really arrived.
#
# curl does the transfers (-w prints its measurements). Live progress comes from
# /proc/<pid>/io, the kernel's count of bytes curl has read and written.
# No sudo. Output: NDJSON lines (started, latency, progress, download, upload,
# error, finished); if nothing could be measured, an error envelope and exit 5.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "speedtest/speedtest"

[[ $# -eq 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: speedtest.sh <max_mb> <seconds>"
nm_is_int_in "$1" 2 90 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the data limit must be 2-90 MB per direction"
nm_is_int_in "$2" 2 15 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the duration must be 2-15 seconds"
nm_has_tool curl || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "curl is not installed; run: sudo apt install curl" "curl"
max_bytes=$((10#$1 * 1000000))
target_s=$((10#$2))
hard_limit=$((target_s * 3))      # a main transfer is stopped after this long

base="https://speed.cloudflare.com"
# Test hook: a local server only, so the test suite uses no internet data.
if [[ "${NM_SPEEDTEST_BASE:-}" =~ ^http://127\.0\.0\.1:[0-9]+$ ]]; then
    base="$NM_SPEEDTEST_BASE"
fi
host="${base#*://}"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 130' INT TERM HUP

now() { date -u +%Y-%m-%dT%H:%M:%SZ; }
emit() { printf '%s\n' "$1"; }

curl_reason() { # curl_reason <exit> <http_code> <errormsg>
    if [[ "$2" == "429" ]]; then echo "the server refused: too many tests in a short time (HTTP 429); try again later"
    elif [[ "$1" == "0" ]]; then echo "the server answered HTTP $2"
    else echo "${3:-curl failed with exit code $1}"; fi
}

fail_phase() { # fail_phase <phase> <message>
    nm_add_error "${1^^}_FAILED" "$1: $2"
    emit "$(jq -cn --arg p "$1" --arg m "$2" '{type: "error", phase: $p, message: $m}')"
}

# transfer <down|up> <bytes> <time_limit> <progress: 0|1>
# Sets T_RC T_CODE T_BYTES T_SECONDS T_IP T_MSG.
transfer() {
    local dir="$1" bytes="$2" limit="$3" show="$4" pid started counter done_bytes
    local fmt='%{http_code}\t%{size_download}\t%{size_upload}\t%{time_pretransfer}\t%{time_total}\t%{remote_ip}\t%{errormsg}'
    if [[ "$dir" == "down" ]]; then
        counter="wchar"
        curl -s -o /dev/null --connect-timeout 10 --max-time "$limit" -w "$fmt" \
            "$base/__down?bytes=$bytes" >"$work/out" &
    else
        counter="rchar"
        truncate -s "$bytes" "$work/payload"     # sparse file of zeros: takes no disk space
        curl -s -o /dev/null --connect-timeout 10 --max-time "$limit" -w "$fmt" \
            -X POST -H 'Content-Type: application/octet-stream' -H 'Expect:' -T "$work/payload" \
            "$base/__up" >"$work/out" &
    fi
    pid=$!
    started=$(date +%s%N)
    if [[ "$show" == "1" ]]; then
        while sleep 0.4; kill -0 "$pid" 2>/dev/null; do
            done_bytes=$(awk -v k="$counter:" '$1 == k {print $2}' "/proc/$pid/io" 2>/dev/null)
            [[ -n "$done_bytes" ]] || continue
            (( done_bytes <= bytes )) || done_bytes=$bytes
            emit "{\"type\":\"progress\",\"phase\":\"${dir}load\",\"bytes\":$done_bytes,\"planned_bytes\":$bytes,\"elapsed_ms\":$(( ($(date +%s%N) - started) / 1000000 ))}"
        done
    fi
    wait "$pid"; T_RC=$?
    local down up pre total
    IFS=$'\t' read -r T_CODE down up pre total T_IP T_MSG <"$work/out"
    if [[ "$dir" == "down" ]]; then T_BYTES="$down"; else T_BYTES="$up"; fi
    T_SECONDS=$(awk -v a="${total:-0}" -v b="${pre:-0}" 'BEGIN {printf "%.6f", a - b}')
}

# measure <down|up> <probe_bytes>: prints the result line, sets M_JSON (or null).
measure() {
    local dir="$1" probe="$2" phase="${1}load" planned used note=""
    M_JSON='null'
    transfer "$dir" "$probe" 20 0
    if [[ "$T_RC" != "0" || "$T_CODE" != "200" ]]; then
        fail_phase "$phase" "$(curl_reason "$T_RC" "$T_CODE" "$T_MSG")"; return
    fi
    used=$T_BYTES
    # Size of the main transfer: estimated speed * target time, within the limit.
    planned=$(awk -v b="$T_BYTES" -v s="$T_SECONDS" -v t="$target_s" -v max="$((max_bytes - probe))" \
        'BEGIN {p = (s > 0 ? b / s * t : max); if (p < 500000) p = 500000; if (p > max) p = max; printf "%d", p}')
    transfer "$dir" "$planned" "$hard_limit" 1
    # speed.cloudflare.com answers HTTP 403 to some sizes (seen: most between 10
    # and 20 MB), without sending anything. 10 MB is accepted, so use that.
    if [[ "$dir" == "down" && "$T_CODE" == "403" && "$planned" -gt 10000000 ]]; then
        planned=10000000
        transfer "$dir" "$planned" "$hard_limit" 1
    fi
    if [[ "$T_RC" == "28" && "$dir" == "down" && "${T_BYTES:-0}" -gt 0 && "$T_CODE" == "200" ]]; then
        note="stopped at the ${hard_limit} s limit; every counted byte arrived"
    elif [[ "$T_RC" == "28" && "$dir" == "up" ]]; then
        fail_phase "$phase" "the upload did not finish within $hard_limit s, so no speed is given"; return
    elif [[ "$T_RC" != "0" || "$T_CODE" != "200" ]]; then
        fail_phase "$phase" "$(curl_reason "$T_RC" "$T_CODE" "$T_MSG")"; return
    fi
    M_JSON=$(jq -cn --argjson b "$T_BYTES" --argjson s "$T_SECONDS" --argjson planned "$planned" \
        --argjson used "$used" --arg note "$note" \
        '{bytes: $b, seconds: $s, mbps: ($b * 8 / $s / 1000000), planned_bytes: $planned,
          probe_bytes: $used, note: (if $note == "" then null else $note end)}')
    emit "$(jq -c --arg t "$phase" '{type: $t} + .' <<<"$M_JSON")"
}

nm_add_source "curl -w '%{time_connect}' $base/__down?bytes=0"
nm_add_source "curl -o /dev/null -w '%{size_download} %{time_total}' $base/__down?bytes=<n>"
nm_add_source "curl -X POST -T <file> -w '%{size_upload} %{time_total}' $base/__up"
test_started=$(date +%s%N)
emit "$(jq -cn --arg t "$(now)" --arg h "$host" --argjson m "$max_bytes" --argjson s "$target_s" \
    '{type: "started", time: $t, server: $h, max_bytes_per_direction: $m, target_seconds: $s}')"

# ---- Latency ---------------------------------------------------------------
samples=""; ip=""; site=""; reason=""
for _ in 1 2 3 4 5; do
    line=$(curl -s -D "$work/headers" -o /dev/null --connect-timeout 5 --max-time 10 \
        -w '%{http_code}\t%{time_namelookup}\t%{time_connect}\t%{remote_ip}\t%{errormsg}' "$base/__down?bytes=0"); rc=$?
    IFS=$'\t' read -r code dns conn ip_now msg <<<"$line"
    if [[ $rc -ne 0 || "$code" != "200" ]]; then
        reason=$(curl_reason "$rc" "$code" "$msg")
        [[ -z "$samples" ]] && break      # not reachable at all: do not wait five times
        continue
    fi
    ip="$ip_now"
    samples+="$(awk -v c="$conn" -v d="$dns" 'BEGIN {printf "%.3f", (c - d) * 1000}')"$'\n'
    # CF-RAY ends in the airport code of the Cloudflare site, e.g. "...-ADD".
    site=$(tr -d '\r' <"$work/headers" | sed -n 's/^[Cc][Ff]-[Rr][Aa][Yy]: .*-\([A-Z]\{3\}\)$/\1/p' | head -n 1)
done
if [[ -z "$samples" ]]; then
    nm_fail "$NM_EXIT_REMOTE" "SERVER_UNREACHABLE" "the test server $host could not be reached: $reason"
fi
latency=$(jq -Rcs 'split("\n") | map(select(length > 0) | tonumber) | sort as $s
    | {samples_ms: ., min_ms: $s[0], max_ms: $s[-1],
       median_ms: (if ($s | length) % 2 == 1 then $s[(($s | length) - 1) / 2]
                   else ($s[($s | length) / 2 - 1] + $s[($s | length) / 2]) / 2 end)}' <<<"$samples")
emit "$(jq -c --arg ip "$ip" --arg site "$site" \
    '{type: "latency"} + . + {server_ip: $ip, site: (if $site == "" then null else $site end)}' <<<"$latency")"

# ---- Transfers ---------------------------------------------------------------
measure down 500000; download="$M_JSON"
measure up 250000;   upload="$M_JSON"

complete=true
[[ "$download" != "null" && "$upload" != "null" ]] || complete=false
emit "$(jq -cn --arg t "$(now)" --arg h "$host" --arg ip "$ip" --arg site "$site" --argjson complete "$complete" \
    --argjson l "$latency" --argjson d "$download" --argjson u "$upload" --argjson e "$NM_ERRORS" --argjson src "$NM_SOURCES" \
    --argjson dur "$(( ($(date +%s%N) - test_started) / 1000000 ))" \
    '{type: "finished", time: $t, complete: $complete, duration_s: ($dur / 1000),
      server: {host: $h, ip: $ip, site: (if $site == "" then null else $site end)},
      latency: $l, download: $d, upload: $u, errors: $e, sources: $src,
      data_used_bytes: ([$d, $u] | map(select(. != null) | .bytes + .probe_bytes) | add // 0)}')"
exit 0
