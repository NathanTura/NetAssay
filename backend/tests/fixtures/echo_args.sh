#!/usr/bin/env bash
# Test fixture: returns every argument it received, so the C++ runner tests
# can prove that arguments arrive literally (no shell interpretation).
source "$(dirname "${BASH_SOURCE[0]}")/../../lib/common.sh"
nm_init "tests/echo_args"
args=$(printf '%s\0' "$@" | jq -Rs 'split("\u0000") | .[:-1]')
if [[ $# -eq 0 ]]; then args='[]'; fi
nm_emit ok "$(jq -cn --argjson a "$args" --argjson n "$#" '{argc: $n, args: $a}')"
