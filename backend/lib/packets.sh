# shellcheck shell=bash
# backend/lib/packets.sh - how TShark is asked for a list of packets.
# Used by packet_analysis/read.sh (a file) and capture.sh (while capturing).

NM_LIB="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
NM_PACKET_SEP=$'\x1f'      # a control character cannot appear inside a tshark field
NM_PACKET_FIELDS=(-T fields -E "separator=$NM_PACKET_SEP" -E occurrence=f)
for nm_field in frame.number frame.time_epoch _ws.col.def_src _ws.col.def_dst tcp.srcport tcp.dstport \
         udp.srcport udp.dstport _ws.col.protocol frame.len tcp.flags.str dns.qry.name \
         dns.flags.response http.request.method http.host http.request.uri http.response.code \
         tls.handshake.extensions_server_name _ws.col.info; do
    NM_PACKET_FIELDS+=(-e "$nm_field")
done
unset nm_field
