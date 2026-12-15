#!/usr/bin/env bash
# backend/packet_analysis/details.sh - everything TShark knows about one packet.
#
# Usage: bash details.sh <file> <frame number>
#
# Commands (no sudo):
#   tshark -r <file> -c <n> -Y "frame.number == <n>" -T pdml
#       PDML is XML holding the decoded protocol tree (Ethernet > IP > TCP ...)
#   tshark ... -x       the raw bytes as a hex dump
# -c <n> stops reading after packet n, so later packets cost nothing.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "packet_analysis/details"

[[ $# -eq 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: details.sh <file> <frame number>"
file="$1"; frame="$2"
[[ "$file" == /* ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the file must be an absolute path"
[[ "$frame" =~ ^[1-9][0-9]{0,8}$ ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the frame number must be a positive whole number"
nm_has_tool tshark || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "tshark is not installed; run: sudo apt install tshark" "tshark"
[[ -f "$file" && -r "$file" ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "the file does not exist or cannot be read"

select=(-n -r "$file" -c "$frame" -Y "frame.number == $frame")
nm_add_source "tshark -n -r ${file##*/} -Y 'frame.number == $frame' -T pdml"
nm_add_source "tshark -n -r ${file##*/} -Y 'frame.number == $frame' -x"
pdml=$(timeout 60 tshark "${select[@]}" -T pdml 2>/dev/null)
hex=$(timeout 60 tshark "${select[@]}" -P -x 2>/dev/null | tail -n +2 | sed '/./,$!d')
grep -q '<packet>' <<<"$pdml" || nm_fail "$NM_EXIT_COMMAND_FAILED" "NOT_FOUND" "the file has no packet number $frame"
# Passed through files: a large packet would not fit on a command line.
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
printf '%s' "$pdml" >"$work/pdml"; printf '%s' "$hex" >"$work/hex"
jq -cn --argjson n "$frame" --rawfile p "$work/pdml" --rawfile h "$work/hex" --argjson src "$NM_SOURCES" --arg t "$(nm_timestamp)" \
    '{schema: 1, script: "packet_analysis/details", status: "ok", collected_at: $t, sources: $src,
      data: {frame: $n, pdml: $p, hex: $h}, errors: []}'
