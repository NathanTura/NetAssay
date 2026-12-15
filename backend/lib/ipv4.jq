# backend/lib/ipv4.jq - IPv4 subnet arithmetic for jq.
# Load with:  jq -L "$BACKEND/lib" 'include "ipv4"; ...'
#
# An IPv4 address is a 32-bit number. Dotted notation a.b.c.d means
#   a*2^24 + b*2^16 + c*2^8 + d
# A prefix length p (the "/20" in 172.18.151.254/20) says the first p bits are
# the network part. The block size is 2^(32-p) addresses, so:
#   network   = floor(address / size) * size
#   broadcast = network + size - 1
#   netmask   = 2^32 - size
# Only + - * / and floor are used (no bitwise operators, which jq lacks).

def ipv4_to_int:
  split(".") | map(tonumber) | .[0] * 16777216 + .[1] * 65536 + .[2] * 256 + .[3];

def int_to_ipv4:
  . as $n
  | ($n / 16777216 | floor) as $a
  | (($n - $a * 16777216) / 65536 | floor) as $b
  | (($n - $a * 16777216 - $b * 65536) / 256 | floor) as $c
  | ($n - $a * 16777216 - $b * 65536 - $c * 256) as $d
  | "\($a).\($b).\($c).\($d)";

def block_size($prefix): pow(2; 32 - $prefix);

def ipv4_netmask($prefix): (pow(2; 32) - block_size($prefix)) | int_to_ipv4;

def ipv4_network($address; $prefix):
  (($address | ipv4_to_int) / block_size($prefix) | floor) * block_size($prefix) | int_to_ipv4;

def ipv4_broadcast($address; $prefix):
  ((($address | ipv4_to_int) / block_size($prefix) | floor) * block_size($prefix)
   + block_size($prefix) - 1) | int_to_ipv4;

# Usable host addresses (RFC 3021: a /31 has 2, a /32 has 1).
def ipv4_hosts($prefix):
  if $prefix >= 32 then 1 elif $prefix == 31 then 2 else block_size($prefix) - 2 end;

# One addr_info entry from `ip -j addr` -> the object the app shows.
def ipv4_details:
  {address: .local, prefix: .prefixlen, cidr: "\(.local)/\(.prefixlen)",
   netmask: ipv4_netmask(.prefixlen),
   network: "\(ipv4_network(.local; .prefixlen))/\(.prefixlen)",
   broadcast: ipv4_broadcast(.local; .prefixlen),
   usable_hosts: ipv4_hosts(.prefixlen),
   scope: .scope};
