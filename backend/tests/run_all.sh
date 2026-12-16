#!/usr/bin/env bash
# backend/tests/run_all.sh - tests for the Bash backend. Run inside Ubuntu:
#   bash /mnt/c/Users/user/Desktop/NetmanQT/backend/tests/run_all.sh
# Prints one "ok N - ..." or "not ok N - ..." line per check, exits 1 if any failed.

set -o nounset
set -o pipefail

BACKEND="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JQ=$(command -v jq) || { echo "jq is required to run the tests"; exit 1; }
n=0
failed=0

check() { # check <description> <command...>
    local desc="$1"; shift
    n=$((n + 1))
    if "$@" >/dev/null 2>&1; then
        echo "ok $n - $desc"
    else
        echo "not ok $n - $desc"
        failed=$((failed + 1))
    fi
}

lib() { # run a snippet with the library loaded
    bash -c "source '$BACKEND/lib/common.sh'; $1"
}

# ---------------------------------------------------------------- common.sh
out=$(lib 'nm_init t/one; nm_add_source "echo hi"; nm_emit ok "{\"a\":1}"')
check "envelope is valid JSON with all fields" \
    "$JQ" -e '.schema == 1 and .script == "t/one" and .status == "ok" and (.collected_at | test("Z$"))
              and .sources == ["echo hi"] and .data == {a: 1} and .errors == []' <<<"$out"

# Hostile text arrives as DATA (an environment variable), exactly like a
# hostname typed by a user would. It must come back byte-for-byte.
export HOSTILE='say "hi" \ and $(whoami) `id` ; rm -rf /
 newline'
out=$(lib 'nm_init t; nm_add_error X "$HOSTILE" tool; nm_emit partial null')
check "hostile error text is escaped, not executed" \
    "$JQ" -e --arg h "$HOSTILE" '.errors[0].message == $h and .errors[0].tool == "tool"' <<<"$out"
unset HOSTILE

out=$(lib 'nm_init t; nm_emit ok "not json"')
check "invalid data becomes an error envelope" \
    "$JQ" -e '.status == "error" and .data == null and .errors[0].code == "INTERNAL"' <<<"$out"

out=$(lib 'nm_init t; nm_emit maybe "{}"')
check "unknown status becomes error" "$JQ" -e '.status == "error"' <<<"$out"

lib 'nm_init t; nm_fail 4 PERMISSION_DENIED "no"' >/dev/null; rc=$?
check "nm_fail exits with the given code" test "$rc" -eq 4

bash "$BACKEND/lib/common.sh" >/dev/null 2>&1; rc=$?
check "library refuses to run directly (exit 2)" test "$rc" -eq 2

out=$(env PATH=/nonexistent /usr/bin/bash -c "source '$BACKEND/lib/common.sh'; nm_init t"); rc=$?
check "missing jq: fixed error envelope" \
    "$JQ" -e '.status == "error" and .errors[0].tool == "jq"' <<<"$out"
check "missing jq: exit code 3" test "$rc" -eq 3

out=$(lib 'nm_init t; nm_require_tool definitely-not-a-tool || true; nm_emit partial null')
check "nm_require_tool records MISSING_TOOL" \
    "$JQ" -e '.errors[0].code == "MISSING_TOOL" and .errors[0].tool == "definitely-not-a-tool"' <<<"$out"

# ------------------------------------------------------------- env_check.sh
out=$(bash "$BACKEND/system/env_check.sh"); rc=$?
check "env_check exits 0" test "$rc" -eq 0
check "env_check envelope shape" \
    "$JQ" -e '.schema == 1 and .script == "system/env_check" and (.status == "ok" or .status == "partial")' <<<"$out"
check "env_check reports distro, kernel and WSL facts" \
    "$JQ" -e '(.data.distro.id | length > 0) and (.data.kernel | length > 0)
              and (.data.wsl.is_wsl | type == "boolean") and (.data.wsl.networking_mode | length > 0)' <<<"$out"
check "env_check lists 22 tools with paths only when present" \
    "$JQ" -e '(.data.tools | length == 22) and all(.data.tools[]; (.present == (.path != null)))' <<<"$out"
check "every missing required tool has a MISSING_TOOL error" \
    "$JQ" -e '[.data.tools[] | select(.required and (.present | not)) | .name] as $m
              | [.errors[] | select(.code == "MISSING_TOOL") | .tool] as $e
              | ($m - $e) == [] and ($e - $m) == []' <<<"$out"
check "status is partial exactly when errors exist" \
    "$JQ" -e '(.status == "partial") == ((.errors | length) > 0)' <<<"$out"
check "TShark capture verdict always has a reason" \
    "$JQ" -e '(.data.tshark.can_capture | type == "boolean") and (.data.tshark.capture_reason | length > 0)' <<<"$out"

out=$(bash "$BACKEND/system/env_check.sh" unexpected); rc=$?
check "env_check rejects arguments (exit 2)" test "$rc" -eq 2
check "rejected call explains why" "$JQ" -e '.status == "error" and .errors[0].code == "INVALID_INPUT"' <<<"$out"

