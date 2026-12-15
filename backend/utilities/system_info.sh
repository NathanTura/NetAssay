#!/usr/bin/env bash
# backend/utilities/system_info.sh - the Ubuntu system this app runs its tools in.
#
# Usage: bash system_info.sh       (no arguments, no sudo)
#
# Commands:
#   /etc/os-release   distribution name and version
#   uname -srm        kernel name, release and processor architecture
#   hostname          name of this system
#   lscpu -J          processor details as JSON
#   free -b           memory in bytes (what WSL may use, not the PC's full memory)
#   df -B1            disk space in bytes, for Ubuntu's disk and drive C:
#   uptime -s         when the system started; /proc/uptime has the seconds

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "utilities/system_info"
[[ $# -eq 0 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "system_info takes no arguments"

status="ok"
missing() { nm_add_error "COMMAND_FAILED" "$1 gave no usable result"; status="partial"; }

nm_add_source "cat /etc/os-release"
os=$(. /etc/os-release 2>/dev/null; printf '%s' "${PRETTY_NAME:-}")
[[ -n "$os" ]] || missing "/etc/os-release"

nm_add_source "uname -srm"
kernel=$(uname -srm) || missing "uname"
nm_add_source "hostname"
host=$(hostname 2>/dev/null) || missing "hostname"

nm_add_source "lscpu -J"
cpu=$(LC_ALL=C lscpu -J 2>/dev/null | jq -c '
    [.. | objects | select(has("field")) | {key: (.field | rtrimstr(":")), value: .data}] | from_entries
    | {model: .["Model name"], logical: (.["CPU(s)"] | tonumber?),
       cores: (((.["Core(s) per socket"] | tonumber?) * (.["Socket(s)"] | tonumber?)) // null),
       architecture: .Architecture, virtualization: .["Hypervisor vendor"]}')
[[ -n "$cpu" ]] || { cpu=null; missing "lscpu"; }

nm_add_source "free -b"
memory=$(LC_ALL=C free -b 2>/dev/null | jq -Rcn '
    [inputs | [splits(" +")]] | (map(select(.[0] == "Mem:"))[0]) as $m | (map(select(.[0] == "Swap:"))[0]) as $s
    | {total: ($m[1] | tonumber), used: ($m[2] | tonumber), available: ($m[6] | tonumber),
       swap_total: ($s[1] | tonumber), swap_used: ($s[2] | tonumber)}' 2>/dev/null)
[[ -n "$memory" ]] || { memory=null; missing "free"; }

paths=(/)
mountpoint -q /mnt/c 2>/dev/null && paths+=(/mnt/c)
nm_add_source "df -B1 --output=target,size,used,avail ${paths[*]}"
disks=$(LC_ALL=C df -B1 --output=target,size,used,avail "${paths[@]}" 2>/dev/null | tail -n +2 | jq -Rcn '
    [inputs | [splits(" +")] | {path: .[0], total: (.[1] | tonumber), used: (.[2] | tonumber), available: (.[3] | tonumber)}]' 2>/dev/null)
[[ -n "$disks" && "$disks" != "[]" ]] || { disks='[]'; missing "df"; }

nm_add_source "uptime -s"
nm_add_source "cat /proc/uptime"
since=$(uptime -s 2>/dev/null) || missing "uptime"
seconds=$(cut -d. -f1 /proc/uptime 2>/dev/null)

data=$(jq -cn --arg os "$os" --arg k "$kernel" --arg h "$host" --argjson cpu "$cpu" --argjson mem "$memory" \
    --argjson disks "$disks" --arg since "$since" --argjson up "${seconds:-null}" '
    def text: if . == "" then null else . end;
    {os: ($os | text), kernel: ($k | text), hostname: ($h | text), cpu: $cpu, memory: $mem, disks: $disks,
     up_since: ($since | text), uptime_s: $up}')
nm_emit "$status" "$data"
