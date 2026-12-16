#!/usr/bin/env bash
# backend/packet_analysis/capture.sh - capture packets to a PCAPNG file.
#
# Usage: bash capture.sh <interface> <seconds> <max_packets> <output.pcapng> [capture filter]
#   seconds 1-300, max_packets 1-100000
#   output   a new file under /mnt/<drive>/ (so Windows can open it too)
#   filter   BPF capture filter, e.g. "tcp port 443": decides what is SAVED
#
# Command: dumpcap -i <if> -f <filter> -a duration:<s> -c <n> -w <file>
#   dumpcap is Wireshark's small capture program. It needs the capabilities
#   cap_net_raw and cap_net_admin, which the Ubuntu package grants to members
#   of the "wireshark" group; this script never uses sudo.
#
# To stop early the app creates "<output>.stop"; dumpcap is then ended politely
# (SIGINT) so that everything captured so far is kept.
#
# While dumpcap writes, a second pipeline follows the growing file and decodes it:
#   tail -f capture.pcapng | tshark -l -n -r - -T fields | jq
# so packets can be shown as they arrive. It stops after $LIVE_PACKETS packets;
# the capture itself goes on, and the saved file has them all.
#
# Output: NDJSON lines (started, packet, progress, finished) or an error envelope:
#   exit 3 tool missing, 4 no permission, 6 interface or capture problem.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
source "$(dirname "${BASH_SOURCE[0]}")/../lib/packets.sh"
nm_init "packet_analysis/capture"