# Simulate a missing tool: a PATH containing every tool except curl.
fake=$(mktemp -d)
for t in bash jq timeout ip ping traceroute dig getent ss lsof uname lscpu free df uptime diff cmp \
         id tr grep sed head date cat dirname mktemp wslinfo getcap env; do
    p=$(command -v "$t" 2>/dev/null) && ln -s "$p" "$fake/$t"
done
out=$(env PATH="$fake" "$fake/bash" "$BACKEND/system/env_check.sh")
rm -rf "$fake"
check "a hidden tool (curl) is reported missing, not invented" \
    "$JQ" -e '(.data.tools[] | select(.name == "curl") | .present == false)
              and any(.errors[]; .tool == "curl")' <<<"$out"

# ------------------------------------------------------------- lib/ipv4.jq
# Known answers (worked out by hand from the definition, not by the code under test).
ipv4() { "$JQ" -rn -L "$BACKEND/lib" "include \"ipv4\"; $1"; }
check "netmask /24 = 255.255.255.0"        test "$(ipv4 'ipv4_netmask(24)')" = "255.255.255.0"
check "netmask /20 = 255.255.240.0"        test "$(ipv4 'ipv4_netmask(20)')" = "255.255.240.0"
check "netmask /0 = 0.0.0.0"               test "$(ipv4 'ipv4_netmask(0)')" = "0.0.0.0"
check "netmask /32 = 255.255.255.255"      test "$(ipv4 'ipv4_netmask(32)')" = "255.255.255.255"
check "network of 172.18.151.254/20"       test "$(ipv4 'ipv4_network("172.18.151.254"; 20)')" = "172.18.144.0"
check "broadcast of 172.18.151.254/20"     test "$(ipv4 'ipv4_broadcast("172.18.151.254"; 20)')" = "172.18.159.255"
check "network of 192.168.1.130/25"        test "$(ipv4 'ipv4_network("192.168.1.130"; 25)')" = "192.168.1.128"
check "broadcast of 10.1.2.3/8"            test "$(ipv4 'ipv4_broadcast("10.1.2.3"; 8)')" = "10.255.255.255"
check "255.255.255.255 survives int round trip" \
    test "$(ipv4 '"255.255.255.255" | ipv4_to_int | int_to_ipv4')" = "255.255.255.255"
check "usable hosts /24=254 /31=2 /32=1" \
    test "$(ipv4 '[ipv4_hosts(24), ipv4_hosts(31), ipv4_hosts(32)] | map(tostring) | join(",")')" = "254,2,1"

# ------------------------------------------------------------- network/interfaces.sh
out=$(bash "$BACKEND/network/interfaces.sh"); rc=$?
check "interfaces exits 0" test "$rc" -eq 0
check "interfaces envelope shape" \
    "$JQ" -e '.script == "network/interfaces" and (.status == "ok" or .status == "partial")
              and (.data.sampled_at_epoch | type == "number")' <<<"$out"
check "loopback is reported with 127.0.0.1/8 and mask 255.0.0.0" \
    "$JQ" -e 'any(.data.interfaces[]; .name == "lo" and any(.ipv4[]; .cidr == "127.0.0.1/8" and .netmask == "255.0.0.0"))' <<<"$out"
check "every IPv4 network/broadcast agrees with ip's own broadcast field" \
    "$JQ" -e --argjson raw "$(ip -j addr)" '
        [$raw[].addr_info[] | select(.family == "inet" and .broadcast != null and .prefixlen < 31)
         | {k: "\(.local)/\(.prefixlen)", b: .broadcast}] as $kernel
        | [.data.interfaces[].ipv4[] | {k: .cidr, b: .broadcast}] as $ours
        | all($kernel[]; . as $x | any($ours[]; .k == $x.k and .b == $x.b))' <<<"$out"
check "counters are numbers taken from ip -s link" \
    "$JQ" -e 'all(.data.interfaces[]; .stats == null or ((.stats.rx_bytes | type) == "number" and (.stats.tx_bytes | type) == "number"))' <<<"$out"
check "routes and DNS are present as lists" \
    "$JQ" -e '(.data.routes | type == "array") and (.data.dns.nameservers | type == "array")' <<<"$out"
check "default gateway matches ip route" \
    "$JQ" -e --arg gw "$(ip -j route | "$JQ" -r '[.[] | select(.dst == "default")][0].gateway // ""')" \
        '(.data.default_gateway.ipv4.gateway // "") == $gw' <<<"$out"
out=$(bash "$BACKEND/network/interfaces.sh" extra); rc=$?
check "interfaces rejects arguments (exit 2)" test "$rc" -eq 2

# ------------------------------------------------------------- input validation (common.sh)
# The library path goes in as $1, not $0: common.sh refuses to run when it is $0.
valid()   { bash -c 'source "$1"; nm_is_target "$2"' _ "$BACKEND/lib/common.sh" "$1"; }
invalid() { ! valid "$1"; }
for good in example.com localhost a-b.c.d 1.1.1.1 255.255.255.255 ::1 fe80::1 2606:4700::6810:84e5 xn--bcher-kva.example; do
    check "accepts target '$good'" valid "$good"
done
for bad in "" "-c" "--help" "a b" 'x;id' '$(whoami)' '`id`' "256.1.1.1" "1.2.3" "-1.1.1.1" "host_name" "a..b" ".a" "$(printf 'x%.0s' {1..254})"; do
    check "rejects target '${bad:0:20}'" invalid "$bad"
