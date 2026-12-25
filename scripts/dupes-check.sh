#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
# Fails when more of src/ and shalec/ is copied code than scripts/dupes-cap allows (percent, lizard).
# Lower the cap when a cleanup merges.
set -euo pipefail
cap=$(<scripts/dupes-cap)
report=$(lizard -l c -Eduplicate src shalec) || true # it exits 1 for long functions
rate=$(sed -n 's/^Total duplicate rate: \([0-9.]*\)%$/\1/p' <<<"$report")
[ -n "$rate" ] || {
	echo "dupes-check: no duplicate rate in the output of lizard" >&2
	exit 1
}
echo "copied code: $rate % (cap $cap %)"
awk -v rate="$rate" -v cap="$cap" 'BEGIN { exit !(rate + 0 <= cap + 0) }' && exit
echo "Merge a copy that you added. The largest, as copied lines and places (all: make dupes):"
awk '/^Duplicate block:/ { places = ""; lines = 0; next }
	/^\^/ { if (places != "") print lines, places; places = ""; next }
	/ ~ [0-9]+$/ { split($1, at, ":"); lines += $3 - at[2] + 1; places = places " " $1 "-" $3 }' <<<"$report" |
	sort -rn | sed -n 1,5p
exit 1
