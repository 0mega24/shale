# rule subject: add/list/remove plus map-time state=scratch application.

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

node_count() {
	out=$("$SHALEC_BIN" query -N)
	if [ -z "$out" ]; then
		printf '0\n'
	else
		printf '%s\n' "$out" | grep -c '^0x'
	fi
}

wait_for_node_count() {
	want=$1
	i=0
	while [ "$i" -lt 50 ]; do
		got=$(node_count)
		[ "$got" -eq "$want" ] && return
		i=$((i + 1))
		sleep 0.1
	done
	current=$("$SHALEC_BIN" query -N)
	fail "query -N expected $want nodes, got $got: '$current'"
}

stop_rule_client() {
	[ -n "$CLIENT_PID" ] || return
	kill "$CLIENT_PID" 2>/dev/null || true
	i=0
	while kill -0 "$CLIENT_PID" 2>/dev/null && [ "$i" -lt 20 ]; do
		i=$((i + 1))
		sleep 0.1
	done
	if kill -0 "$CLIENT_PID" 2>/dev/null; then
		kill -9 "$CLIENT_PID" 2>/dev/null || true
	fi
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
}

"$SHALEC_BIN" rule -a Firefox state=floating || fail "rule -a failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) ;;
	*) fail "rule -l expected to contain 'Firefox', got '$out'" ;;
esac
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after 'rule -r all' expected empty, got '$out'"

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=shale-scratch "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	got=$(node_count)
	[ "$got" -gt "$base_nodes" ] ||
		fail "shale-scratch app_id without a rule should tile normally; node count stayed $got"
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi

"$SHALEC_BIN" rule -a FloatProbe state=floating || fail "rule -a FloatProbe state=floating failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=FloatProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	i=0
	while [ "$i" -lt 50 ]; do
		out=$("$SHALEC_BIN" query -T -n focused)
		case "$out" in
			*'"state":"floating"'*'"app_id":"FloatProbe"'*) break ;;
		esac
		i=$((i + 1))
		sleep 0.1
	done
	case "$out" in
		*'"state":"floating"'*'"app_id":"FloatProbe"'*) ;;
		*) fail "state=floating rule should map FloatProbe as floating, got '$out'" ;;
	esac
	set -- $(rect_of "$out")
	[ "$3" -eq 640 ] || fail "state=floating rule expected default width 640, got '$out'"
	[ "$4" -eq 432 ] || fail "state=floating rule expected default height 432, got '$out'"
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after state=floating application failed"

"$SHALEC_BIN" rule -a FullProbe state=fullscreen || fail "rule -a FullProbe state=fullscreen failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=FullProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"state":"fullscreen"'*'"app_id":"FullProbe"'*) ;;
		*) fail "state=fullscreen rule should map FullProbe as fullscreen, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after state=fullscreen application failed"

"$SHALEC_BIN" rule -a LayerProbe layer=above || fail "rule -a LayerProbe layer=above failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=LayerProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"layer":"above"'*'"app_id":"LayerProbe"'*) ;;
		*) fail "layer=above rule should map LayerProbe on above layer, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after layer application failed"

"$SHALEC_BIN" rule -a FlagProbe locked=on marked=on || fail "rule -a FlagProbe locked=on marked=on failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=FlagProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"flags":['*'"locked"'*'"marked"'*'"app_id":"FlagProbe"'*) ;;
		*) fail "locked=on marked=on rule should set FlagProbe flags, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after flag application failed"

"$SHALEC_BIN" rule -a BorderProbe border=off || fail "rule -a BorderProbe border=off failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=BorderProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"flags":['*'"borderless"'*'"app_id":"BorderProbe"'*) ;;
		*) fail "border=off rule should set BorderProbe borderless, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after border application failed"

