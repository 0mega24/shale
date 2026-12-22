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
dl_expect() { # dl_expect <desktop> <what>
	"$SHALEC_BIN" monitor -f "$dl_name" || fail "desktop_leaves: monitor -f $dl_name failed"
	dl_out=$("$SHALEC_BIN" query -D -d focused)
	[ "$dl_out" = "$1" ] || fail "desktop_leaves: $2: $dl_name shows '$dl_out', not $1"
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
