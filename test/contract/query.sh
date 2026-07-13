# query subject: read-only introspection with no windows mapped yet.

out=$("$SHALEC_BIN" query -T)
[ "$out" = "null" ] || fail "query -T with no windows expected 'null', got '$out'"

out=$("$SHALEC_BIN" query -D)
[ "$out" = "Desktop" ] || fail "query -D expected default desktop 'Desktop', got '$out'"

out=$("$SHALEC_BIN" query -M)
[ "$out" = "Monitor" ] || fail "query -M expected default monitor 'Monitor', got '$out'"

out=$("$SHALEC_BIN" query -H)
case "$out" in
	"[]"*) ;;
	*) fail "query -H expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query -S)
case "$out" in
	"[]"*) ;;
	*) fail "query -S expected JSON array, got '$out'" ;;
esac

out=$("$SHALEC_BIN" query --effects)
case "$out" in
	*'"name":"scene"'*'"renderer":"pixman"'*'"software":true'*'"frames":'*'"commits":'*'"failures":'*'"timer_samples":'*'"last_render_ns":'*'"avg_render_ns":'*'"last_buffers":'*'"avg_buffers":'*'"max_buffers":'*'"damage_frames":'*'"empty_damage_frames":'*'"last_damage_rects":'*'"max_damage_rects":'*'"output_damage_events":'*'"output_needs_frame_events":'*'"effect_frame_requests":'*'"name":"opacity"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":'*'"default":'*'"name":"corner"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"visual":"shader-pending"'*'"radius":'*'"name":"blur"'*'"runs":'*'"skips":'*'"excluded":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":'*'"strength":'*'"exclude":'*'"name":"shadow"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":'*'"visual":"rect"'*'"radius":'*'"opacity":'*'"offset":'*'"name":"animation"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":'*'"window_open":'*'"window_close":'*'"move":'*'"resize":'*'"workspace":'*) ;;
	*) fail "query --effects expected scene render instrumentation, got '$out'" ;;
esac

"$SHALEC_BIN" config opacity.default 0.75 || fail "config opacity.default 0.75 before query effects failed"
"$SHALEC_BIN" config corner.radius 8 || fail "config corner.radius 8 before query effects failed"
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before query effects failed"
"$SHALEC_BIN" config blur.strength 5 || fail "config blur.strength 5 before query effects failed"
"$SHALEC_BIN" config blur.exclude "app_id=NoBlur" || fail "config blur.exclude before query effects failed"
"$SHALEC_BIN" config shadow.enabled true || fail "config shadow.enabled true before query effects failed"
"$SHALEC_BIN" config shadow.radius 12 || fail "config shadow.radius 12 before query effects failed"
"$SHALEC_BIN" config shadow.opacity 0.45 || fail "config shadow.opacity 0.45 before query effects failed"
"$SHALEC_BIN" config shadow.offset "4,6" || fail "config shadow.offset 4,6 before query effects failed"
"$SHALEC_BIN" config animation.window_open 100 || fail "config animation.window_open 100 before query effects failed"
"$SHALEC_BIN" config animation.window_close 110 || fail "config animation.window_close 110 before query effects failed"
"$SHALEC_BIN" config animation.move 120 || fail "config animation.move 120 before query effects failed"
"$SHALEC_BIN" config animation.resize 130 || fail "config animation.resize 130 before query effects failed"
"$SHALEC_BIN" config animation.workspace 140 || fail "config animation.workspace 140 before query effects failed"
out=$("$SHALEC_BIN" query --effects)
case "$out" in
	*'"name":"opacity"'*'"enabled":true'*'"default":0.7500'*'"name":"corner"'*'"visual":"shader-pending"'*'"radius":8'*'"name":"blur"'*'"invalidations":'*'"enabled":true'*'"strength":5'*'"exclude":"app_id=NoBlur"'*'"name":"shadow"'*'"invalidations":'*'"enabled":true'*'"visual":"rect"'*'"radius":12'*'"opacity":0.4500'*'"offset":{"x":4,"y":6}'*'"name":"animation"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":true'*'"window_open":100'*'"window_close":110'*'"move":120'*'"resize":130'*'"workspace":140'*) ;;
	*) fail "query --effects should report configured effect metadata, got '$out'" ;;
esac
"$SHALEC_BIN" config opacity.default 1.0 || fail "config opacity.default restore after query effects failed"
"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius restore after query effects failed"
"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled restore after query effects failed"
"$SHALEC_BIN" config blur.strength 0 || fail "config blur.strength restore after query effects failed"
"$SHALEC_BIN" config blur.exclude "" || fail "config blur.exclude restore after query effects failed"
"$SHALEC_BIN" config shadow.enabled false || fail "config shadow.enabled restore after query effects failed"
"$SHALEC_BIN" config shadow.radius 0 || fail "config shadow.radius restore after query effects failed"
"$SHALEC_BIN" config shadow.opacity 0 || fail "config shadow.opacity restore after query effects failed"
"$SHALEC_BIN" config shadow.offset "0,0" || fail "config shadow.offset restore after query effects failed"
"$SHALEC_BIN" config animation.window_open 0 || fail "config animation.window_open restore after query effects failed"
"$SHALEC_BIN" config animation.window_close 0 || fail "config animation.window_close restore after query effects failed"
"$SHALEC_BIN" config animation.move 0 || fail "config animation.move restore after query effects failed"
"$SHALEC_BIN" config animation.resize 0 || fail "config animation.resize restore after query effects failed"
"$SHALEC_BIN" config animation.workspace 0 || fail "config animation.workspace restore after query effects failed"

# Selector-scope combinations narrow output when the selected scope exists.
out=$("$SHALEC_BIN" query -m focused -D)
[ "$out" = "Desktop" ] || fail "query -m focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -d focused -D)
[ "$out" = "Desktop" ] || fail "query -d focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -m focused -d focused -D)
[ "$out" = "Desktop" ] || fail "query -m focused -d focused -D expected Desktop, got '$out'"
out=$("$SHALEC_BIN" query -m focused -M)
[ "$out" = "Monitor" ] || fail "query -m focused -M expected Monitor, got '$out'"

EXPECT_FAIL_CONTAINS="no such monitor"
expect_fail "query -m <bogus> -N" "$SHALEC_BIN" query -m nosuchmon -N
EXPECT_FAIL_CONTAINS="no such desktop"
expect_fail "query -d <bogus> -D" "$SHALEC_BIN" query -d nosuchdesk -D
EXPECT_FAIL_CONTAINS="no such node"
expect_fail "query -n focused -T (no nodes mapped yet)" "$SHALEC_BIN" query -n focused -T