"$SHALEC_BIN" rule -a CenterProbe state=floating center=on || fail "rule -a CenterProbe state=floating center=on failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	center_base_nodes=$(node_count)
	"$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	SHALE_HEADLESS_APP_ID=CenterProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	out=$("$SHALEC_BIN" query -T -n focused)
	set -- $(rect_of "$out")
	[ $((2 * $1 + $3)) -eq 1280 ] || fail "center=on floating rule expected horizontally centered rectangle, got '$out'"
	[ $((2 * $2 + $4)) -eq 720 ] || fail "center=on floating rule expected vertically centered rectangle, got '$out'"
	stop_rule_client
	[ -n "$CLIENT_PID2" ] && kill "$CLIENT_PID2" 2>/dev/null || true
	wait "$CLIENT_PID2" 2>/dev/null || true
	CLIENT_PID2=""
	wait_for_node_count "$center_base_nodes"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after center application failed"

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$SHALEC_BIN" config opacity.default 0.6 || fail "config opacity.default 0.6 failed"
	"$SHALEC_BIN" config corner.radius 9 || fail "config corner.radius 9 failed"
	"$SHALEC_BIN" config shadow.enabled true || fail "config shadow.enabled true failed"
	"$SHALEC_BIN" config shadow.radius 10 || fail "config shadow.radius 10 failed"
	"$SHALEC_BIN" config shadow.opacity 0.4 || fail "config shadow.opacity 0.4 failed"
	"$SHALEC_BIN" config shadow.offset "3,5" || fail "config shadow.offset 3,5 failed"
	base_nodes=$(node_count)
	before_effects=$("$SHALEC_BIN" query --effects)
	SHALE_HEADLESS_APP_ID=DefaultOpacityProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.6000,"corner":9,"blur":false,"shadow":{"enabled":true,"radius":10,"opacity":0.4000,"offset":{"x":3,"y":5}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"DefaultOpacityProbe"'*) ;;
		*) fail "opacity.default/corner.radius/shadow config should set effective effects for clients without rule overrides, got '$out'" ;;
	esac
	after_effects=$("$SHALEC_BIN" query --effects)
	before_shadow_dirty=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"shadow","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	after_shadow_dirty=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"shadow","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_shadow_dirty" ] && [ -n "$after_shadow_dirty" ] && [ "$after_shadow_dirty" -gt "$before_shadow_dirty" ] ||
		fail "shadow dirty counter should increase for mapped shadow-enabled client; before='$before_effects' after='$after_effects'"
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" config opacity.default 1.0 || fail "config opacity.default restore failed"
	"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius restore failed"
	"$SHALEC_BIN" config shadow.enabled false || fail "config shadow.enabled restore failed"
	"$SHALEC_BIN" config shadow.radius 0 || fail "config shadow.radius restore failed"
	"$SHALEC_BIN" config shadow.opacity 0 || fail "config shadow.opacity restore failed"
	"$SHALEC_BIN" config shadow.offset "0,0" || fail "config shadow.offset restore failed"
fi

"$SHALEC_BIN" rule -a EffectProbe opacity=0.8 corner=6 blur=on || fail "rule -a EffectProbe effects failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$SHALEC_BIN" config opacity.default 0.6 || fail "config opacity.default 0.6 before effect rule failed"
	"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before effect rule failed"
	base_nodes=$(node_count)
	before_effects=$("$SHALEC_BIN" query --effects)
	SHALE_HEADLESS_APP_ID=EffectProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.8000,"corner":6,"blur":true,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"EffectProbe"'*) ;;
		*) fail "effect rule should set opacity/corner/blur metadata, got '$out'" ;;
	esac
	after_effects=$("$SHALEC_BIN" query --effects)
	before_runs=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"opacity","runs":\([0-9][0-9]*\).*/\1/p')
	after_runs=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"opacity","runs":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_runs" ] && [ -n "$after_runs" ] && [ "$after_runs" -gt "$before_runs" ] ||
		fail "opacity effect pass should run for opacity=0.8 rule; before='$before_effects' after='$after_effects'"
	before_opacity_dirty=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"opacity","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	after_opacity_dirty=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"opacity","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_opacity_dirty" ] && [ -n "$after_opacity_dirty" ] && [ "$after_opacity_dirty" -gt "$before_opacity_dirty" ] ||
		fail "opacity dirty counter should increase for new opacity rule client; before='$before_effects' after='$after_effects'"
	before_corner_dirty=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"corner","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	after_corner_dirty=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"corner","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_corner_dirty" ] && [ -n "$after_corner_dirty" ] && [ "$after_corner_dirty" -gt "$before_corner_dirty" ] ||
		fail "corner dirty counter should increase for new corner rule client; before='$before_effects' after='$after_effects'"
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" config opacity.default 1.0 || fail "config opacity.default restore after effect rule failed"
	"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled restore after effect rule failed"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after effect metadata application failed"

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$SHALEC_BIN" rule -a NoBlur blur=on || fail "rule -a NoBlur blur=on failed"
	"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before blur exclude failed"
	"$SHALEC_BIN" config blur.exclude "app_id=NoBlur" || fail "config blur.exclude before blur exclude failed"
	base_nodes=$(node_count)
	before_effects=$("$SHALEC_BIN" query --effects)
	SHALE_HEADLESS_APP_ID=NoBlur "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,'*'"app_id":"NoBlur"'*) ;;
		*) fail "blur.exclude app_id=NoBlur should suppress matching blur=on rule, got '$out'" ;;
	esac
	after_effects=$("$SHALEC_BIN" query --effects)
	before_blur_excluded=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"blur","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"excluded":\([0-9][0-9]*\).*/\1/p')
	after_blur_excluded=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"blur","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"excluded":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_blur_excluded" ] && [ -n "$after_blur_excluded" ] && [ "$after_blur_excluded" -gt "$before_blur_excluded" ] ||
		fail "blur.exclude should increase blur excluded counter; before='$before_effects' after='$after_effects'"
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled restore after blur exclude failed"
	"$SHALEC_BIN" config blur.exclude "" || fail "config blur.exclude restore after blur exclude failed"
	"$SHALEC_BIN" rule -r all || fail "rule -r all after blur exclude failed"
