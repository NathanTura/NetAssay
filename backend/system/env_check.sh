#!/usr/bin/env bash
# backend/system/env_check.sh - describe the WSL environment the app runs in.
#
# Usage: bash env_check.sh            (no arguments)
# Output: one JSON envelope (see lib/common.sh). Never needs sudo.
#
# Commands used (all read-only):
#   /etc/os-release              distribution name and version
#   uname -r / -m / -n           kernel release, machine architecture, hostname
#   id -un / -Gn                 current user and groups
#   /proc/sys/kernel/osrelease   contains "microsoft" when running under WSL
#   wslinfo --networking-mode    WSL networking mode (nat / mirrored / ...)
#   /proc/1/comm                 init process name (systemd or init)
#   command -v <tool>            whether each tool the app needs is installed
#   getcap <file>                Linux capabilities on ping and dumpcap
#   /proc/sys/net/ipv4/ping_group_range   groups allowed unprivileged ICMP sockets
#   tshark --version             TShark version (first line)

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "system/env_check"

if [[ $# -ne 0 ]]; then
    nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "env_check takes no arguments"
fi

status="ok"

# ---- Distribution ---------------------------------------------------------
distro='null'
if [[ -r /etc/os-release ]]; then
    nm_add_source "cat /etc/os-release"
    # Read in a subshell so the file's variables do not leak into this script.
    distro=$(
        ID="" VERSION_ID="" PRETTY_NAME="" VERSION_CODENAME=""
        # shellcheck disable=SC1091
        . /etc/os-release
        jq -cn --arg id "$ID" --arg version "$VERSION_ID" --arg pretty "$PRETTY_NAME" \
               --arg codename "${VERSION_CODENAME:-}" \
               '{id: $id, version_id: $version, pretty_name: $pretty, codename: $codename}'
    )
else
    nm_add_error "NOT_FOUND" "/etc/os-release is missing; distribution unknown"
    status="partial"
fi

# ---- Kernel, host, user -----------------------------------------------------
nm_add_source "uname -r -m -n"
nm_add_source "id -un; id -Gn"
kernel=$(uname -r)
machine=$(uname -m)
hostname=$(uname -n)
user=$(id -un)
groups_json=$(id -Gn | tr ' ' '\n' | jq -R . | jq -cs .)

# ---- WSL --------------------------------------------------------------------
is_wsl=false
if grep -qi microsoft /proc/sys/kernel/osrelease 2>/dev/null; then
    is_wsl=true
fi
nm_add_source "cat /proc/sys/kernel/osrelease"

networking_mode=""
if nm_has_tool wslinfo; then
    nm_add_source "wslinfo --networking-mode"
    networking_mode=$(timeout 5 wslinfo --networking-mode 2>/dev/null | tr -d '\r\n')
fi
if [[ -z "$networking_mode" ]]; then
    networking_mode="unknown"
fi

init_name=$(tr -d '\n' </proc/1/comm 2>/dev/null || echo unknown)
nm_add_source "cat /proc/1/comm"

# ---- Tools ------------------------------------------------------------------
# name:phase:required   (required=1 means a missing tool makes the result partial)
tool_specs=(
    "jq:4:1" "timeout:4:1"
    "ip:5:1"
    "ping:6:1" "traceroute:6:1" "tracepath:6:0" "dig:6:1" "getent:6:1"
    "ss:8:1" "lsof:8:0"
    "curl:9:1" "iperf3:9:0"
    "tshark:10:1" "dumpcap:10:1" "capinfos:10:1"
    "uname:12:1" "lscpu:12:1" "free:12:1" "df:12:1" "uptime:12:1" "diff:12:1" "cmp:12:1"
)
nm_add_source "command -v <tool> (for each tool)"
tool_rows=""   # tab-separated: name, path, phase, required  (one jq call at the end)
for spec in "${tool_specs[@]}"; do
    IFS=: read -r name phase required <<<"$spec"
    path=$(command -v "$name" 2>/dev/null || true)
    tool_rows+="${name}"$'\t'"${path}"$'\t'"${phase}"$'\t'"${required}"$'\n'
    if [[ -z "$path" && "$required" == "1" ]]; then
        nm_add_error "MISSING_TOOL" "$name is not installed (needed from Phase $phase)" "$name"
        status="partial"
    fi
done
tools=$(printf '%s' "$tool_rows" | jq -Rcs '
    split("\n") | map(select(length > 0) | split("\t")
    | {name: .[0], path: (if .[1] == "" then null else .[1] end), present: (.[1] != ""),
       needed_from_phase: (.[2] | tonumber), required: (.[3] == "1")})')

# ---- ping permission --------------------------------------------------------
ping_caps=""
if ping_path=$(command -v ping 2>/dev/null) && nm_has_tool getcap; then
    nm_add_source "getcap $ping_path"
    ping_caps=$(getcap "$ping_path" 2>/dev/null | sed 's/^[^ ]* //')
fi
ping_group_range=$(tr '\t' ' ' </proc/sys/net/ipv4/ping_group_range 2>/dev/null || echo "")
nm_add_source "cat /proc/sys/net/ipv4/ping_group_range"
ping_json=$(jq -cn --arg caps "$ping_caps" --arg range "$ping_group_range" \
    '{capabilities: (if $caps == "" then null else $caps end),
      ping_group_range: (if $range == "" then null else $range end),
      unprivileged: (($caps | test("cap_net_raw")) or ($range != "" and $range != "1 0"))}')

# ---- TShark / capture permission -------------------------------------------
tshark_version=""
if nm_has_tool tshark; then
    nm_add_source "tshark --version"
    tshark_version=$(timeout 10 tshark --version 2>/dev/null | head -n 1)
fi

dumpcap_path=$(command -v dumpcap 2>/dev/null || true)
dumpcap_caps=""
dumpcap_exec=false
can_capture=false
capture_reason=""
if [[ -z "$(command -v tshark 2>/dev/null || true)" ]]; then
    capture_reason="tshark is not installed"
elif [[ -z "$dumpcap_path" ]]; then
    capture_reason="dumpcap is not installed"
else
    if nm_has_tool getcap; then
        nm_add_source "getcap $dumpcap_path"
        dumpcap_caps=$(getcap "$dumpcap_path" 2>/dev/null | sed 's/^[^ ]* //')
    fi
    if [[ -x "$dumpcap_path" ]]; then
        dumpcap_exec=true
    fi
    if [[ "$dumpcap_exec" != "true" ]]; then
        capture_reason="dumpcap is not executable by $user (join the wireshark group, then restart WSL)"
    elif [[ "$dumpcap_caps" != *cap_net_raw* || "$dumpcap_caps" != *cap_net_admin* ]]; then
        capture_reason="dumpcap lacks cap_net_raw/cap_net_admin (run: sudo dpkg-reconfigure wireshark-common)"
    else
        can_capture=true
        capture_reason="dumpcap is executable and has capture capabilities"
    fi
fi
tshark_json=$(jq -cn --arg v "$tshark_version" --arg d "$dumpcap_path" --arg caps "$dumpcap_caps" \
                     --argjson exec "$dumpcap_exec" --argjson can "$can_capture" --arg why "$capture_reason" \
    '{present: ($v != ""), version: (if $v == "" then null else $v end),
      dumpcap: (if $d == "" then null else $d end),
      dumpcap_capabilities: (if $caps == "" then null else $caps end),
      dumpcap_executable: $exec, can_capture: $can, capture_reason: $why}')

# ---- Assemble -----------------------------------------------------------------
data=$(jq -cn \
    --argjson distro "$distro" --arg kernel "$kernel" --arg machine "$machine" \
    --arg hostname "$hostname" --arg user "$user" --argjson groups "$groups_json" \
    --argjson is_wsl "$is_wsl" --arg mode "$networking_mode" --arg init "$init_name" \
    --argjson tools "$tools" --argjson ping "$ping_json" --argjson tshark "$tshark_json" \
    '{distro: $distro, kernel: $kernel, machine: $machine, hostname: $hostname,
      user: $user, groups: $groups,
      wsl: {is_wsl: $is_wsl, networking_mode: $mode, init: $init},
      tools: $tools, ping: $ping, tshark: $tshark}')

nm_emit "$status" "$data"
exit "$NM_EXIT_OK"
