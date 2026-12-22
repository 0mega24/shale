# node subject: needs a real mapped window, so this whole fragment is
# gated on HEADLESS_CLIENT_BIN being built (see test/meson.build).

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!

	wait_for_mapped_client "$CLIENT_LOG"
	wait_until "first client never reached the tree" 5 windowed_count_is 1

	# Free-text config values must reach every JSON reply escaped (shale-bf9.39).
	old_exclude=$("$SHALEC_BIN" config blur.exclude)
	old_profile=$("$SHALEC_BIN" config animation.profile)
	tab=$(printf '\t')
	exclude="a${tab}b\"c"
	profile='x"y'
	"$SHALEC_BIN" config blur.exclude "$exclude" || fail "config blur.exclude with TAB and quote failed"
	"$SHALEC_BIN" config animation.profile "$profile" || fail "config animation.profile with quote failed"
	# Each reply must parse and hold the decoded values; containers report "default"
	# and --windows has no profile field, so a value counts when it is present.
	for q in --effects -T --windows; do
		"$SHALEC_BIN" query "$q" | python3 -c '
import json, sys
want = {"exclude": sys.argv[1], "profile": sys.argv[2]}
seen = {}
def walk(v):
    if isinstance(v, dict):
        for k, x in v.items():
            if k in want:
                seen.setdefault(k, set()).add(x)
            walk(x)
    elif isinstance(v, list):
        for x in v:
            walk(x)
