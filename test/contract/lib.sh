# Shared helpers sourced by every test/contract/*.sh fragment. Not
# executable on its own -- test/contract_test.sh sources it before sourcing
# the per-subject fragments so they all share FAILURES/fail/expect_fail.

fail() {
	echo "FAIL: $1" >&2
	FAILURES=$((FAILURES + 1))
}

expect_fail() {
	desc="$1"
	shift
	out=$("$@" 2>&1)
	status=$?
	if [ "$status" -eq 0 ]; then
		fail "$desc unexpectedly succeeded"
		return
	fi
	case "$out" in
		*"${EXPECT_FAIL_CONTAINS:-}"*) ;;
		*) fail "$desc expected error containing '${EXPECT_FAIL_CONTAINS:-}', got '$out'" ;;
	esac
}

wait_for_mapped_client() {
	log=$1
	i=0
	while ! grep -q mapped "$log" 2>/dev/null; do
		i=$((i + 1))
		if [ "$i" -gt 50 ]; then
			fail "headless_client never reported mapped"
			cat "$log" >&2
			break
		fi
		sleep 0.1
	done
}

# Extracts "x y width height" from a query -T rectangle field.
rect_of() {
	echo "$1" | sed -n 's/.*"rectangle":{"x":\(-\{0,1\}[0-9]*\),"y":\(-\{0,1\}[0-9]*\),"width":\([0-9]*\),"height":\([0-9]*\)}.*/\1 \2 \3 \4/p'
}

# Extracts the hex ids of windowed (client != null) leaves from a query -T
# JSON blob, one per line. Splitting on every "{"id": boundary breaks the
# flattened JSON into one chunk per node (leaf or container, since both
# start that way), so each chunk holds only that node's own fields before
# its children's -- safe to grep within a chunk without tripping over the
# nested "rectangle"/child braces. Distinct from `query -N`, which lists
# every leaf including empty receptacles inserted by
# `node -i`/`--insert-receptacle` or presel.
window_ids_of() {
	printf '%s' "$1" | sed 's/{"id":"/\n{"id":"/g' |
		grep '"type":"leaf"' | grep -v '"client":null' |
		sed -n 's/^{"id":"\(0x[0-9a-f]*\)".*/\1/p'
}