done

# ------------------------------------------------------------- diagnostics (no internet needed)
D="$BACKEND/diagnostics"
out=$(bash "$D/ping.sh" 127.0.0.1 2); rc=$?
check "ping 127.0.0.1: exit 0, 2 of 2 replies, rtt present" \
    "$JQ" -e '.status == "ok" and .data.reachable and .data.received == 2 and .data.loss_percent == 0
              and (.data.rtt.avg_ms | type == "number") and (.data.replies | length == 2)' <<<"$out"
check "ping records the exact command" "$JQ" -e '.sources == ["ping -c 2 -W 2 -n 127.0.0.1"]' <<<"$out"

out=$(bash "$D/ping.sh" 192.0.2.1 1); rc=$?
check "no reply (TEST-NET 192.0.2.1) is a result: reachable=false, 100% loss, no rtt" \
    "$JQ" -e '.status == "ok" and (.data.reachable | not) and .data.loss_percent == 100 and .data.rtt == null' <<<"$out"

out=$(bash "$D/ping.sh" no-such-host.invalid 1); rc=$?
check "unknown host: exit 5 RESOLVE_FAILED with ping's message" \
    test "$rc" -eq 5 -a "$("$JQ" -r '.errors[0].code' <<<"$out")" = "RESOLVE_FAILED"

for args in "-c 1" "1.1.1.1 0" "1.1.1.1 21" "1.1.1.1 abc" 'x;id 1'; do
    # shellcheck disable=SC2086
    bash "$D/ping.sh" $args >/dev/null; rc=$?
    check "ping rejects '$args' (exit 2)" test "$rc" -eq 2
done

out=$(bash "$D/traceroute.sh" 127.0.0.1 3); rc=$?
check "traceroute 127.0.0.1 reaches it in one hop" \
    "$JQ" -e '.data.reached and .data.hops[0].address == "127.0.0.1" and (.data.hops[0].rtt_ms | type == "number")' <<<"$out"
bash "$D/traceroute.sh" 127.0.0.1 31 >/dev/null; rc=$?
check "traceroute rejects 31 hops (exit 2)" test "$rc" -eq 2

out=$(bash "$D/dns_lookup.sh" forward no-such-host.invalid); rc=$?
check "DNS: .invalid name is not found (NXDOMAIN), exit 0" \
    "$JQ" -e '.status == "ok" and (.data.found | not) and .data.nxdomain' <<<"$out"
check "DNS: queries A and AAAA and names the server" \
    "$JQ" -e '[.data.queries[].type] == ["A", "AAAA"] and (.data.server | type == "string")' <<<"$out"
bash "$D/dns_lookup.sh" reverse example.com >/dev/null; rc=$?
check "DNS reverse rejects a hostname (exit 2)" test "$rc" -eq 2
bash "$D/dns_lookup.sh" sideways example.com >/dev/null; rc=$?
check "DNS rejects an unknown mode (exit 2)" test "$rc" -eq 2

# ------------------------------------------------------------- monitoring/monitor.sh
M="$BACKEND/monitoring/monitor.sh"
out=$(bash "$M" 2 1 3 127.0.0.1 192.0.2.1 no-such-host.invalid); rc=$?
check "monitor exits 0 when its duration is reached" test "$rc" -eq 0
check "every monitor line is a JSON object with a type" \
    bash -c '"$0" -e -s "all(.[]; type == \"object\" and (.type | type == \"string\"))" <<<"$1"' "$JQ" "$out"
check "stream starts with 'started' and ends with 'finished'" \
    bash -c '"$0" -e -s ".[0].type == \"started\" and .[-1].type == \"finished\" and .[-1].reason == \"duration\"" <<<"$1"' "$JQ" "$out"
check "localhost is online with a round-trip time" \
    bash -c '"$0" -e -s "any(.[]; .type == \"check\" and .host == \"127.0.0.1\" and .online and (.rtt_ms | type == \"number\"))" <<<"$1"' "$JQ" "$out"
check "TEST-NET host is offline, resolved, no time invented" \
    bash -c '"$0" -e -s "all(.[] | select(.type == \"check\" and .host == \"192.0.2.1\"); (.online | not) and .resolved and .rtt_ms == null)" <<<"$1"' "$JQ" "$out"
check "unknown name is offline and unresolved with ping's message" \
    bash -c '"$0" -e -s "all(.[] | select(.type == \"check\" and .host == \"no-such-host.invalid\"); (.resolved | not) and (.error | test(\"not known|resolution\")))" <<<"$1"' "$JQ" "$out"
check "every host is checked in every round" \
    bash -c '"$0" -e -s "([.[] | select(.type == \"round\")] | length) as \$r | ([.[] | select(.type == \"check\")] | length) == \$r * 3" <<<"$1"' "$JQ" "$out"
for args in "1 1 5 127.0.0.1" "2 2 5 127.0.0.1" "2 1 5000 127.0.0.1" "2 1 5" "2 1 5 -c" '2 1 5 $(id)'; do
    # shellcheck disable=SC2086
    bash "$M" $args >/dev/null; rc=$?
    check "monitor rejects '$args' (exit 2)" test "$rc" -eq 2
