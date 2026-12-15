#!/usr/bin/env bash
# backend/utilities/compare.sh - compare two files.
#
# Usage: bash compare.sh <file A> <file B>     (absolute paths, no sudo)
#
# Commands:
#   cmp <A> <B>    compares byte by byte and names the first difference
#   diff <A> <B>   finds the lines that were removed and added. The line-format
#                  options print every line of both files with a mark in front:
#                  "=" in both, "-" only in A, "+" only in B.
# Both only read the files. Files with zero bytes in them are treated as binary
# and compared with cmp alone. Text files are limited to 2 MB each.

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "utilities/compare"
readonly MAX_BYTES=2000000

[[ $# -eq 2 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "usage: compare.sh <file A> <file B>"
a="$1"; b="$2"
for f in "$a" "$b"; do
    [[ "$f" == /* ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "the path must be absolute: $f"
    [[ -e "$f" ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "${f##*/} does not exist"
    [[ -f "$f" ]] || nm_fail "$NM_EXIT_COMMAND_FAILED" "FILE_ERROR" "${f##*/} is not a regular file"
    [[ -r "$f" ]] || nm_fail "$NM_EXIT_PERMISSION" "PERMISSION_DENIED" "${f##*/} may not be read"
done
for t in cmp diff; do
    nm_has_tool "$t" || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "$t is not installed; run: sudo apt install diffutils" "$t"
done

size_a=$(stat -Lc %s -- "$a"); size_b=$(stat -Lc %s -- "$b")
nm_add_source "cmp ${a##*/} ${b##*/}"
first=$(LC_ALL=C cmp -- "$a" "$b" 2>/dev/null); rc=$?
(( rc <= 1 )) || nm_fail "$NM_EXIT_COMMAND_FAILED" "COMMAND_FAILED" "cmp could not read the files"
identical=false; (( rc == 0 )) && identical=true
# "A B differ: byte 12, line 3" ("char" in some language settings). When one file is the start of the other, cmp
# writes to stderr instead and the first difference is right after the shorter one.
byte=$(sed -n 's/.* \(byte\|char\) \([0-9]*\), line [0-9]*$/\2/p' <<<"$first")
if [[ "$identical" == false && -z "$byte" ]]; then
    byte=$(( (size_a < size_b ? size_a : size_b) + 1 ))
fi

has_zero() { [[ $(head -c "$MAX_BYTES" -- "$1" | tr -d '\0' | wc -c) -ne $(head -c "$MAX_BYTES" -- "$1" | wc -c) ]]; }
kind="text"
if has_zero "$a" || has_zero "$b"; then
    kind="binary"
elif (( size_a > MAX_BYTES || size_b > MAX_BYTES )); then
    kind="too_large"
fi

lines='[]'; endings=false
if [[ "$kind" == "text" ]]; then
    nm_add_source "diff ${a##*/} ${b##*/}"
    work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
    diff --unchanged-line-format='=%l
' --old-line-format='-%l
' --new-line-format='+%l
' -- "$a" "$b" >"$work/out" 2>"$work/err"
    rc=$?
    (( rc <= 1 )) || nm_fail "$NM_EXIT_COMMAND_FAILED" "COMMAND_FAILED" "diff failed: $(head -n 1 "$work/err")"
    if [[ "$identical" == false ]] && diff -q --strip-trailing-cr -- "$a" "$b" >/dev/null 2>&1; then
        endings=true      # Windows (CRLF) against Unix (LF) line endings
    fi
    lines=$(jq -Rcn '[inputs]' "$work/out")
fi

data=$(jq -c --argjson same "$identical" --arg kind "$kind" --argjson sa "$size_a" --argjson sb "$size_b" \
    --arg byte "$byte" --argjson endings "$endings" \
    '{identical: $same, kind: $kind, size_a: $sa, size_b: $sb,
      first_difference_byte: (if $byte == "" then null else ($byte | tonumber) end),
      only_line_endings: $endings, lines: .}' <<<"$lines")
nm_emit ok "$data"
