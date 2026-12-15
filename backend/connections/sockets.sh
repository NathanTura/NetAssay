#!/usr/bin/env bash
# backend/connections/sockets.sh - TCP and UDP sockets inside Ubuntu (WSL).
#
# Usage: bash sockets.sh        (no arguments)
#
# Command: ss -H -tunap
#   -t TCP   -u UDP   -n numeric (no name lookups)   -a all states (listening too)
#   -p owning process   -H no header line
# ss reads the kernel's socket tables (netlink). It needs no sudo, BUT the
# process column only shows processes of the current user unless run as root:
# other users' sockets (e.g. systemd-resolved on port 53) appear without one.
# This script never uses sudo; it reports how many sockets that affects.
# TIME-WAIT sockets are different: the program has already closed them and only
# the kernel keeps them, so they have NO process. They are not counted as hidden.
#
# Listening means: TCP state LISTEN, or a UDP socket in state UNCONN (UDP has no
# connections; an unconnected UDP socket is one waiting for datagrams).

source "$(dirname "${BASH_SOURCE[0]}")/../lib/common.sh"
nm_init "connections/sockets"

[[ $# -eq 0 ]] || nm_fail "$NM_EXIT_INVALID_INPUT" "INVALID_INPUT" "sockets takes no arguments"
nm_has_tool ss || nm_fail "$NM_EXIT_MISSING_TOOL" "MISSING_TOOL" "ss (iproute2) is not installed" "ss"

nm_add_source "ss -H -tunap"
if ! raw=$(timeout 15 ss -H -tunap 2>&1); then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "COMMAND_FAILED" "ss -H -tunap failed: $raw"
fi
uid=$(id -u)

data=$(printf '%s\n' "$raw" | jq -Rcs --argjson uid "$uid" '
  # "127.0.0.53%lo:53" -> {address, zone, port}; "[::1]:323"; "*:18081"; "0.0.0.0:*"
  def endpoint:
    capture("^(?<host>.*):(?<port>[^:]*)$") as $m
    | ($m.host | ltrimstr("[") | rtrimstr("]")) as $h
    | ($h | capture("^(?<a>[^%]*)(%(?<z>.*))?$")) as $hz
    | {address: $hz.a, zone: $hz.z,
       port: (if $m.port == "*" then null else ($m.port | tonumber) end),
       family: (if $hz.a == "*" then "any" elif ($hz.a | contains(":")) then "ipv6" else "ipv4" end)};
  def processes:
    [scan("\"([^\"]*)\",pid=([0-9]+)") | {name: .[0], pid: (.[1] | tonumber)}];
  split("\n") | map(select(test("\\S")))
  | map(capture("^(?<netid>\\S+)\\s+(?<state>\\S+)\\s+(?<rq>\\d+)\\s+(?<sq>\\d+)\\s+(?<local>\\S+)\\s+(?<peer>\\S+)\\s*(?<proc>.*)$"))
  | map((.local | endpoint) as $l | (.peer | endpoint) as $p | (.proc | processes) as $ps
        | {protocol: .netid, state: .state,
           recv_q: (.rq | tonumber), send_q: (.sq | tonumber),
           family: (if $l.family == "any" then $p.family else $l.family end),
           local_address: $l.address, local_zone: $l.zone, local_port: $l.port,
           peer_address: $p.address, peer_port: $p.port,
           listening: ((.netid == "tcp" and .state == "LISTEN") or (.netid == "udp" and .state == "UNCONN")),
           processes: $ps,
           process_visible: ($ps | length > 0),
           has_owner: (.state != "TIME-WAIT")})
  | {sockets: .,
     counts: {
       total: length,
       listening_tcp: map(select(.protocol == "tcp" and .listening)) | length,
       listening_udp: map(select(.protocol == "udp" and .listening)) | length,
       established: map(select(.state == "ESTAB")) | length,
       other_states: map(select((.listening | not) and .state != "ESTAB")) | length,
       without_process: map(select((.process_visible | not) and .has_owner)) | length
     },
     running_as_root: ($uid == 0),
     listening_tcp_ports: (map(select(.protocol == "tcp" and .listening) | .local_port) | unique)}')

if [[ -z "$data" ]]; then
    nm_fail "$NM_EXIT_COMMAND_FAILED" "PARSE_FAILED" "could not parse ss output"
fi

status="ok"
hidden=$(jq -r '.counts.without_process' <<<"$data")
if [[ "$uid" != "0" && "$hidden" != "0" ]]; then
    nm_add_error "PROCESS_HIDDEN" "$hidden socket(s) belong to other users or the system; ss shows their process only to root (sudo), which this app does not use"
    status="partial"
fi
nm_emit "$status" "$data"
exit "$NM_EXIT_OK"