done
# shellcheck disable=SC2046
bash "$M" 2 1 5 $(for i in $(seq 21); do printf '127.0.0.%s ' "$i"; done) >/dev/null; rc=$?
check "monitor rejects more than 20 hosts" test "$rc" -eq 2

# ------------------------------------------------------------- connections/sockets.sh
# A known TCP listener, a known UDP socket and a real established connection,
# all owned by this user, so their processes must be visible.
python3 - <<'PY' &
import socket, time
l = socket.socket(); l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
l.bind(("127.0.0.1", 18090)); l.listen()
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(("127.0.0.1", 18091))
c = socket.create_connection(("127.0.0.1", 18090)); a, _ = l.accept()
time.sleep(6)
PY
helper=$!
sleep 1.5
out=$(bash "$BACKEND/connections/sockets.sh"); rc=$?
kill "$helper" 2>/dev/null; wait "$helper" 2>/dev/null
check "sockets exits 0 with an envelope" \
    "$JQ" -e '.script == "connections/sockets" and (.status == "ok" or .status == "partial")' <<<"$out"
check "test TCP listener 127.0.0.1:18090 is LISTEN with its python3 process" \
    "$JQ" -e 'any(.data.sockets[]; .protocol == "tcp" and .state == "LISTEN" and .local_port == 18090
              and .local_address == "127.0.0.1" and .processes[0].name == "python3")' <<<"$out"
check "test UDP socket :18091 counts as listening (UNCONN)" \
    "$JQ" -e 'any(.data.sockets[]; .protocol == "udp" and .local_port == 18091 and .listening)' <<<"$out"
check "the established connection appears from both ends" \
    "$JQ" -e '[.data.sockets[] | select(.state == "ESTAB" and (.local_port == 18090 or .peer_port == 18090))] | length >= 2' <<<"$out"
check "counts add up" \
    "$JQ" -e '.data.counts as $c | $c.total == (.data.sockets | length)
              and $c.listening_tcp + $c.listening_udp + $c.established + $c.other_states == $c.total' <<<"$out"
check "18090 is in listening_tcp_ports" "$JQ" -e '.data.listening_tcp_ports | index(18090) != null' <<<"$out"
check "hidden processes are reported, never guessed" \
    "$JQ" -e '(.data.counts.without_process > 0) == any(.errors[]; .code == "PROCESS_HIDDEN")
              and all(.data.sockets[]; .process_visible == (.processes | length > 0))' <<<"$out"
check "TIME-WAIT sockets have no owner and are not called hidden" \
    "$JQ" -e 'all(.data.sockets[]; .has_owner == (.state != "TIME-WAIT"))
              and .data.counts.without_process == ([.data.sockets[] | select(.has_owner and (.process_visible | not))] | length)' <<<"$out"
bash "$BACKEND/connections/sockets.sh" extra >/dev/null; rc=$?
check "sockets rejects arguments (exit 2)" test "$rc" -eq 2

# ------------------------------------------------------------- speedtest/speedtest.sh
# Uses a local server (tests/fixtures/speed_server.py): no internet data.
S="$BACKEND/speedtest/speedtest.sh"
speed() { # speed <port> <mode> <max_mb> <seconds>: output in $out, exit code in $rc
    python3 "$BACKEND/tests/fixtures/speed_server.py" "$1" "$2" 2>/dev/null & local srv=$!
    sleep 0.7
    out=$(NM_SPEEDTEST_BASE="http://127.0.0.1:$1" bash "$S" "$3" "$4"); rc=$?
    kill "$srv" 2>/dev/null; wait "$srv" 2>/dev/null
}
has() { "$JQ" -e -s "$1" <<<"$out"; }
speed 18098 picky 30 4
check "a download size the server refuses is replaced by 10 MB" \
    has '.[-1].complete and .[-1].download.planned_bytes == 10000000 and .[-1].download.bytes == 10000000'
speed 18095 normal 5 2
check "speed test exits 0 and ends with a complete result" \
    has '.[0].type == "started" and .[-1].type == "finished" and .[-1].complete'
check "Mbps is bytes * 8 / seconds / 1,000,000 in both directions" \
    has 'all(.[-1] | .download, .upload; ((.bytes * 8 / .seconds / 1000000) - .mbps | fabs) < 0.001 and .mbps > 0)'
check "measured speed is plausible for the ~4 MB/s test server (12-40 Mbps)" \
    has '.[-1].download.mbps | . > 12 and . < 40'
check "the data limit holds per direction, probe included" \
    has 'all(.[-1] | .download, .upload; .bytes + .probe_bytes <= 5000000)'
check "uploaded bytes are exactly the planned bytes" has '.[-1].upload | .bytes == .planned_bytes'
check "progress lines report real, non-decreasing bytes" \
    has 'map(select(.type == "progress" and .phase == "download") | .bytes) | length > 0 and . == sort'
check "latency has 5 samples and names the site" \
    has '(.[-1].latency.samples_ms | length) == 5 and .[-1].server.site == "TST"'
speed 18096 noupload 3 2
check "refused upload: no upload figure, reason kept, download still valid" \
    has '.[-1] | (.complete | not) and .upload == null and .download.mbps > 0 and (.errors[0].message | test("429"))'
