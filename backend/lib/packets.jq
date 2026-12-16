# backend/lib/packets.jq - one line of TShark output as a JSON object.
# Load with:  jq -L "$NM_LIB" 'include "packets"; split($sep) | packet'
# The order of the fields is NM_PACKET_FIELDS in lib/packets.sh.

def num: if . == "" or . == null then null else (tonumber? // null) end;
def text: if . == "" or . == null then null else . end;

# "·······A··S·" -> "SYN, ACK"
def flags: if . == "" or . == null then null else . as $f
  | [["S", "SYN"], ["A", "ACK"], ["P", "PSH"], ["F", "FIN"], ["R", "RST"], ["U", "URG"]]
  | map(select(.[0] as $l | $f | contains($l)) | .[1]) | join(", ") | if . == "" then "none" else . end end;

def packet: {
  number: (.[0] | num), time_epoch: (.[1] | num), source: (.[2] | text), destination: (.[3] | text),
  source_port: ((.[4] | num) // (.[6] | num)), destination_port: ((.[5] | num) // (.[7] | num)),
  protocol: (.[8] | text), length: (.[9] | num), tcp_flags: (.[10] | flags),
  dns_name: (.[11] | text), dns_response: (if (.[12] | text) == null then null else (.[12] | IN("1", "True")) end),
  http_method: (.[13] | text), http_host: (.[14] | text), http_uri: (.[15] | text), http_status: (.[16] | num),
  tls_server_name: (.[17] | text), info: (.[18] | text)};
