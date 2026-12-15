#!/usr/bin/env bash
# backend/packet_analysis/read.sh - list the packets of a capture file.
#
# Usage: bash read.sh <file> <max_rows> [display filter]
#   max_rows 1-5000
#   filter   Wireshark display filter, e.g. tcp.port == 443: decides what is
#            SHOWN. The file itself is never changed.
#
# Commands (no sudo: reading a file needs no capture permission):
#   capinfos -M <file>                        packet count, duration, size
#   tshark -n -r <file> -Y <filter> -T fields decoded columns, one packet per line
# Exit: 2 bad input or filter, 3 tool missing, 6 unreadable file.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "packet_analysis/read"

[[ $# -eq 2 || $# -eq 3 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: read.sh <file> <max_rows> [display filter]"
file="$1"; limit="$2"; filter="${3:-}"
nm_is_int_in "$limit" 1 5000 || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "max_rows must be 1-5000"
[[ "$file" == /* ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the file must be an absolute path"
[[ ${#filter} -le 1000 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_FILTER" "the display filter is too long"
[[ -f "$file" && -r "$file" ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "the file does not exist or cannot be read"
for t in tshark capinfos; do
    nm_has_tool "$t" || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "$t is not installed; run: sudo apt install tshark" "$t"
done

nm_add_source "capinfos -M ${file##*/}"
if ! info=$(timeout 60 capinfos -M -c -u -t "$file" 2>&1); then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "not a readable capture file: $(head -n 1 <<<"$info" | sed 's/^capinfos: //')"
fi
field() { sed -n "s/^$1: *//p" <<<"$info" | head -n 1; }
type=$(field "File type")
# TShark can open many kinds of file, even plain text; only captures are wanted.
if [[ "$type" != *pcap* ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "not a PCAP or PCAPNG capture file (TShark sees: ${type:-unknown})"
fi
total=$(field "Number of packets"); total="${total%% *}"
duration=$(field "Capture duration"); duration="${duration%% *}"

sep=$'\x1f'      # a control character cannot appear inside a tshark field
columns=(frame.number frame.time_epoch _ws.col.def_src _ws.col.def_dst tcp.srcport tcp.dstport
         udp.srcport udp.dstport _ws.col.protocol frame.len tcp.flags.str dns.qry.name
         dns.flags.response http.request.method http.host http.request.uri http.response.code
         tls.handshake.extensions_server_name _ws.col.info)
args=(-n -r "$file" -T fields -E "separator=$sep" -E occurrence=f)
for c in "${columns[@]}"; do args+=(-e "$c"); done
shown_filter=""
if [[ -n "$filter" ]]; then
    args+=(-Y "$filter"); shown_filter=" -Y '$filter'"
fi
nm_add_source "tshark -n -r ${file##*/}$shown_filter -T fields"

errors=$(mktemp); trap 'rm -f "$errors"' EXIT
# One row more than asked for shows whether the list was cut.
rows=$(timeout 120 tshark "${args[@]}" 2>"$errors" | head -n $((limit + 1)); exit "${PIPESTATUS[0]}"); rc=$?
# A full list means head closed the pipe on purpose; tshark's complaint about that is no error.
[[ -n "$rows" && $(wc -l <<<"$rows") -gt "$limit" ]] && rc=0
message=$(grep -v 'Running as user' "$errors" | head -n 2 | tr '\n' ' ' | sed 's/^tshark: //; s/ *$//')
if [[ $rc -eq 124 ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "TIMEOUT" "reading the file took too long"
elif [[ $rc -ne 0 && $rc -ne 141 && -n "$filter" && -z "$rows" ]]; then   # 141: head closed the pipe, fine
    nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_FILTER" "${message:-the display filter was not accepted}"
elif [[ $rc -ne 0 && $rc -ne 141 && -z "$rows" ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "${message:-tshark failed with exit code $rc}"
fi
status="ok"
if [[ $rc -ne 0 && $rc -ne 141 ]]; then    # e.g. a capture cut off in the middle of a packet
    nm_add_error "FILE_INCOMPLETE" "${message:-tshark stopped early}"; status="partial"
fi

data=$(jq -Rcs --arg sep "$sep" --argjson limit "$limit" --argjson total "${total:-0}" --arg dur "$duration" \
    --arg f "$filter" --arg type "$type" '
  def num: if . == "" or . == null then null else (tonumber? // null) end;
  def text: if . == "" or . == null then null else . end;
  # "·······A··S·" -> "SYN, ACK"
  def flags: if . == "" or . == null then null else . as $f
    | [["S", "SYN"], ["A", "ACK"], ["P", "PSH"], ["F", "FIN"], ["R", "RST"], ["U", "URG"]]
    | map(select(.[0] as $l | $f | contains($l)) | .[1]) | join(", ") | if . == "" then "none" else . end end;
  (split("\n") | map(select(length > 0) | split($sep) | {
      number: (.[0] | num), time_epoch: (.[1] | num), source: (.[2] | text), destination: (.[3] | text),
      source_port: ((.[4] | num) // (.[6] | num)), destination_port: ((.[5] | num) // (.[7] | num)),
      protocol: (.[8] | text), length: (.[9] | num), tcp_flags: (.[10] | flags),
      dns_name: (.[11] | text), dns_response: (if (.[12] | text) == null then null else (.[12] | IN("1", "True")) end),
      http_method: (.[13] | text), http_host: (.[14] | text), http_uri: (.[15] | text), http_status: (.[16] | num),
      tls_server_name: (.[17] | text), info: (.[18] | text)})) as $p
  | {packets: $p[:$limit], truncated: (($p | length) > $limit), display_filter: $f,
     file: {packets: $total, duration_s: ($dur | num), type: $type}}' <<<"$rows")
[[ -n "$data" ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "PARSE_FAILED" "could not read tshark's output"
nm_emit "$status" "$data"
