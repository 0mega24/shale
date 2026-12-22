# shale-4xr: when the shown desktop leaves a monitor, the monitor shows the desktop it showed
# before, not the ring neighbour. A desktop that never was shown there does not count.
dl_name=$("$SHALEC_BIN" query -M | head -n1)
"$SHALEC_BIN" monitor "$dl_name" -d d1 d2 d3 d4 d5 || fail "desktop_leaves: monitor -d failed"
add_monitor
dl_side=$("$SHALEC_BIN" query -M | tail -n1)
"$SHALEC_BIN" monitor "$dl_side" -d s1 s2 || fail "desktop_leaves: monitor -d on $dl_side failed"

dl_show() { # dl_show <desktop>...: show them in turn
	for dl_desk in "$@"; do
		"$SHALEC_BIN" desktop -f "$dl_desk" || fail "desktop_leaves: desktop -f $dl_desk failed"
	done
}
dl_expect() { # dl_expect <desktop> <what> [monitor]
	dl_on=${3:-$dl_name}
	"$SHALEC_BIN" monitor -f "$dl_on" || fail "desktop_leaves: monitor -f $dl_on failed"
	dl_out=$("$SHALEC_BIN" query -D -d focused)
	[ "$dl_out" = "$1" ] || fail "desktop_leaves: $2: $dl_on shows '$dl_out', not $1"
}
dl_move() { # dl_move <desktop> <monitor>
	"$SHALEC_BIN" desktop "$1" -m "$2" || fail "desktop_leaves: desktop $1 -m $2 failed"
}

dl_show d4
dl_move d4 "$dl_side"
dl_expect d1 "after the first switch"

dl_show d5 d3 d2
dl_move d2 "$dl_side"
dl_expect d3 "one desktop left"
dl_move d3 "$dl_side"
dl_expect d5 "a second desktop left"

# s2 was shown later than d1, but on the other monitor.
dl_show d1 d5 s1 s2 s1
dl_move s2 "$dl_name"
dl_move d5 "$dl_side"
dl_expect d1 "after a desktop from the other monitor came"

# A guest that goes home leaves too.
"$SHALEC_BIN" desktop d5 -m "$dl_name" || fail "desktop_leaves: desktop d5 -m failed"
remove_monitor
dl_show d1 s1
add_monitor
dl_expect d1 "after the guest went home"

# A removed desktop leaves its monitor as well.
dl_show s2 d1 d5
"$SHALEC_BIN" desktop d5 -r || fail "desktop_leaves: desktop d5 -r failed"
dl_expect d1 "after desktop -r"

dl_reset() { # both rings anew, the first desktop of each shown
	"$SHALEC_BIN" monitor "$dl_side" -d s1 s2 s3 s4 || fail "desktop_leaves: reset $dl_side failed"
	"$SHALEC_BIN" monitor "$dl_name" -d d1 d2 d3 d4 d5 ||
		fail "desktop_leaves: reset $dl_name failed"
}

# The history belongs to the ring: it survives a replug and goes along with a monitor swap.
dl_reset
dl_show s1 s4 d1
remove_monitor
add_monitor
dl_move s4 "$dl_name"
dl_expect s1 "after a replug" "$dl_side"

dl_reset
dl_show d1 d5
"$SHALEC_BIN" monitor "$dl_name" -s "$dl_side" || fail "desktop_leaves: monitor -s failed"
dl_move d5 "$dl_name"
dl_expect d1 "after a monitor swap" "$dl_side"

# A desktop that a move or a swap hid was shown too.
dl_reset
dl_show d1 d5 d3
dl_move d3 "$dl_side"
dl_move d3 "$dl_name"
dl_move d5 "$dl_side"
dl_expect d3 "after a desktop left and came back"

dl_reset
dl_show d1 d4 d2
"$SHALEC_BIN" desktop d2 -s d5 || fail "desktop_leaves: desktop -s failed"
dl_move d5 "$dl_side"
dl_expect d2 "after a desktop swap"

# Each action is for the desktop it names, which is not the focused one here (shale-1pw).
dl_reset
dl_show s1 d1
dl_rects() { # dl_rects <desktop>: how many leaves, with how many different rectangles
	"$SHALEC_BIN" query -T -d "$1" | python3 -c '
import json, sys
def leaves(n):
    return [] if n is None else [n["rectangle"]] if n["type"] == "leaf" else leaves(n["first_child"]) + leaves(n["second_child"])
found = leaves(json.load(sys.stdin)["root"])
print(len(found), len({(r["x"], r["y"], r["width"], r["height"]) for r in found}))'
}
for dl_step in "-R:1 1" "--add-void:2 2" "-l monocle:2 1" "-l next:2 2"; do
	# shellcheck disable=SC2086
	"$SHALEC_BIN" desktop s1 ${dl_step%:*} || fail "desktop_leaves: desktop s1 ${dl_step%:*} failed"
	dl_out=$(dl_rects s1)
	[ "$dl_out" = "${dl_step#*:}" ] || fail "desktop_leaves: desktop s1 ${dl_step%:*} left '$dl_out' on s1"
done
[ "$(dl_rects d1)" = "0 0" ] || fail "desktop_leaves: an action for s1 changed d1"
"$SHALEC_BIN" desktop s2 -n new -R || fail "desktop_leaves: desktop s2 -n new -R failed"
[ "$(dl_rects new)" = "1 1" ] || fail "desktop_leaves: the action after a rename left s2"
EXPECT_FAIL_CONTAINS="no such desktop"
for dl_action in "-n x" "-l monocle" "-R" "--add-void"; do
	# shellcheck disable=SC2086
	expect_fail "desktop nosuch $dl_action" "$SHALEC_BIN" desktop nosuch $dl_action
done
# shellcheck disable=SC2034
EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "desktop s3 -r -n x (s3 is gone)" "$SHALEC_BIN" desktop s3 -r -n x
dl_expect d1 "after actions for other desktops"
