# node subject: needs a real mapped window, so this whole fragment is
# gated on HEADLESS_CLIENT_BIN being built (see test/meson.build).

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!

	i=0
	while ! grep -q mapped "$CLIENT_LOG" 2>/dev/null; do
		i=$((i + 1))
		if [ "$i" -gt 50 ]; then
			fail "headless_client never reported mapped"
			cat "$CLIENT_LOG" >&2
			break
		fi
		sleep 0.1
	done

	out=$("$SHALEC_BIN" query -N)
	case "$out" in
		0x*) ;;
		*) fail "query -N with a mapped window expected a hex node id, got '$out'" ;;
	esac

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

	"$SHALEC_BIN" node -t tiled || fail "node -t tiled (restore after fullscreen) failed"

	"$SHALEC_BIN" node -F horizontal || fail "node -F horizontal failed"
	"$SHALEC_BIN" node --insert-receptacle || fail "node --insert-receptacle failed"
	"$SHALEC_BIN" node -E || fail "node -E equalize failed"
	"$SHALEC_BIN" node -B || fail "node -B balance failed"
	"$SHALEC_BIN" node -C forward || fail "node -C forward failed"
	"$SHALEC_BIN" node -C backward || fail "node -C backward failed"

	EXPECT_FAIL_CONTAINS="node transfer to desktop requires"
	expect_fail "node -d focused" "$SHALEC_BIN" node -d focused
	EXPECT_FAIL_CONTAINS="node transfer to monitor requires"
	expect_fail "node -m focused" "$SHALEC_BIN" node -m focused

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

	for side in below normal above; do
		"$SHALEC_BIN" node -l "$side" || fail "node -l $side failed"
		out=$("$SHALEC_BIN" query -T -n focused)
		case "$out" in
			*"\"layer\":\"$side\""*) ;;
			*) fail "query -T -n focused after 'node -l $side' expected layer=$side, got '$out'" ;;
		esac
	done
	"$SHALEC_BIN" node -l normal || fail "node -l normal (restore) failed"

	>"$SUB_OUT"
	"$SHALEC_BIN" subscribe node_presel --json >"$SUB_OUT" 2>&1 &
	SUB_PID=$!
	sleep 0.3
	"$SHALEC_BIN" node -i east || fail "node -i east failed"
	sleep 0.3
	"$SHALEC_BIN" node -o 0.75 || fail "node -o 0.75 failed"
	sleep 0.3
	kill "$SUB_PID" 2>/dev/null
	SUB_PID=""
	if ! grep -q '"event":"node_presel"' "$SUB_OUT"; then
		fail "subscribe never saw a node_presel event for 'node -i east'"
		cat "$SUB_OUT" >&2
	fi
	if ! grep -q '"dir":"east"' "$SUB_OUT"; then
		fail "node_presel event missing dir=east"
	fi
	if ! grep -q '"ratio":0.7500' "$SUB_OUT"; then
		fail "node_presel event never showed ratio=0.7500 after 'node -o 0.75'"
	fi
	"$SHALEC_BIN" node -i ~east || fail "node -i ~east (cancel presel) failed"

	"$SHALEC_BIN" scratchpad list-profiles || fail "scratchpad list-profiles failed"

	"$SHALEC_BIN" node -t floating || fail "node -t floating (geometry) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x0=$1; y0=$2; w0=$3; h0=$4

	"$SHALEC_BIN" node -v 15 20 || fail "node -v 15 20 (move) failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	x1=$1; y1=$2; w1=$3; h1=$4
	[ "$x1" -eq "$((x0 + 15))" ] || fail "node -v move: expected x=$((x0 + 15)), got x=$x1"
	[ "$y1" -eq "$((y0 + 20))" ] || fail "node -v move: expected y=$((y0 + 20)), got y=$y1"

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

		i=0
		while ! grep -q mapped "$CLIENT_LOG2" 2>/dev/null; do
			i=$((i + 1))
			if [ "$i" -gt 50 ]; then
				fail "second headless_client never reported mapped"
				cat "$CLIENT_LOG2" >&2
				break
			fi
			sleep 0.1
		done

		"$SHALEC_BIN" node -r 0.3 || fail "node -r 0.3 failed"
		out=$("$SHALEC_BIN" query -T)
		case "$out" in
			*'"split_ratio":0.3000'*) ;;
			*) fail "node -r 0.3 expected parent split_ratio 0.3000 in query -T, got '$out'" ;;
		esac

		kill "$CLIENT_PID2" 2>/dev/null
		CLIENT_PID2=""
	fi

	kill "$CLIENT_PID" 2>/dev/null
	CLIENT_PID=""
else
	echo "skipping mapped-window checks: no headless_client binary" >&2
fi
