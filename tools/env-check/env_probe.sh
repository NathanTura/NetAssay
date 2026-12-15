#!/usr/bin/env bash
# Phase 1 environment probe (read-only). Prints facts, changes nothing.
grep -E '^(PRETTY_NAME|VERSION_ID)=' /etc/os-release
echo "kernel=$(uname -r)"
echo "user=$(whoami) home=$HOME shell=$SHELL"
echo "--- tools"
for c in bash ip ss ping traceroute tracepath dig nslookup getent lsof curl wget jq \
         tshark dumpcap wireshark capinfos editcap diff cmp lscpu free df uptime \
         hostnamectl timeout nproc awk sed python3 iperf3 speedtest-cli setcap getcap; do
  p=$(command -v "$c" 2>/dev/null)
  printf '%-14s %s\n' "$c" "${p:-MISSING}"
done
echo "--- sudo without password?"
if sudo -n true 2>/dev/null; then echo yes; else echo "no (password required)"; fi
echo "--- groups: $(id -Gn)"
echo "--- ping capability"
getcap "$(command -v ping)" 2>/dev/null || echo "getcap unavailable"
echo "net.ipv4.ping_group_range=$(cat /proc/sys/net/ipv4/ping_group_range 2>/dev/null)"
echo "--- wsl.conf"
cat /etc/wsl.conf 2>/dev/null || echo "(none)"
echo "--- interfaces"
ip -brief addr
echo "--- routes"
ip route
echo "--- resolv.conf"
grep -v '^#' /etc/resolv.conf
echo "--- systemd?"
ps -p 1 -o comm=