walk(json.load(sys.stdin))
sys.exit(0 if all(want[k] in vals for k, vals in seen.items()) else 1)
' "$exclude" "$profile" || fail "query $q with escaped config strings is not valid JSON or lost the values"
	done
	"$SHALEC_BIN" config blur.exclude "$old_exclude" || fail "config blur.exclude restore failed"
	"$SHALEC_BIN" config animation.profile "$old_profile" || fail "config animation.profile restore failed"

	out=$("$SHALEC_BIN" query -N)
	case "$out" in
		0x*) ;;
		*) fail "query -N with a mapped window expected a hex node id, got '$out'" ;;
	esac

	"$SHALEC_BIN" query -T -n focused.window >/dev/null \
		|| fail "query -T -n focused.window (scope + filter) failed"
	"$SHALEC_BIN" query -T -n focused.tiled >/dev/null \
		|| fail "query -T -n focused.tiled (scope + filter) failed"
	EXPECT_FAIL_CONTAINS="no such node"
	expect_fail "query -T -n focused.floating (tiled window, filter excludes it)" \
		"$SHALEC_BIN" query -T -n focused.floating
	"$SHALEC_BIN" query -m focused -d focused -n focused.window -T >/dev/null \
		|| fail "query -m/-d/-n combined with a filtered node selector failed"

	"$SHALEC_BIN" node -t floating || fail "node -t floating failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"floating"'*) ;;
		*) fail "query -T -n focused after 'node -t floating' expected state=floating, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore) failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"state":"tiled"'*) ;;
		*) fail "query -T after 'node -t tiled' expected state=tiled, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t fullscreen || fail "node -t fullscreen failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"fullscreen"'*) ;;
		*) fail "query -T -n focused after 'node -t fullscreen' expected state=fullscreen, got '$out'" ;;
	esac
	node_id=$(printf '%s' "$out" | sed -n 's/.*"id":"\(0x[0-9a-fA-F]*\)".*/\1/p')
	[ -n "$node_id" ] || fail "could not extract node id from '$out'"
	# Going fullscreen pulls a tiled window out of the BSP tree (like
	# floating already does) instead of leaving it as a tree leaf that
	# the normal layout pass would also try to resize -- its node id
	# should no longer appear anywhere in the whole-desktop tree dump.
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"\"id\":\"$node_id\""*) fail "query -T while '$node_id' is fullscreen still shows it in the BSP tree, got '$out'" ;;
		*) ;;
	esac

	# 'node -t fullscreen' while already fullscreen is a toggle: it should
	# leave fullscreen and put a tiled-origin window straight back in the
	# BSP tree, not sit as a no-op.
	"$SHALEC_BIN" node -t fullscreen \
		|| fail "node -t fullscreen (toggle off while fullscreen) failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"\"id\":\"$node_id\""*) ;;
		*) fail "query -T after toggling '$node_id' off fullscreen (via repeated 'node -t fullscreen') expected it back in the BSP tree, got '$out'" ;;
	esac
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"tiled"'*) ;;
		*) fail "query -T -n focused after toggling off fullscreen expected state=tiled, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -t fullscreen || fail "node -t fullscreen (re-enter for restore test) failed"
	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after fullscreen) failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"\"id\":\"$node_id\""*) ;;
		*) fail "query -T after restoring '$node_id' from fullscreen expected it back in the BSP tree, got '$out'" ;;
	esac

	"$SHALEC_BIN" node -f focused.leaf.!hidden >/dev/null \
		|| fail "node -f focused.leaf.!hidden ('!' negation, bspwm's real char) failed"
	EXPECT_FAIL_CONTAINS="no matching node to focus"
	expect_fail "node -f focused.!leaf (bang-negated filter excludes a real leaf)" \
		"$SHALEC_BIN" node -f focused.!leaf

	"$SHALEC_BIN" node -F horizontal || fail "node -F horizontal failed"
	"$SHALEC_BIN" node -i || fail "node -i (insert-receptacle short flag) failed"
	"$SHALEC_BIN" node -E || fail "node -E equalize failed"
	"$SHALEC_BIN" node -B || fail "node -B balance failed"
	"$SHALEC_BIN" node -C forward || fail "node -C forward failed"
	"$SHALEC_BIN" node -C backward || fail "node -C backward failed"

	# Real desktop transfer: add a throwaway empty desktop to move into
	# (the ring may hold one desktop or more, depending on the earlier
	# fragments in this family).
	"$SHALEC_BIN" monitor -a chat || fail "monitor -a chat (for node -d coverage) failed"
	nid=$("$SHALEC_BIN" query -T -n focused.window | sed -n 's/.*"id":"\(0x[0-9a-f]*\)".*/\1/p')
	case "$nid" in
		0x*) ;;
		*) fail "could not extract focused.window node id before node -d, got '$nid'" ;;
	esac
	nidfield="\"id\":\"$nid\""
	"$SHALEC_BIN" node -d chat || fail "node -d chat failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"$nidfield"*) fail "query -T on phase3 after node -d chat should no longer contain $nid, got '$out'" ;;
		*) ;;
	esac
	"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat after node -d failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -T on chat after node -d chat expected to contain $nid, got '$out'" ;;
	esac
	"$SHALEC_BIN" node -d phase3 || fail "node -d phase3 (move back) failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"$nidfield"*) fail "query -T on chat after node -d phase3 should no longer contain $nid, got '$out'" ;;
		*) ;;
	esac
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -T on phase3 after moving back expected to contain $nid, got '$out'" ;;
	esac
	# Floating (and fullscreen, which shares the same floating.entries
	# list -- see shale_tree_set_fullscreen(), src/tree.c) windows must
	# stay tied to the desktop they were floated on, not show on every
	# desktop of the monitor: window_matches_scope() (src/ipc/query.c)
	# only recently learned to use entry->desktop for a floating node
	# instead of "whatever desktop its monitor currently has focused".
	"$SHALEC_BIN" node "$nid" -t floating || fail "node $nid -t floating (for desktop-scoping coverage) failed"
	out=$("$SHALEC_BIN" query -d phase3 --windows)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -d phase3 --windows right after floating on phase3 expected $nid, got '$out'" ;;
	esac
	out=$("$SHALEC_BIN" query -d chat --windows)
	case "$out" in
		*"$nidfield"*) fail "query -d chat --windows should not contain $nid (floated on phase3, not chat), got '$out'" ;;
		*) ;;
	esac
	"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat (float desktop-scoping coverage) failed"
	out=$("$SHALEC_BIN" query -d phase3 --windows)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -d phase3 --windows after switching to chat should still contain $nid (still owned by phase3), got '$out'" ;;
	esac
	out=$("$SHALEC_BIN" query -d chat --windows)
	case "$out" in
		*"$nidfield"*) fail "query -d chat --windows should still not contain $nid just because chat is now focused, got '$out'" ;;
		*) ;;
	esac
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 (float desktop-scoping restore) failed"
	"$SHALEC_BIN" node "$nid" -t tiled || fail "node $nid -t tiled (restore after desktop-scoping coverage) failed"

	# Same coverage again for fullscreen specifically -- it takes a
	# different code path to floating.entries membership (the was_tiled
	# branch in shale_tree_set_fullscreen()) than shale_tree_float_toplevel()
	# does above, so it needs its own assertion.
	"$SHALEC_BIN" node "$nid" -t fullscreen || fail "node $nid -t fullscreen (for desktop-scoping coverage) failed"
	out=$("$SHALEC_BIN" query -d phase3 --windows)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -d phase3 --windows right after fullscreening on phase3 expected $nid, got '$out'" ;;
	esac
	"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat (fullscreen desktop-scoping coverage) failed"
	out=$("$SHALEC_BIN" query -d chat --windows)
	case "$out" in
		*"$nidfield"*) fail "query -d chat --windows should not contain $nid (fullscreened on phase3, not chat), got '$out'" ;;
		*) ;;
	esac
	out=$("$SHALEC_BIN" query -d phase3 --windows)
	case "$out" in
		*"$nidfield"*) ;;
		*) fail "query -d phase3 --windows after switching to chat should still contain the fullscreen $nid, got '$out'" ;;
	esac
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 (fullscreen desktop-scoping restore) failed"
	"$SHALEC_BIN" node "$nid" -t tiled || fail "node $nid -t tiled (restore after fullscreen desktop-scoping coverage) failed"

	"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat (to remove it empty) failed"
	"$SHALEC_BIN" desktop -r || fail "desktop -r chat (cleanup) failed"
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore (after chat cleanup) failed"

	EXPECT_FAIL_CONTAINS="no such desktop"
	expect_fail "node -d nonexistent" "$SHALEC_BIN" node -d nonexistent
	"$SHALEC_BIN" node -m focused || fail "node -m focused failed"
	EXPECT_FAIL_CONTAINS="no such monitor"
	expect_fail "node -m nonexistent" "$SHALEC_BIN" node -m nonexistent

	"$SHALEC_BIN" node -g urgent=on || fail "node -g urgent=on failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"flags":['*'"urgent"'*) ;;
		*) fail "query -T -n focused after 'node -g urgent=on' expected urgent flag, got '$out'" ;;
	esac
	"$SHALEC_BIN" node -g urgent=off || fail "node -g urgent=off failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) fail "query -T -n focused after 'node -g urgent=off' still shows urgent flag" ;;
		*) ;;
	esac
	"$SHALEC_BIN" node -g urgent=toggle || fail "node -g urgent=toggle (on) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) ;;
		*) fail "query -T -n focused after 'node -g urgent=toggle' expected urgent flag, got '$out'" ;;
	esac
	"$SHALEC_BIN" node -g urgent=toggle || fail "node -g urgent=toggle (off) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"urgent"'*) fail "query -T -n focused after second 'node -g urgent=toggle' still shows urgent flag" ;;
		*) ;;
	esac

	# report (docs/ipc.md's bspwm-style status line): the focused node's
	# state/flag segments should reflect 'node -g marked=on' on a tiled
	# node -- "TT" (tiled) then "G" with an "M" (marked) letter.
	"$SHALEC_BIN" node -g marked=on || fail "node -g marked=on (report check) failed"
	out=$("$SHALEC_BIN" wm -g)
	case "$out" in
		*":TT:G"*"M"*) ;;
		*) fail "wm -g after 'node -g marked=on' expected ':TT:G...M...', got '$out'" ;;
	esac
	"$SHALEC_BIN" node -g marked=off || fail "node -g marked=off (report restore) failed"

	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_stack --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"
	for side in below normal above; do
		"$SHALEC_BIN" node -l "$side" || fail "node -l $side failed"
		out=$("$SHALEC_BIN" query -T -n focused)
		case "$out" in
			*"\"layer\":\"$side\""*) ;;
			*) fail "query -T -n focused after 'node -l $side' expected layer=$side, got '$out'" ;;
		esac
	done
	wait_until "node_stack position=above never arrived" 5 grep -q '"position":"above"' "$SUB_OUT"
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	if ! grep -q '"event":"node_stack"' "$SUB_OUT"; then
		fail "subscribe never saw a node_stack event for 'node -l'"
		cat "$SUB_OUT" >&2
	fi
	if ! grep -q '"position":"above"' "$SUB_OUT"; then
		fail "node_stack event never showed position=above after 'node -l above'"
	fi
	"$SHALEC_BIN" node -l normal || fail "node -l normal (restore) failed"

	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_presel --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"
	"$SHALEC_BIN" node -p east || fail "node -p east failed"
	"$SHALEC_BIN" node -o 0.75 || fail "node -o 0.75 failed"
	wait_until "node_presel ratio=0.7500 never arrived" 5 grep -q '"ratio":0.7500' "$SUB_OUT"
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	if ! grep -q '"event":"node_presel"' "$SUB_OUT"; then
		fail "subscribe never saw a node_presel event for 'node -p east'"
		cat "$SUB_OUT" >&2
	fi
	if ! grep -q '"dir":"east"' "$SUB_OUT"; then
		fail "node_presel event missing dir=east"
	fi
	if ! grep -q '"ratio":0.7500' "$SUB_OUT"; then
		fail "node_presel event never showed ratio=0.7500 after 'node -o 0.75'"
	fi
	"$SHALEC_BIN" node -p ~east || fail "node -p ~east (cancel presel) failed"

	"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"

	"$SHALEC_BIN" node -t floating || fail "node -t floating (geometry) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x0=$1; y0=$2; w0=$3; h0=$4

	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_geometry --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	subscribe_ready "$SUB_PID"

	"$SHALEC_BIN" node -v 15 20 || fail "node -v 15 20 (move) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x1=$1; y1=$2; w1=$3; h1=$4
	[ "$x1" -eq "$((x0 + 15))" ] || fail "node -v move: expected x=$((x0 + 15)), got x=$x1"
	[ "$y1" -eq "$((y0 + 20))" ] || fail "node -v move: expected y=$((y0 + 20)), got y=$y1"

	wait_until "node_geometry event never arrived" 5 grep -q '"event":"node_geometry"' "$SUB_OUT"
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	if ! grep -q '"event":"node_geometry"' "$SUB_OUT"; then
		fail "subscribe never saw a node_geometry event for 'node -v' (move)"
		cat "$SUB_OUT" >&2
	fi

	"$SHALEC_BIN" node -z left 10 0 || fail "node -z left 10 0 (resize) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x2=$1; w2=$3
	[ "$x2" -eq "$((x1 + 10))" ] || fail "node -z left resize: expected x=$((x1 + 10)), got x=$x2"
	[ "$w2" -eq "$((w1 - 10))" ] || fail "node -z left resize: expected width=$((w1 - 10)), got width=$w2"

	"$SHALEC_BIN" node -z bottom 0 12 || fail "node -z bottom 0 12 (resize) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	h3=$4
	[ "$h3" -eq "$((h1 + 12))" ] || fail "node -z bottom resize: expected height=$((h1 + 12)), got height=$h3"

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after geometry) failed"

	if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
		"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
		CLIENT_PID2=$!

		wait_for_mapped_client "$CLIENT_LOG2"
		wait_until "second client never reached the tree" 5 windowed_count_is 2

		"$SHALEC_BIN" node -r 0.3 || fail "node -r 0.3 failed"
		out=$("$SHALEC_BIN" query -T)
		case "$out" in
			*'"split_ratio":0.3000'*) ;;
			*) fail "node -r 0.3 expected parent split_ratio 0.3000 in query -T, got '$out'" ;;
		esac

		# query -T gives the id of a split: -E, -B and -F take it (shale-app).
		split=$("$SHALEC_BIN" query -T | python3 -c '
import json, sys
print(json.load(sys.stdin)["root"]["id"])')
		for action in "-F horizontal" "-F horizontal" -B -E; do # -E last: it resets the ratios
			"$SHALEC_BIN" node -r 0.3 || fail "node -r 0.3 before 'node SPLIT $action' failed"
			before=$("$SHALEC_BIN" query -T)
			# shellcheck disable=SC2086
			"$SHALEC_BIN" node "$split" $action || fail "node $split $action failed"
			[ "$("$SHALEC_BIN" query -T)" != "$before" ] || fail "node $split $action changed nothing"
			EXPECT_FAIL_CONTAINS="no matching node"
			# shellcheck disable=SC2086
			expect_fail "node 0xffffff $action" "$SHALEC_BIN" node 0xffffff $action
		done
		# An id over 32 bits is no node; its low half was (shale-sm2t).
		leaf=$("$SHALEC_BIN" query -N -n focused)
		before=$("$SHALEC_BIN" query -T)
		for wide in "$((split + 4294967296)) -F horizontal" "${split}x -F horizontal" \
			"$((leaf + 4294967296)) -g marked=on"; do
			# shellcheck disable=SC2086
			expect_fail "node $wide" "$SHALEC_BIN" node $wide
		done
		[ "$("$SHALEC_BIN" query -T)" = "$before" ] || fail "an id that is no node changed the tree"
		"$SHALEC_BIN" node -r 0.3 || fail "node -r 0.3 after 'node SPLIT -E' failed"

		# query -N would also count the standalone receptacle left behind
		# by 'node -i/--insert-receptacle' above, so use window_ids_of (lib.sh)
		# to work from the actual windowed leaves instead of raw leaf count.
		out=$("$SHALEC_BIN" query -T)
		before_ids=$(window_ids_of "$out")
		before_count=$(printf '%s\n' "$before_ids" | grep -c '^0x')
		[ "$before_count" -eq 2 ] || fail "expected 2 windowed leaves with two mapped clients, got $before_count"
		id_a=$(printf '%s\n' "$before_ids" | sed -n '1p')
		id_b=$(printf '%s\n' "$before_ids" | sed -n '2p')

		"$SHALEC_BIN" node -f "$id_a" || fail "node -f <NAME selector $id_a> failed"
		"$SHALEC_BIN" node -f "$id_b" || fail "node -f <NAME selector $id_b> failed"
		"$SHALEC_BIN" node -f focused.tiled || fail "node -f focused.tiled failed"
		"$SHALEC_BIN" node -f focused.window || fail "node -f focused.window failed"
		"$SHALEC_BIN" node -f newest.local || fail "node -f newest.local failed"
		"$SHALEC_BIN" node -f newest || fail "node -f newest failed"
		# next/prev/directional selectors may legitimately land on the
		# standalone receptacle inserted above (it's a real leaf in the
		# ring), so these are exercised for parser/exec coverage without
		# asserting which leaf they land on.
		"$SHALEC_BIN" node -f next >/dev/null 2>&1
		"$SHALEC_BIN" node -f prev >/dev/null 2>&1
		for dir in west east north south; do
			"$SHALEC_BIN" node -f "$dir" >/dev/null 2>&1
		done

		"$SHALEC_BIN" node -f "$id_a" || fail "node -f $id_a before --split failed"
		"$SHALEC_BIN" node --split east 2 || fail "node --split east 2 failed"
		"$SHALEC_BIN" node biggest.~window --split south 3 || fail "node biggest.~window --split south 3 failed"
		out=$("$SHALEC_BIN" query -T)
		windowed=$(printf '%s\n' "$(window_ids_of "$out")" | grep -c '^0x')
		voids=$(printf '%s\n' "$out" | grep -o '"client":null' | wc -l)
		[ "$windowed" -eq 2 ] || fail "node --split should preserve two client leaves, got $windowed: '$out'"
		[ "$voids" -ge 3 ] || fail "node --split should create at least three void slots, got $voids: '$out'"

		"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
		CLIENT_PID3=$!
		wait_for_mapped_client "$CLIENT_LOG3"
		wait_until "queued count-split slot should accept mapped client" 5 windowed_count_is 3
		out=$("$SHALEC_BIN" query -T)
		windowed=$(printf '%s\n' "$(window_ids_of "$out")" | grep -c '^0x')
		voids_after_fill=$(printf '%s\n' "$out" | grep -o '"client":null' | wc -l)
		[ "$windowed" -eq 3 ] || fail "queued count-split slot should accept mapped client, got $windowed windowed leaves: '$out'"
		[ "$voids_after_fill" -eq "$((voids - 1))" ] ||
			fail "queued count-split slot should be consumed; before=$voids after=$voids_after_fill tree='$out'"
		"$SHALEC_BIN" node -k || fail "node -k third filled split client failed"
		wait_until "third headless_client did not exit after node -k" 5 pid_gone "$CLIENT_PID3"

		CLIENT_PID3=""

		EXPECT_FAIL_CONTAINS="no matching node to focus"
		expect_fail "node -f focused.floating (none floating)" "$SHALEC_BIN" node -f focused.floating
		EXPECT_FAIL_CONTAINS="no matching node to focus"
		expect_fail "node -f focused.~tiled" "$SHALEC_BIN" node -f focused.~tiled

		focus_after() { # focus_after ID:ACTION:FOCUSED_ID...: no FOCUSED_ID = no focus
			for step in "$@"; do
				id=${step%%:*} action=${step#*:}
				# shellcheck disable=SC2086
				"$SHALEC_BIN" node "$id" ${action%:*} || fail "node $id ${action%:*} failed"
				out=$("$SHALEC_BIN" query --windows | python3 -c '
import json, sys
print("".join(w["id"] for w in json.load(sys.stdin) if w["focused"]))')
				[ "$out" = "${step##*:}" ] || fail "after node $id ${action%:*}: focus is on '$out', want '${step##*:}'"
			done
		}
		# The hidden flag on the focused window gives the focus away, as a minimize does (shale-l35).
		focus_after "$id_a:-f:$id_a" "$id_a:-g hidden=on:$id_b" "$id_b:-g hidden=on:" \
			"$id_a:-g hidden=off:" "$id_b:-g hidden=off:" "$id_b:-f:$id_b"

		# node -s across a shown and a hidden desktop moves the drawn state with the clients (shale-brh).
		window_visible_is() {
			"$SHALEC_BIN" query --windows | python3 -c '
import json, sys
sys.exit(0 if any(w["id"] == sys.argv[1] and str(w["visible"]).lower() == sys.argv[2]
                  for w in json.load(sys.stdin)) else 1)
' "$1" "$2"
		}
		"$SHALEC_BIN" monitor -a chat || fail "monitor -a chat (for cross-desktop node -s) failed"
		"$SHALEC_BIN" node "$id_b" -d chat || fail "node $id_b -d chat (cross-desktop node -s) failed"
		wait_until "node -d chat should hide $id_b" 5 window_visible_is "$id_b" false
		# Only a window with no hidden flag, on a shown desktop, is drawn (shale-cyu).
		for step in "$id_b:-g hidden=on:false" "$id_b:-g hidden=off:false" \
			"$id_a:-t floating:true" "$id_a:-g hidden=on:false" "$id_a:-t tiled:false" \
			"$id_b:-d phase3:true" "$id_a:-D $id_b east:false" \
			"$id_a:-g hidden=off:true" "$id_b:-d chat:false"; do
			id=${step%%:*} action=${step#*:}
			# shellcheck disable=SC2086
			"$SHALEC_BIN" node "$id" ${action%:*} || fail "node $id ${action%:*} failed"
			window_visible_is "$id" "${step##*:}" || fail "after node $id ${action%:*}: visible is not ${step##*:}"
		done
		# A move that hides the focused window gives the focus to a shown one, or to none (shale-r03).
		focus_after "$id_a:-f:$id_a" "$id_a:-n $id_b:" "$id_a:-d phase3:$id_a" "$id_b:-d phase3:$id_a" \
			"$id_a:-d chat:$id_b" "$id_a:-d phase3:$id_b" "$id_b:-d chat:$id_a"
		# The moved client of the target gets focus, so target the hidden one: chat stays hidden.
		"$SHALEC_BIN" node "$id_b" -s "$id_a" || fail "node $id_b -s $id_a (cross-desktop swap) failed"
		wait_until "node -s: the client swapped onto the shown desktop must be drawn" 5 \
			window_visible_is "$id_a" true
		wait_until "node -s: the client swapped onto the hidden desktop must not be drawn" 5 \
			window_visible_is "$id_b" false
		"$SHALEC_BIN" node "$id_b" -s "$id_a" || fail "node $id_b -s $id_a (swap back) failed"
		"$SHALEC_BIN" node "$id_b" -d phase3 || fail "node $id_b -d phase3 (restore) failed"
		"$SHALEC_BIN" desktop -f chat || fail "desktop -f chat (to remove it empty) failed"
		"$SHALEC_BIN" desktop -r || fail "desktop -r chat (cleanup) failed"
		"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 restore (after cross-desktop swap) failed"

		# A preselected space can be taken, or its window can leave: SHALE_CHECK_MODEL checks the tree.
		# --add-void leaves an empty leaf, which keeps the desktop, so it is not removed after.
		"$SHALEC_BIN" monitor -a presel || fail "monitor -a presel failed"
		"$SHALEC_BIN" node "$id_a" -d presel || fail "node $id_a -d presel failed"
		"$SHALEC_BIN" node "$id_b" -d presel || fail "node $id_b -d presel failed"
		"$SHALEC_BIN" desktop -f presel || fail "desktop -f presel failed"
		for action in "-n last" "last -n focused" "last -D focused west" "-t floating" "-C forward" \
			"last -n west" "last -s west" "-s west" "west -s last" "west -s focused"; do
			"$SHALEC_BIN" node -p west || fail "node -p west before 'node $action' failed"
			# shellcheck disable=SC2086
			"$SHALEC_BIN" node $action || fail "node $action on a preselected window failed"
			"$SHALEC_BIN" node -t tiled || fail "node -t tiled after 'node $action' failed"
			windowed_count_is 2 || fail "node $action on a preselected window lost a window"
			tree_lacks '"client":null' || fail "node $action left the preselected space behind"
		done
		for dir in west east north south; do # the change of the mode ends the space and makes it again
			"$SHALEC_BIN" node -p "$dir" || fail "node -p $dir before the mode change failed"
			"$SHALEC_BIN" config presel_feedback_mode overlay || fail "presel_feedback_mode overlay failed"
			tree_lacks '"client":null' || fail "overlay left the preselected space ($dir) in the tree"
			"$SHALEC_BIN" config presel_feedback_mode retile || fail "presel_feedback_mode retile failed"
			tree_has '"client":null' || fail "retile made no preselected space ($dir)"
			"$SHALEC_BIN" node -p "~$dir" || fail "node -p ~$dir after the mode change failed"
		done
		"$SHALEC_BIN" node -D last west >/dev/null 2>&1 # or it is there already
		for action in "-v east" "-s last" "-D last"; do # the next action is for the same window
			# shellcheck disable=SC2086
			"$SHALEC_BIN" node $action -g marked=on || fail "node $action -g marked=on failed"
			"$SHALEC_BIN" query -N -n focused.marked >/dev/null || fail "node $action -g marked=on marked another window"
			for id in focused last; do
				"$SHALEC_BIN" node "$id" -g marked=off || fail "node $id -g marked=off after 'node $action' failed"
			done
		done
		"$SHALEC_BIN" node -p west || fail "node -p west before 'node -s west' failed"
		EXPECT_FAIL_CONTAINS="no matching node to swallow into"
		expect_fail "node -n into the window's own preselected space" "$SHALEC_BIN" node -n west
		for action in "-p west" "-o 0.3" "-p ~west"; do
			EXPECT_FAIL_CONTAINS="node is the space of a preselection"
			# shellcheck disable=SC2086
			expect_fail "node west $action (a preselected space)" "$SHALEC_BIN" node west $action
		done
		EXPECT_FAIL_CONTAINS="no matching node"
		expect_fail "node west -C forward -p west (-C ends the space)" \
			"$SHALEC_BIN" node west -C forward -p west
		"$SHALEC_BIN" node -p west || fail "node -p west after 'node west -C' failed"
		"$SHALEC_BIN" node -s west || fail "node -s west (into the preselected space) failed"
		id=$(window_ids_of "$("$SHALEC_BIN" query -T -n focused)")
		"$SHALEC_BIN" node -p west || fail "node -p west before the space gets the focus failed"
		"$SHALEC_BIN" node -f west || fail "node -f west (the preselected space) failed"
		"$SHALEC_BIN" desktop --add-void "$id" || fail "desktop --add-void beside the preselection failed"
		"$SHALEC_BIN" node -f "$id" || fail "node -f $id after --add-void failed"
		"$SHALEC_BIN" node -p west || fail "node -p west before a new window failed"
		"$SHALEC_BIN" node -f west || fail "node -f west before a new window failed"
		"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
		CLIENT_PID3=$!
		wait_for_mapped_client "$CLIENT_LOG3"
		wait_until "a new window should take the preselected space" 5 windowed_count_is 3
		"$SHALEC_BIN" node -k || fail "node -k of the window in the preselected space failed"
		wait_until "window in the preselected space did not exit" 5 pid_gone "$CLIENT_PID3"
		CLIENT_PID3=""
		"$SHALEC_BIN" node -t floating || fail "node -t floating before node -p failed"
		for action in "-p west" "-o 0.3"; do
			EXPECT_FAIL_CONTAINS="node is not tiled"
			# shellcheck disable=SC2086
			expect_fail "node $action on a floating window" "$SHALEC_BIN" node $action
		done
		"$SHALEC_BIN" node -t tiled || fail "node -t tiled after node -p failed"
		for id in $(window_ids_of "$("$SHALEC_BIN" query -T)"); do
			"$SHALEC_BIN" node "$id" -d phase3 || fail "node $id -d phase3 (after presel) failed"
		done
		"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 (after presel) failed"
		before_ids=$(window_ids_of "$("$SHALEC_BIN" query -T)")
		id_a=$(printf '%s\n' "$before_ids" | sed -n '1p')
		id_b=$(printf '%s\n' "$before_ids" | sed -n '2p')

		"$SHALEC_BIN" node -f "$id_a" || fail "node -f $id_a (re-focus before swap/swallow) failed"
		"$SHALEC_BIN" node -s "$id_b" || fail "node -s $id_b (swap) failed"
		# node -s swaps which client's surface backs id_a/id_b, and
		# "focused" tracks the surface, not the node id -- so after the
		# swap, "focused" now resolves to the id_b struct (it inherited the
		# previously-focused surface). Swallow it back into id_a.
		"$SHALEC_BIN" node -n "$id_a" || fail "node -n $id_a (swallow into sibling) failed"

		EXPECT_FAIL_CONTAINS="no matching node"
		expect_fail "node -c on nonexistent selector" "$SHALEC_BIN" node 0xdeadbeef -c
		EXPECT_FAIL_CONTAINS="no matching node"
		expect_fail "node -k on nonexistent selector" "$SHALEC_BIN" node 0xdeadbeef -k

		# id_a/id_b are node-struct ids, stable across the swap/swallow
		# above even though the swap can reassign which client backs which
		# id; targeting id_a by name keeps this deterministic regardless.
		"$SHALEC_BIN" node -f "$id_a" || fail "node -f $id_a (pick a target for close) failed"
		"$SHALEC_BIN" node -c || fail "node -c (close cooperative headless_client) failed"
		wait_until "node -c expected windowed-leaf count to drop from $before_count to $((before_count - 1))" 5 windowed_count_is "$((before_count - 1))"


		"$SHALEC_BIN" node newest.window -k || fail "node -k (kill, sends SIGKILL to the client pid) failed"
		both_clients_gone() {
			pid_gone "$CLIENT_PID" && pid_gone "$CLIENT_PID2"
		}
		wait_until "node -c/node -k never terminated both headless_client processes" 5 both_clients_gone

		# Reconcile which underlying pid node -k actually killed (swap
		# above may have moved either client onto id_a) so the trap-based
		# cleanup doesn't try to kill an already-dead pid or leak the
		# survivor.
		if ! kill -0 "$CLIENT_PID" 2>/dev/null; then
			CLIENT_PID=""
		elif ! kill -0 "$CLIENT_PID2" 2>/dev/null; then
			CLIENT_PID2=""
		fi
		out=$("$SHALEC_BIN" query -T)
		after_count=$(printf '%s\n' "$(window_ids_of "$out")" | grep -c '^0x')
		[ "$after_count" -eq 0 ] \
			|| fail "node -c/node -k expected no windowed leaves, got $after_count"
	fi

	kill "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
else
	echo "skipping mapped-window checks: no headless_client binary" >&2
fi