speed 18097 slowup 3 2
check "unfinished upload gives no figure" \
    has '.[-1] | .upload == null and (.errors[0].message | test("did not finish"))'
out=$(NM_SPEEDTEST_BASE="http://127.0.0.1:18098" bash "$S" 3 2); rc=$?
check "unreachable server: exit 5" test "$rc" -eq 5
out=$(tail -n 1 <<<"$out")
check "unreachable server: error envelope, no figures" \
    "$JQ" -e '.status == "error" and .errors[0].code == "SERVER_UNREACHABLE" and .data == null' <<<"$out"
for args in "1 5" "91 5" "5 1" "5 16" "5" 'a b' '5;id 5'; do
    # shellcheck disable=SC2086
    bash "$S" $args >/dev/null; rc=$?
    check "speed test rejects '$args' (exit 2)" test "$rc" -eq 2
done

# ------------------------------------------------------------- network/external_ip.sh
bash "$BACKEND/network/external_ip.sh" extra >/dev/null; rc=$?
check "external_ip takes no arguments (exit 2)" test "$rc" -eq 2
# With a stand-in for curl: no request leaves this PC.
fake=$(mktemp -d)
answer() { printf '#!/bin/sh\nprintf "%s"\n' "$1" >"$fake/curl"; chmod +x "$fake/curl"; out=$(PATH="$fake:$PATH" bash "$BACKEND/network/external_ip.sh"); rc=$?; }
answer 'h=x\\nip=203.0.113.7\\nloc=ET\\n'
check "external address and country are read" "$JQ" -e '.data == {ip: "203.0.113.7", country: "ET"}' <<<"$out"
answer 'ip=203.0.113.7\\nloc=XX\\n'
check "an unknown country is null, not a guess" "$JQ" -e '.data.country == null' <<<"$out"
answer '<html>login page</html>'
check "an answer without an address is an error" test "$rc" -eq 6
rm -rf "$fake"