bad() { nm_fail "$NM_EXIT_INVALID_INPUT" "$1" "$2"; }
[[ $# -eq 4 || $# -eq 5 ]] || bad "INVALID_INPUT" "usage: capture.sh <interface> <seconds> <max_packets> <output> [filter]"
iface="$1"; seconds="$2"; max="$3"; output="$4"; filter="${5:-}"
[[ "$iface" =~ ^[A-Za-z0-9][A-Za-z0-9_.@-]{0,30}$ ]] || bad "INVALID_INPUT" "'$iface' is not a valid interface name"
nm_is_int_in "$seconds" 1 300 || bad "INVALID_INPUT" "the duration must be 1-300 seconds"
nm_is_int_in "$max" 1 100000 || bad "INVALID_INPUT" "the packet limit must be 1-100000"
[[ "$output" =~ ^/mnt/[a-z]/.+\.pcapng$ && "$output" != *"/../"* ]] || bad "INVALID_INPUT" "the output must be a .pcapng file on a Windows drive"
[[ -d "$(dirname "$output")" ]] || bad "INVALID_INPUT" "the output folder does not exist"
[[ ! -e "$output" ]] || bad "INVALID_INPUT" "the output file already exists"
[[ ${#filter} -le 1000 ]] || bad "INVALID_FILTER" "the capture filter is too long"

dumpcap=$(command -v dumpcap) || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "dumpcap is not installed; run: sudo apt install wireshark-common" "dumpcap"
[[ -x "$dumpcap" ]] || nm_fail "$NM_EXIT_PERMISSION" "PERMISSION_DENIED" "your user may not run dumpcap: join the wireshark group, then restart WSL"
if [[ "$iface" != "any" && ! -e "/sys/class/net/$iface" ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "INTERFACE_ERROR" "there is no network interface named $iface"
fi

LIVE_PACKETS=2000
work=$(mktemp -d)
pid=""; live=""
cleanup() {
    [[ -n "$pid" ]] && kill "$pid" 2>/dev/null
    [[ -n "$live" ]] && pkill -P "$live" 2>/dev/null
    rm -rf "$work"; rm -f "$output.stop"
}
trap cleanup EXIT
trap 'exit 130' INT TERM HUP

# Without -q dumpcap reports a running "Packets: <n>" count, used for progress.
args=(-i "$iface" -a "duration:$seconds" -c "$max" -w "$work/capture.pcapng")
[[ -n "$filter" ]] && args+=(-f "$filter")
now() { date -u +%Y-%m-%dT%H:%M:%SZ; }

dumpcap "${args[@]}" 2>"$work/log" &
pid=$!
started=$(date +%s%N)
# dumpcap prints "File: ..." once it is really capturing.
while kill -0 "$pid" 2>/dev/null && ! grep -q '^File:' "$work/log"; do sleep 0.1; done
if grep -q '^File:' "$work/log"; then
    printf '%s\n' "$(jq -cn --arg t "$(now)" --arg i "$iface" --argjson s "$seconds" --argjson m "$max" --arg f "$filter" --arg w "$work/capture.pcapng" \
        '{type: "started", time: $t, work_file: $w, interface: $i, max_seconds: $s, max_packets: $m, capture_filter: $f}')"
    if nm_has_tool tshark; then
        # Long texts are shortened so that each packet is written in one piece
        # and cannot mix with the progress lines. read.sh gives them in full.
        {
            tail -c +1 -s 0.2 --pid="$pid" -f "$work/capture.pcapng" 2>/dev/null |
                tshark -l -n -r - -c "$LIVE_PACKETS" "${NM_PACKET_FIELDS[@]}" 2>/dev/null |
                jq -Rc --unbuffered -L "$NM_LIB" --arg sep "$NM_PACKET_SEP" 'include "packets";
                    split($sep) | packet | map_values(if type == "string" then .[:200] else . end) | {type: "packet", packet: .}'
        } &
        live=$!
    fi
fi

reason="limit"
while kill -0 "$pid" 2>/dev/null; do
    if [[ -e "$output.stop" && "$reason" != "stopped" ]]; then
        reason="stopped"
        kill -INT "$pid" 2>/dev/null
    fi
    sleep 0.4
    size=$(stat -c %s "$work/capture.pcapng" 2>/dev/null || echo 0)
    count=$(tr '\r' '\n' <"$work/log" | sed -n 's/^Packets: \([0-9][0-9]*\).*/\1/p' | tail -n 1)
    printf '{"type":"progress","packets":%d,"file_bytes":%d,"elapsed_ms":%d}\n' "${count:-0}" "$size" "$(( ($(date +%s%N) - started) / 1000000 ))"
done
wait "$pid"; rc=$?
pid=""
# The last packets are still being decoded: at most 5 more seconds.
for ((i = 0; i < 50; i++)); do
    [[ -n "$live" ]] && kill -0 "$live" 2>/dev/null || break
    sleep 0.1
done
[[ -n "$live" ]] && pkill -P "$live" 2>/dev/null
live=""
log=$(tr '\r' '\n' <"$work/log")

if [[ ! -s "$work/capture.pcapng" ]] || ! grep -q '^Packets captured:\|^Packets received/dropped' <<<"$log"; then
    message=$(grep -vE '^(Capturing on|File:|Packets: |$)' <<<"$log" | head -n 3 | tr '\n' ' ' | sed 's/^dumpcap: //; s/ *$//')
    if grep -qiE 'permission|not permitted' <<<"$log"; then
        nm_fail "$NM_EXIT_PERMISSION" "PERMISSION_DENIED" "$message"
    elif grep -qi 'capture filter' <<<"$log"; then
        bad "INVALID_FILTER" "$message"
    else
        nm_fail "$NM_EXIT_COMMAND_FAILED" "INTERFACE_ERROR" "${message:-dumpcap failed with exit code $rc}"
    fi
fi

packets=$(capinfos -M -c "$work/capture.pcapng" 2>/dev/null | sed -n 's/^Number of packets: *\([0-9]*\).*/\1/p')
dropped=$(sed -n "s/^Packets received\/dropped on interface .*: [0-9]*\/\([0-9]*\) .*/\1/p" <<<"$log" | awk '{n += $1} END {print n + 0}')
elapsed=$(( ($(date +%s%N) - started) / 1000000 ))
if [[ "$reason" == "limit" ]]; then
    if [[ "${packets:-0}" -ge "$max" ]]; then reason="packet limit"; else reason="time limit"; fi
fi
if ! cp "$work/capture.pcapng" "$output" 2>"$work/err"; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "WRITE_FAILED" "could not save the capture: $(head -n 1 "$work/err")"
fi
printf '%s\n' "$(jq -cn --arg t "$(now)" --arg i "$iface" --arg o "$output" --arg f "$filter" --arg r "$reason" \
    --argjson p "${packets:-0}" --argjson d "$dropped" --argjson e "$elapsed" --argjson b "$(stat -c %s "$output")" \
    '{type: "finished", time: $t, interface: $i, file: $o, file_bytes: $b, packets: $p, dropped: $d,
      duration_s: ($e / 1000), reason: $r, capture_filter: $f}')"
exit 0
