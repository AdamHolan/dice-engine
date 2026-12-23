#!/bin/sh
# Run from the repository root. Every command starts a separate process.
set -eu
dice=${1:-build/dice}
tmp=$(mktemp -d)
save=$tmp/outing.sqlite
trap 'rm -f "$save" "$save-journal" "$save-wal" "$save-shm"; rmdir "$tmp"' EXIT
"$dice" init "$save" fixtures/independent.odm.workshop
"$dice" actor-add "$save" worker Rowan 1 14 14 12 10 10 12 >/dev/null
"$dice" dm "$save" act begin worker start
first=$("$dice" dm "$save" act depart worker move "North Track")
printf '%s\n' "$first"
again=$("$dice" dm "$save" act depart worker move "North Track")
test "$first" = "$again"
test "$first" = "$("$dice" dm "$save" receipt depart)"
echo 'Retry returned the original receipt. Reloading the save...'
"$dice" dm "$save" resume | python3 -c '
import json, sys
view = json.load(sys.stdin)
assert view["day"] == 2 and view["time"] == "00:00:30"
print(json.dumps(view,indent=2))'