# ------------------------------------------------------------- packet_analysis/*.sh
# Captures only traffic made here, on the loopback interface.
P="$BACKEND/packet_analysis"
if command -v tshark >/dev/null && [[ -x "$(command -v dumpcap)" ]]; then
    caps=$(mktemp -d -p "$BACKEND/tests")     # capture.sh writes only to Windows drives
    out=$(bash "$P/interfaces.sh")
    check "capture interfaces include lo and eth0" \
        "$JQ" -e '[.data.interfaces[].name] | index("lo") != null and index("eth0") != null' <<<"$out"
    check "the random packet generator is never offered" \
        "$JQ" -e '[.data.interfaces[].name] | index("randpkt") == null' <<<"$out"

    python3 "$BACKEND/tests/fixtures/speed_server.py" 18099 normal 2>/dev/null & srv=$!
    (sleep 1.2; ping -c 2 -i 0.3 127.0.0.1; curl -s -o /dev/null "http://127.0.0.1:18099/x?bytes=10") >/dev/null 2>&1 &
    out=$(bash "$P/capture.sh" lo 3 500 "$caps/a.pcapng" "icmp or port 18099"); rc=$?
    kill "$srv" 2>/dev/null; wait "$srv" 2>/dev/null
    last=$(tail -n 1 <<<"$out")
    check "the packet count rises during the capture" \
        "$JQ" -se 'map(select(.type == "progress") | .packets) | .[0] == 0 and .[-1] >= 8' <<<"$out"
    live=$("$JQ" -cs 'map(select(.type == "packet") | .packet)' <<<"$out")
    check "packets are shown before the capture ends" \
        "$JQ" -se 'map(.type) | index("packet") as $first | $first != null and (.[$first:] | index("progress")) != null' <<<"$out"
    check "every packet is decoded live, in order" \
        "$JQ" -e --argjson n "$("$JQ" .packets <<<"$last")" 'map(.number) == [range(1; $n + 1)]' <<<"$live"
    check "capture exits 0 and saves its packets" \
        bash -c '[[ "$1" == 0 && -s "$2" ]] && "$0" -e ".type == \"finished\" and .packets >= 8 and .reason == \"time limit\"" <<<"$3"' \
        "$JQ" "$rc" "$caps/a.pcapng" "$last"
    out=$(bash "$P/read.sh" "$caps/a.pcapng" 500)
    check "read lists every captured packet" \
        "$JQ" -e --argjson n "$("$JQ" .packets <<<"$last")" '(.data.packets | length) == $n and .data.file.packets == $n and (.data.truncated | not)' <<<"$out"
    check "the live list agrees with the saved file" \
        "$JQ" -e --argjson live "$live" '[.data.packets[] | [.number, .source, .destination, .protocol, .length]]
            == [$live[] | [.number, .source, .destination, .protocol, .length]]' <<<"$out"
    check "ping packets are ICMP between 127.0.0.1 and itself" \
        "$JQ" -e '[.data.packets[] | select(.protocol == "ICMP" and .source == "127.0.0.1")] | length == 4' <<<"$out"
    check "TCP flags are readable" "$JQ" -e 'any(.data.packets[]; .tcp_flags == "SYN, ACK")' <<<"$out"
    check "the HTTP request is decoded" \
        "$JQ" -e 'any(.data.packets[]; .http_method == "GET" and .destination_port == 18099)' <<<"$out"
    out=$(bash "$P/read.sh" "$caps/a.pcapng" 500 icmp)
    check "a display filter narrows the list, not the file" \
        "$JQ" -e '(.data.packets | length) == 4 and .data.file.packets > 4' <<<"$out"
    out=$(bash "$P/read.sh" "$caps/a.pcapng" 2)
    check "a cut list says so" "$JQ" -e '(.data.packets | length) == 2 and .data.truncated' <<<"$out"
    out=$(bash "$P/read.sh" "$caps/a.pcapng" 10 'tcp.port =='); rc=$?
    check "a wrong display filter: exit 2 with tshark's message" \
        "$JQ" -e --argjson rc "$rc" '$rc == 2 and .errors[0].code == "INVALID_FILTER" and (.errors[0].message | length) > 5' <<<"$out"
    out=$(bash "$P/read.sh" "$caps/a.pcapng" 10 '$(touch '"$caps"'/pwned)'); rc=$?
    check "a hostile display filter is refused, not executed" test "$rc" -eq 2 -a ! -e "$caps/pwned"
    out=$(bash "$P/details.sh" "$caps/a.pcapng" 1)
    check "details hold the protocol tree and the raw bytes" \
        "$JQ" -e '(.data.pdml | contains("proto name=\"ip\"")) and (.data.hex | startswith("0000 "))' <<<"$out"
    bash "$P/details.sh" "$caps/a.pcapng" 99999 >/dev/null; rc=$?
    check "details of a missing packet fail" test "$rc" -eq 6

    many=(); for i in $(seq 1 60); do many+=("$caps/a.pcapng"); done
    mergecap -a -w "$caps/many.pcapng" "${many[@]}"
    out=$(bash "$P/read.sh" "$caps/many.pcapng" 5000); total=$(jq .data.file.packets <<<"$out")
    check "a list of many packets is complete (over 128 KB of JSON)" \
        test "$total" -ge 480 -a "$("$JQ" '.data.packets | length' <<<"$out")" = "$total" -a "${#out}" -gt 131072
    out=$(bash "$P/read.sh" "$caps/many.pcapng" 400)
    check "a long list cut on purpose is not reported as an error" \
        "$JQ" -e '.status == "ok" and .data.truncated and (.data.packets | length) == 400' <<<"$out"

    (sleep 1.2; ping -c 2 -i 0.2 127.0.0.1 >/dev/null; sleep 0.8; touch "$caps/b.pcapng.stop") &
    out=$(bash "$P/capture.sh" lo 60 500 "$caps/b.pcapng" icmp | tail -n 1)
    check "stopping early keeps what was captured" "$JQ" -e '.reason == "stopped" and .packets == 4 and .duration_s < 30' <<<"$out"
    check "no decoder is left running" bash -c '! pgrep -f "tail -c [+]1 -s 0.2 --pid"'
    (sleep 0.6; bash "$P/test_traffic.sh" lo >"$caps/traffic.json") &
    out=$(bash "$P/capture.sh" lo 8 500 "$caps/t.pcapng" icmp | "$JQ" -cs '[.[] | select(.type == "packet")] | length'); wait
    check "test traffic is really sent and captured" test "$out" -ge 12
    check "test traffic reports what was sent" "$JQ" -e '.status == "ok" and .data.sent >= 2 and .data.answered >= 2' <"$caps/traffic.json"
    bash "$P/test_traffic.sh" 'lo;id' >/dev/null; rc=$?
    check "test traffic refuses a wrong interface name" test "$rc" -eq 2
    check "the stop file is removed" test ! -e "$caps/b.pcapng.stop"

    code() { tail -n 1 <<<"$out" | "$JQ" -r '.errors[0].code'; }
    out=$(bash "$P/capture.sh" nope0 2 10 "$caps/c.pcapng")
    check "unknown interface: INTERFACE_ERROR" test "$(code)" = "INTERFACE_ERROR"
    out=$(bash "$P/capture.sh" lo 2 10 "$caps/d.pcapng" "not a filter (")
    check "wrong capture filter: INVALID_FILTER" test "$(code)" = "INVALID_FILTER"
    out=$(bash "$P/capture.sh" lo 2 10 "$caps/a.pcapng")
    check "an existing capture is never overwritten" test "$(code)" = "INVALID_INPUT"
    out=$(bash "$P/capture.sh" lo 2 10 /etc/x.pcapng)
    check "captures go to a Windows drive only" test "$(code)" = "INVALID_INPUT"
    echo "just text" >"$caps/x.txt"
    out=$(bash "$P/read.sh" "$caps/x.txt" 10)
    check "a text file is not accepted as a capture" test "$(code)" = "FILE_ERROR"
    rm -rf "$caps"
else
    echo "# packet checks skipped: tshark is missing or dumpcap may not be run"
fi

# ------------------------------------------------------------- utilities/*.sh
U="$BACKEND/utilities"
out=$(bash "$U/system_info.sh")
check "system info: kernel and hostname match the system" \
    "$JQ" -e --arg k "$(uname -srm)" --arg h "$(hostname)" '.status == "ok" and .data.kernel == $k and .data.hostname == $h' <<<"$out"