fi

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=LiveEffectProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "live effect probe should start with default effects, got '$out'" ;;
	esac
	before_effects=$("$SHALEC_BIN" query --effects)
	"$SHALEC_BIN" rule -a LiveEffectProbe opacity=0.7 corner=5 blur=on ||
		fail "rule -a LiveEffectProbe live effects failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.7000,"corner":5,"blur":false,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "blur.enabled=false should suppress live blur rule metadata, got '$out'" ;;
	esac
	"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before live reapply failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.7000,"corner":5,"blur":true,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "effect rule add should update already-mapped client metadata when blur is enabled, got '$out'" ;;
	esac
	after_effects=$("$SHALEC_BIN" query --effects)
	before_opacity_dirty=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"opacity","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	after_opacity_dirty=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"opacity","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_opacity_dirty" ] && [ -n "$after_opacity_dirty" ] && [ "$after_opacity_dirty" -gt "$before_opacity_dirty" ] ||
		fail "live rule reapply should dirty opacity metadata; before='$before_effects' after='$after_effects'"
	before_blur_dirty=$(printf '%s\n' "$before_effects" | sed -n 's/.*"name":"blur","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"excluded":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	after_blur_dirty=$(printf '%s\n' "$after_effects" | sed -n 's/.*"name":"blur","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"excluded":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
	[ -n "$before_blur_dirty" ] && [ -n "$after_blur_dirty" ] && [ "$after_blur_dirty" -gt "$before_blur_dirty" ] ||
		fail "live rule reapply should dirty blur metadata; before='$before_effects' after='$after_effects'"
	"$SHALEC_BIN" rule -r all || fail "rule -r all after live effect reapply failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "effect rule removal should restore already-mapped client defaults, got '$out'" ;;
	esac
	"$SHALEC_BIN" config blur.enabled false || fail "config blur.enabled restore after live reapply failed"
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi

"$SHALEC_BIN" rule -a SquareProbe corner=0 || fail "rule -a SquareProbe corner=0 failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$SHALEC_BIN" config corner.radius 9 || fail "config corner.radius 9 before square rule failed"
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=SquareProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"shadow":{"enabled":false,"radius":0,"opacity":0.0000,"offset":{"x":0,"y":0}},"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0}}'*'"app_id":"SquareProbe"'*) ;;
		*) fail "corner=0 rule should override nonzero corner.radius, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius restore after square rule failed"
fi
"$SHALEC_BIN" rule -r all || fail "rule -r all after square effect override failed"

