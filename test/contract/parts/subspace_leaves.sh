# shale-4xr: when the shown workspace leaves a monitor, the monitor shows the one it showed before, not
# the next one of the list. A workspace that never was shown there does not count.
dl_name=HEADLESS-1
dl_side=HEADLESS-2
dl_lines() { # dl_lines <those of the first monitor> <those of the second one>
	workspaces "for i, names in ipairs{\"$1\", \"$2\"} do for n in names:gmatch(\"%S+\") do
	workspace(n, {\"HEADLESS-\" .. i, \"any\"}) end end"
}
dl_lines "d1 d2 d3 d4 d5" ""
add_monitor
dl_lines "d1 d2 d3 d4 d5" "s1 s2"

dl_show() { # dl_show <subspace>...: show them in turn
	for dl_desk in "$@"; do
		"$SHALEC_BIN" subspace -f "$dl_desk" || fail "subspace_leaves: subspace -f $dl_desk failed"
	done
}
dl_expect() { # dl_expect <subspace> <what> [monitor]
	dl_on=${3:-$dl_name}
	"$SHALEC_BIN" monitor -f "$dl_on" || fail "subspace_leaves: monitor -f $dl_on failed"
	dl_out=$("$SHALEC_BIN" query --subspaces -w focused)
	[ "$dl_out" = "$1" ] || fail "subspace_leaves: $2: $dl_on shows '$dl_out', not $1"
}
dl_show d4
dl_lines "d1 d2 d3 d5" "s1 s2 d4"
dl_expect d1 "after the first switch"

dl_show d5 d3 d2
dl_lines "d1 d3 d5" "s1 s2 d4 d2"
dl_expect d3 "one workspace left"
dl_lines "d1 d5" "s1 s2 d4 d2 d3"
dl_expect d5 "a second workspace left"

# s2 was shown later than d1, but on the other monitor.
dl_show d1 d5 s1 s2 s1
dl_lines "d1 s2" "s1 d5"
dl_expect d1 "after a workspace of the other monitor came"

# A guest that goes home leaves too.
remove_monitor
dl_show d1 s1
add_monitor
dl_expect d1 "after the guest went home"

# A workspace that the file drops leaves its monitor as well.
dl_lines "d1 d2 d5" "s1 s2 s3"
dl_show s2 d1 d5
dl_lines "d1 d2" "s1 s2 s3"
dl_expect d1 "after a dropped line"

# The history survives a replug.
dl_show s1 s3
remove_monitor
add_monitor
dl_lines "d1 d2 s3" "s1 s2"
dl_expect s1 "after a replug" "$dl_side"

# Each action is for the subspace it names, which is not the focused one here (shale-1pw).
dl_lines "d1 d2" "s1 s2"
dl_show s1 d1
dl_rects() { # dl_rects <subspace>: how many leaves, with how many different rectangles
	"$SHALEC_BIN" query -T -w "$1" | python3 -c '
import json, sys
def leaves(n):
    return [] if n is None else [n["rectangle"]] if n["type"] == "leaf" else leaves(n["first_child"]) + leaves(n["second_child"])
found = leaves(json.load(sys.stdin)["root"])
print(len(found), len({(r["x"], r["y"], r["width"], r["height"]) for r in found}))'
}
for dl_step in "--add-void:1 1" "--add-void:2 2" "-l monocle:2 1" "-l next:2 2"; do
	# shellcheck disable=SC2086
	"$SHALEC_BIN" subspace s1 ${dl_step%:*} || fail "subspace_leaves: subspace s1 ${dl_step%:*} failed"
	dl_out=$(dl_rects s1)
	[ "$dl_out" = "${dl_step#*:}" ] || fail "subspace_leaves: subspace s1 ${dl_step%:*} left '$dl_out' on s1"
done
[ "$(dl_rects d1)" = "0 0" ] || fail "subspace_leaves: an action for s1 changed d1"
EXPECT_FAIL_CONTAINS="no such subspace"
for dl_action in "-l monocle" "-s d1" "--add-void"; do
	# shellcheck disable=SC2086
	expect_fail "subspace nosuch $dl_action" "$SHALEC_BIN" subspace nosuch $dl_action
done
dl_expect d1 "after actions for other subspaces"