check "system info: processors match nproc" "$JQ" -e --argjson n "$(nproc --all)" '.data.cpu.logical == $n' <<<"$out"
check "system info: memory matches /proc/meminfo" \
    "$JQ" -e --argjson kb "$(awk '/^MemTotal/ {print $2}' /proc/meminfo)" '.data.memory.total == $kb * 1024' <<<"$out"
check "system info: the system disk has a size" "$JQ" -e '.data.disks[0] | .path == "/" and .total > 0 and .used > 0' <<<"$out"

f=$(mktemp -d)
printf 'one\ntwo\nthree\nfour\n' >"$f/a"; printf 'one\nTWO\nthree\nfour\nfive\n' >"$f/b"
out=$(bash "$U/compare.sh" "$f/a" "$f/b")
check "compare: changed and added lines are marked" \
    "$JQ" -e '.data.lines == ["=one", "-two", "+TWO", "=three", "=four", "+five"] and .data.first_difference_byte == 5' <<<"$out"
check "compare: equal files" "$JQ" -e '.data.identical and .data.first_difference_byte == null' <<<"$(bash "$U/compare.sh" "$f/a" "$f/a")"
sed 's/$/\r/' "$f/a" >"$f/crlf"
check "compare: only the line endings differ" \
    "$JQ" -e '.data.only_line_endings and (.data.identical | not)' <<<"$(bash "$U/compare.sh" "$f/a" "$f/crlf")"
printf 'one\ntwo\n' >"$f/short"
check "compare: a file that is the start of the other" \
    "$JQ" -e '.data.first_difference_byte == 9' <<<"$(bash "$U/compare.sh" "$f/short" "$f/a")"
printf 'ab\0cd' >"$f/bin"
check "compare: binary files are not shown as lines" \
    "$JQ" -e '.data.kind == "binary" and .data.lines == []' <<<"$(bash "$U/compare.sh" "$f/a" "$f/bin")"
: >"$f/empty"
check "compare: an empty file" "$JQ" -e '.data.kind == "text" and (.data.lines | length) == 4' <<<"$(bash "$U/compare.sh" "$f/empty" "$f/a")"
seq 1 60000 >"$f/long"; (seq 1 59999; echo end) >"$f/long2"
check "compare: long files" "$JQ" -e '(.data.lines | length) == 60001' <<<"$(bash "$U/compare.sh" "$f/long" "$f/long2")"
cp "$f/a" "$f/-r \$(touch pwned)"
check "compare: unusual file names are only names" \
    "$JQ" -e '.data.identical' <<<"$(bash "$U/compare.sh" "$f/a" "$f/-r \$(touch pwned)")"
bash "$U/compare.sh" "$f/a" "$f/nothere" >/dev/null; rc=$?
check "compare: a missing file fails" test "$rc" -eq 6
bash "$U/compare.sh" "$f/a" relative >/dev/null; rc=$?
check "compare: relative paths are refused" test "$rc" -eq 2
rm -rf "$f"

# ------------------------------------------------------------- diagnostics/port_check.sh
python3 "$BACKEND/tests/fixtures/speed_server.py" 18103 normal 2>/dev/null & srv=$!; sleep 0.7
out=$(bash "$BACKEND/diagnostics/port_check.sh" 127.0.0.1 18103)
check "port check: an open port, with its time" "$JQ" -e '.data.result == "open" and .data.connect_ms > 0' <<<"$out"
kill "$srv" 2>/dev/null; wait "$srv" 2>/dev/null
out=$(bash "$BACKEND/diagnostics/port_check.sh" 127.0.0.1 18103); rc=$?
check "port check: a closed port is an answer, without a time" \
    "$JQ" -e --argjson rc "$rc" '$rc == 0 and .data.result == "closed" and .data.connect_ms == null' <<<"$out"
out=$(bash "$BACKEND/diagnostics/port_check.sh" no-such-host.invalid 80); rc=$?
check "port check: an unknown name fails with the reason" "$JQ" -e --argjson rc "$rc" '$rc == 5 and .errors[0].code == "RESOLVE_FAILED"' <<<"$out"
for bad in "127.0.0.1 0" "127.0.0.1 65536" "127.0.0.1 22-80" "-x 80" "a;b 80" "127.0.0.1"; do
    # shellcheck disable=SC2086
    bash "$BACKEND/diagnostics/port_check.sh" $bad >/dev/null; rc=$?
    check "port check refuses '$bad'" test "$rc" -eq 2
done

# ------------------------------------------------------------- diagnostics/web_check.sh
# With a stand-in for curl, so no website is asked.
W="$BACKEND/diagnostics/web_check.sh"
fake=$(mktemp -d)
cat >"$fake/curl" <<'END'
#!/bin/bash
while [[ $# -gt 1 ]]; do [[ "$1" == "-o" ]] && page="$2"; shift; done
case "$MODE $1" in
    "page "*) printf '<html><head>\n<TITLE lang="en">\n Hello &amp; welcome\n</TITLE>' >"$page"; printf '200\x1f0.250\x1f%s\x1f192.0.2.5' "$1" ;;
    "http-only http:"*) : >"$page"; printf '404\x1f0.100\x1f%s\x1f192.0.2.5' "$1" ;;
    *) echo "curl: (7) Failed to connect" >&2; printf '000\x1f0.0\x1f%s\x1f' "$1"; exit 7 ;;
