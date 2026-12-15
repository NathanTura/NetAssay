#!/usr/bin/env bash
# Echo each argument back as JSON so we can see exactly what arrived, then exit 7.
printf '{"argc":%d,"args":[' "$#"
first=1
for a in "$@"; do
  [ $first -eq 1 ] || printf ','
  first=0
  printf '%s' "$a" | jq -Rs .
done
printf ']}\n'
echo "this goes to stderr" >&2
exit 7