"$SHALEC_BIN" monitor -a routed || fail "monitor -a routed for desktop rule failed"
"$SHALEC_BIN" rule -a DeskProbe desktop=routed || fail "rule -a DeskProbe desktop=routed failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=DeskProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"app_id":"DeskProbe"'*) fail "desktop=routed rule should keep DeskProbe off focused desktop, got '$out'" ;;
		*) ;;
	esac
	"$SHALEC_BIN" desktop -f routed || fail "desktop -f routed after desktop rule failed"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"app_id":"DeskProbe"'*) ;;
		*) fail "desktop=routed rule should place DeskProbe on routed desktop, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 after desktop rule failed"
fi
"$SHALEC_BIN" desktop -f routed || fail "desktop -f routed before desktop rule cleanup failed"
"$SHALEC_BIN" desktop -r || fail "desktop -r routed after desktop rule failed"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 after desktop rule cleanup failed"
"$SHALEC_BIN" rule -r all || fail "rule -r all after desktop application failed"

"$SHALEC_BIN" monitor -a routed-follow || fail "monitor -a routed-follow for follow rule failed"
"$SHALEC_BIN" rule -a FollowProbe desktop=routed-follow follow=on \
	|| fail "rule -a FollowProbe desktop=routed-follow follow=on failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=FollowProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"app_id":"FollowProbe"'*) ;;
		*) fail "follow=on desktop rule should focus routed-follow with FollowProbe, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 after follow rule failed"
fi
"$SHALEC_BIN" desktop -f routed-follow || fail "desktop -f routed-follow before follow cleanup failed"
"$SHALEC_BIN" desktop -r || fail "desktop -r routed-follow after follow rule failed"
"$SHALEC_BIN" desktop -f phase3 || fail "desktop -f phase3 after follow cleanup failed"
"$SHALEC_BIN" rule -r all || fail "rule -r all after follow application failed"

# Option combinations: rule storage round-trips whatever option string it's
# given, since option validation/application is Phase 5 work
# (docs/phase-audit.md). Exercise the full documented option set at once.
"$SHALEC_BIN" rule -a "Alacritty:main:Term" desktop=web monitor=DP-1 \
	state=floating layer=above follow=on sticky=off hidden=off border=on \
	center=on opacity=0.8 corner=6 blur=on \
	|| fail "rule -a with the full documented option set failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*"Alacritty:main:Term"*"desktop=web"*"monitor=DP-1"*"state=floating"*"layer=above"*"follow=on"*"sticky=off"*"hidden=off"*"border=on"*"center=on"*"opacity=0.8"*"corner=6"*"blur=on"*) ;;
	*) fail "rule -l expected the full option set to round-trip, got '$out'" ;;
esac

"$SHALEC_BIN" rule -a Firefox state=scratch || fail "rule -a Firefox state=scratch failed"
rules_out=$("$SHALEC_BIN" rule -l)
case "$rules_out" in
	*state=scratch*) ;;
	*) fail "rule -l expected 'state=scratch' to round-trip, got '$rules_out'" ;;
esac

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=Firefox "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	got=$(node_count)
	[ "$got" -eq "$base_nodes" ] ||
		fail "state=scratch rule should keep Firefox out of query -N; expected $base_nodes nodes, got $got"
	"$SHALEC_BIN" scratchpad toggle || fail "scratchpad toggle should show captured Firefox scratchpad"
	"$SHALEC_BIN" scratchpad promote || fail "scratchpad promote should promote focused Firefox scratchpad"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T)
	case "$out" in
		*'"flags":['*'"locked"'*'"app_id":"Firefox"'*) ;;
		*) fail "promoted scratchpad should be a locked managed Firefox node, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
fi

idx=$(printf '%s\n' "$rules_out" | sed -n 's/^\([0-9][0-9]*\): Firefox .*/\1/p')
[ -n "$idx" ] || fail "could not parse the index of the just-added Firefox rule from '$rules_out'"
"$SHALEC_BIN" rule -r "$idx" || fail "rule -r $idx (remove by index) failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) fail "rule -l still shows the removed Firefox rule, got '$out'" ;;
	*Alacritty*) ;;
	*) fail "rule -l expected the remaining Alacritty rule, got '$out'" ;;
esac

"$SHALEC_BIN" rule -r all || fail "rule -r all (final cleanup) failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after final cleanup expected empty, got '$out'"