esac
END
chmod +x "$fake/curl"
web() { MODE="$1" PATH="$fake:$PATH" bash "$W" "$2"; }
check "web check: status, title and time" \
    "$JQ" -e '.data | .result == "page" and .status == 200 and .title == "Hello &amp; welcome" and .time_ms == 250 and .url == "https://example.com/"' <<<"$(web page example.com)"
check "web check: falls back to http" "$JQ" -e '.data | .status == 404 and .url == "http://example.com/" and .title == null' <<<"$(web http-only example.com)"
check "web check: nothing there is an answer with a reason" \
    "$JQ" -e '.status == "ok" and .data.result == "none" and .data.reason == "Failed to connect"' <<<"$(web down example.com)"
check "web check: an IPv6 address is put in brackets" "$JQ" -e '.data.url == "https://[2001:db8::1]/"' <<<"$(web page 2001:db8::1)"
for bad in '' 'a;b' '-x' 'example.com/../' 'file:///etc/passwd'; do
    web page "$bad" >/dev/null; rc=$?
    check "web check refuses '$bad'" test "$rc" -eq 2
done
rm -rf "$fake"

# ------------------------------------------------------------- DNS: nothing recorded may be lost
out=$(bash "$BACKEND/diagnostics/dns_lookup.sh" forward localhost)
check "DNS lookup names every command it ran" \
    "$JQ" -e '(.sources | map(select(startswith("dig "))) | length) == 2 and (.sources | any(startswith("getent ")))' <<<"$out"
fakedig=$(mktemp -d)
printf '#!/bin/bash\necho ";; connection timed out; no servers could be reached"\nexit 9\n' >"$fakedig/dig"; chmod +x "$fakedig/dig"
out=$(PATH="$fakedig:$PATH" bash "$BACKEND/diagnostics/dns_lookup.sh" forward localhost)
check "DNS lookup reports an unreachable server" \
    "$JQ" -e '.status == "partial" and any(.errors[]; .code == "DNS_UNREACHABLE")' <<<"$out"
rm -rf "$fakedig"

# ------------------------------------------------------------- every script without its tool
# A folder with links to all programs; one is taken away at a time.
tools=$(mktemp -d)
for d in /usr/sbin /usr/bin; do ln -sf "$d"/* "$tools/" 2>/dev/null; done
without() { # <tool[,tool]> <script> [args]
    local names="$1" t; shift
    for t in ${names//,/ }; do mv "$tools/$t" "$tools/.$t" 2>/dev/null; done
    out=$(env PATH="$tools" "$tools/bash" "$BACKEND/$1" "${@:2}" 2>/dev/null); rc=$?
    for t in ${names//,/ }; do mv "$tools/.$t" "$tools/$t" 2>/dev/null; done
}
pcap="$BACKEND/../tests/fixtures/loopback_recorded.pcapng"
while IFS='|' read -r names script args; do
    # shellcheck disable=SC2086  # the arguments are separate words on purpose
    without "$names" "$script" $args
    check "$script without ${names%%,*}: exit 3 and MISSING_TOOL" \
        "$JQ" -e --argjson rc "$rc" --arg t "${names%%,*}" \
        '$rc == 3 and .status == "error" and .errors[0].code == "MISSING_TOOL" and (.errors[0].message | contains($t))' <<<"$out"
done <<END
ip|network/interfaces.sh|
ping|diagnostics/ping.sh|127.0.0.1 1
traceroute,tracepath|diagnostics/traceroute.sh|127.0.0.1 2
ping|monitoring/monitor.sh|2 1 4 127.0.0.1
ss|connections/sockets.sh|
curl|speedtest/speedtest.sh|2 2
curl|network/external_ip.sh|
curl|diagnostics/web_check.sh|example.com
tshark|packet_analysis/interfaces.sh|
dumpcap|packet_analysis/interfaces.sh|
dumpcap|packet_analysis/capture.sh|lo 1 1 $BACKEND/tests/never.pcapng
tshark|packet_analysis/read.sh|$(realpath "$pcap") 5
capinfos|packet_analysis/read.sh|$(realpath "$pcap") 5
tshark|packet_analysis/details.sh|$(realpath "$pcap") 1
cmp|utilities/compare.sh|/etc/hosts /etc/hosts
diff|utilities/compare.sh|/etc/hosts /etc/hosts
jq|utilities/system_info.sh|
END
without lscpu utilities/system_info.sh
check "system info without lscpu: partial, and no processor is invented" \
    "$JQ" -e '.status == "partial" and (.data.cpu == null or .data.cpu.model == null) and .data.kernel != null' <<<"$out"
without dig diagnostics/dns_lookup.sh forward localhost
check "DNS lookup without dig says so" "$JQ" -e 'any(.errors[]; .tool == "dig")' <<<"$out"
rm -rf "$tools"

# ------------------------------------------------------------- repository hygiene
crlf=$(grep -rlI $'\r' "$BACKEND" --include='*.sh' || true)
check "no backend script has Windows (CRLF) line endings" test -z "$crlf"

echo
if [[ $failed -eq 0 ]]; then
    echo "All $n checks passed."
    exit 0
fi
echo "$failed of $n checks FAILED."
exit 1
