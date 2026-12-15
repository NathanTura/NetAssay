#!/usr/bin/env bash
# backend/lib/common.sh - shared helpers for every Assay backend script.
#
# Contract (docs/IMPLEMENTATION_PLAN.md, section 3): a script prints exactly
# ONE JSON object (the "envelope") on stdout and nothing else. Anything meant
# for humans or logs goes to stderr.
#
# Envelope:
#   {"schema":1,"script":"system/env_check","status":"ok|partial|error",
#    "collected_at":"2026-12-15T10:21:04Z","sources":["uname -r", ...],
#    "data":{...},"errors":[{"code":"MISSING_TOOL","message":"...","tool":"tshark"}]}
#
# Exit codes:
#   0   ok or partial (data present, possibly with some errors)
#   2   invalid input
#   3   missing tool
#   4   permission denied
#   5   target unreachable / remote failure
#   6   a local command failed unexpectedly
#   124 timeout (produced by timeout(1), never by a script itself)
#
# Usage inside a script:
#   source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
#   nm_init "system/env_check"
#   nm_add_source "uname -r"
#   nm_emit ok "$data_json"

# This file is a library: refuse to run on its own.
if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    echo "common.sh is a library; source it from a backend script" >&2
    exit 2
fi

set -o nounset
set -o pipefail

readonly NM_SCHEMA=1
readonly NM_EXIT_OK=0
readonly NM_EXIT_INVALID_INPUT=2
readonly NM_EXIT_MISSING_TOOL=3
readonly NM_EXIT_PERMISSION=4
readonly NM_EXIT_REMOTE=5
readonly NM_EXIT_COMMAND_FAILED=6

NM_SCRIPT="unknown"
NM_SOURCES='[]'   # JSON array of command strings that produced the data
NM_ERRORS='[]'    # JSON array of {code, message, tool?}

# Current time, UTC, ISO-8601.
nm_timestamp() {
    date -u +%Y-%m-%dT%H:%M:%SZ
}

# nm_init <script-id>
# Must be called first. Stops with a fixed error envelope if jq is missing.
nm_init() {
    NM_SCRIPT="$1"
    if ! command -v jq >/dev/null 2>&1; then
        # Without jq we cannot build JSON safely. This message contains no
        # variable text, so printing it by hand cannot produce broken JSON.
        printf '%s\n' '{"schema":1,"script":"unknown","status":"error","collected_at":null,"sources":[],"data":null,"errors":[{"code":"MISSING_TOOL","tool":"jq","message":"jq is not installed. Install it with: sudo apt install jq"}]}'
        exit "$NM_EXIT_MISSING_TOOL"
    fi
}

# nm_has_tool <program>  -> exit status 0 if installed
nm_has_tool() {
    command -v "$1" >/dev/null 2>&1
}

# nm_add_source <command-text>
# Records which command produced (part of) the data.
nm_add_source() {
    NM_SOURCES=$(jq -c --arg s "$1" '. + [$s]' <<<"$NM_SOURCES")
}

# nm_add_error <code> <message> [tool]
nm_add_error() {
    NM_ERRORS=$(jq -c --arg c "$1" --arg m "$2" --arg t "${3:-}" \
        '. + [{code: $c, message: $m} + (if $t == "" then {} else {tool: $t} end)]' \
        <<<"$NM_ERRORS")
}

# nm_require_tool <program>
# Returns 1 and records a MISSING_TOOL error when the program is not installed.
nm_require_tool() {
    if nm_has_tool "$1"; then
        return 0
    fi
    nm_add_error "MISSING_TOOL" "$1 is not installed" "$1"
    return 1
}

# nm_emit <status> <data-json>
# Prints the envelope. status must be ok, partial or error.
nm_emit() {
    local status="$1"
    local data="$2"
    local out

    case "$status" in
        ok|partial|error) ;;
        *)
            nm_add_error "INTERNAL" "script used unknown status '$status'"
            status="error"
            data="null"
            ;;
    esac

    # The data goes in through stdin: Linux limits one command-line argument to
    # 128 KB, which a long packet list or file comparison exceeds.
    if ! out=$(jq -cn \
            --argjson schema "$NM_SCHEMA" \
            --arg script "$NM_SCRIPT" \
            --arg status "$status" \
            --arg at "$(nm_timestamp)" \
            --argjson sources "$NM_SOURCES" \
            --argjson errors "$NM_ERRORS" \
            'input as $data
             | {schema: $schema, script: $script, status: $status, collected_at: $at,
                sources: $sources, data: $data, errors: $errors}' <<<"$data" 2>/dev/null); then
        # The data passed in was not valid JSON: report that instead of crashing.
        nm_add_error "INTERNAL" "script produced invalid data JSON"
        out=$(jq -cn \
            --argjson schema "$NM_SCHEMA" \
            --arg script "$NM_SCRIPT" \
            --arg at "$(nm_timestamp)" \
            --argjson sources "$NM_SOURCES" \
            --argjson errors "$NM_ERRORS" \
            '{schema: $schema, script: $script, status: "error", collected_at: $at,
              sources: $sources, data: null, errors: $errors}')
    fi
    printf '%s\n' "$out"
}

# ---- Input validation (defence in depth: the Qt side validates too) --------

# nm_is_ipv4 <text>: dotted quad, each part 0-255.
nm_is_ipv4() {
    local ip="$1" part
    [[ "$ip" =~ ^([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})$ ]] || return 1
    for part in "${BASH_REMATCH[@]:1}"; do
        (( 10#$part <= 255 )) || return 1
    done
}

# nm_is_ipv6 <text>: hex groups and colons (optionally an embedded IPv4), max 45 chars.
nm_is_ipv6() {
    [[ "$1" == *:* && ${#1} -le 45 && "$1" =~ ^[0-9A-Fa-f:.]+$ ]]
}

# nm_is_hostname <text>: RFC 1123 labels, max 253 chars. Cannot start with "-",
# so it can never be mistaken for a command-line option.
#   The last label may not be all digits (RFC 3696): otherwise "1.2.3" or
#   "256.1.1.1" would pass as names, and ping would read "1.2.3" as 1.2.0.3.
nm_is_hostname() {
    local label='[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?'
    [[ ${#1} -le 253 && "$1" =~ ^${label}(\.${label})*\.?$ ]] || return 1
    local last="${1%.}"
    last="${last##*.}"
    [[ ! "$last" =~ ^[0-9]+$ ]]
}

# nm_is_target <text>: hostname, IPv4 or IPv6.
nm_is_target() {
    nm_is_ipv4 "$1" || nm_is_ipv6 "$1" || nm_is_hostname "$1"
}

# nm_is_int_in <text> <min> <max>
nm_is_int_in() {
    [[ "$1" =~ ^[0-9]{1,6}$ ]] && (( 10#$1 >= $2 && 10#$1 <= $3 ))
}

# nm_fail <exit-code> <error-code> <message> [tool]
# Prints an error envelope and exits.
nm_fail() {
    nm_add_error "$2" "$3" "${4:-}"
    nm_emit error null
    exit "$1"
}
