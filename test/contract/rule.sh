# rule subject: add/list/remove plus map-time state=scratch application.

node_count() {
	out=$("$SHALEC_BIN" query -N)
	if [ -z "$out" ]; then
		printf '0\n'
	else
		printf '%s\n' "$out" | grep -c '^0x'
	fi
}

node_count_is() {
	[ "$(node_count)" -eq "$1" ]
}

node_count_above() {
	[ "$(node_count)" -gt "$1" ]
}

wait_for_node_count() {
	wait_until "query -N expected $1 nodes" 5 node_count_is "$1" ||
		"$SHALEC_BIN" query -N >&2
}

stop_rule_client() {
	[ -n "$CLIENT_PID" ] || return
	kill "$CLIENT_PID" 2>/dev/null || true
	wait_until "rule client did not exit after SIGTERM" 5 pid_gone "$CLIENT_PID" ||
		kill -9 "$CLIENT_PID" 2>/dev/null
	wait "$CLIENT_PID" 2>/dev/null || true
	CLIENT_PID=""
}

"$SHALEC_BIN" rule -a Firefox state=floating || fail "rule -a failed"
out=$("$SHALEC_BIN" rule -l)
case "$out" in
	*Firefox*) ;;
	*) fail "rule -l expected to contain 'Firefox', got '$out'" ;;
esac
rules=$out
# An index over 32 bits is no rule; its low half was (shale-sm2t).
EXPECT_FAIL_CONTAINS="no such rule" expect_fail "rule -r over 32 bits" \
	"$SHALEC_BIN" rule -r "$((${rules%%:*} + 4294967296))"
[ "$("$SHALEC_BIN" rule -l)" = "$rules" ] || fail "an index over 32 bits removed a rule"
"$SHALEC_BIN" rule -r all || fail "rule -r all failed"
out=$("$SHALEC_BIN" rule -l)
[ -z "$out" ] || fail "rule -l after 'rule -r all' expected empty, got '$out'"

if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=shale-scratch "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_until "shale-scratch client never reached the tree" 5 node_count_above "$base_nodes"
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
	float_probe_floating() {
		"$SHALEC_BIN" query -T -n focused | grep -q '"state":"floating".*"app_id":"FloatProbe"'
	}
	wait_until "state=floating rule should map FloatProbe as floating" 5 float_probe_floating
	out=$("$SHALEC_BIN" query -T -n focused)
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
	wait_until "CenterProbe never became focused" 5 focused_has '"app_id":"CenterProbe"'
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
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=DefaultOpacityProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.6000,"corner":9,"blur":false,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"DefaultOpacityProbe"'*) ;;
		*) fail "opacity.default/corner.radius config should set effective effects for clients without rule overrides, got '$out'" ;;
	esac
	stop_rule_client
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" config opacity.default 1.0 || fail "config opacity.default restore failed"
	"$SHALEC_BIN" config corner.radius 0 || fail "config corner.radius restore failed"
fi

"$SHALEC_BIN" rule -a EffectProbe opacity=0.8 corner=6 blur=on || fail "rule -a EffectProbe effects failed"
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	"$SHALEC_BIN" config opacity.default 0.6 || fail "config opacity.default 0.6 before effect rule failed"
	"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before effect rule failed"
	base_nodes=$(node_count)
	SHALE_HEADLESS_APP_ID=EffectProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.8000,"corner":6,"blur":true,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"EffectProbe"'*) ;;
		*) fail "effect rule should set opacity/corner/blur metadata, got '$out'" ;;
	esac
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
	SHALE_HEADLESS_APP_ID=NoBlur "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	wait_for_node_count $((base_nodes + 1))
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,'*'"app_id":"NoBlur"'*) ;;
		*) fail "blur.exclude app_id=NoBlur should suppress matching blur=on rule, got '$out'" ;;
	esac
	out=$("$SHALEC_BIN" query --effects)
	case "$out" in
		*'"blur":{"enabled":true,"strength":10,"exclude":"app_id=NoBlur","excluded":1}'*) ;;
		*) fail "query --effects should report one currently blur-excluded window, got '$out'" ;;
	esac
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
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "live effect probe should start with default effects, got '$out'" ;;
	esac
	"$SHALEC_BIN" rule -a LiveEffectProbe opacity=0.7 corner=5 blur=on ||
		fail "rule -a LiveEffectProbe live effects failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.7000,"corner":5,"blur":false,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "blur.enabled=false should suppress live blur rule metadata, got '$out'" ;;
	esac
	"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled true before live reapply failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":0.7000,"corner":5,"blur":true,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"LiveEffectProbe"'*) ;;
		*) fail "effect rule add should update already-mapped client metadata when blur is enabled, got '$out'" ;;
	esac
	"$SHALEC_BIN" rule -r all || fail "rule -r all after live effect reapply failed"
	out=$("$SHALEC_BIN" query -T -n focused)
	case "$out" in
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"LiveEffectProbe"'*) ;;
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
		*'"effects":{"opacity":1.0000,"corner":0,"blur":false,"animation":{"window_open":0,"window_close":0,"move":0,"resize":0,"workspace":0,"profile":"default"}}'*'"app_id":"SquareProbe"'*) ;;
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
# given, since option validation/application is Phase 5 work.
# Exercise the full documented option set at once.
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
	"$SHALEC_BIN" scratchpad demote || fail "scratchpad demote should return focused Firefox to the scratchpad"
	wait_for_node_count "$base_nodes"
	"$SHALEC_BIN" scratchpad toggle firefox || fail "scratchpad toggle should match the Firefox profile case-insensitively"
	"$SHALEC_BIN" scratchpad move || fail "scratchpad move should promote the visible Firefox scratchpad"
	wait_for_node_count $((base_nodes + 1))
	"$SHALEC_BIN" scratchpad move || fail "scratchpad move should demote the tiled Firefox window"
	wait_for_node_count "$base_nodes"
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

# rule -l must list every rule, even when the whole list is longer than 4096 bytes.
bulk_pad=$(printf 'x%.0s' $(seq 1 190))
for i in $(seq 1 40); do
	"$SHALEC_BIN" rule -a "$(printf 'Bulk%02d%s' "$i" "$bulk_pad")" state=floating ||
		fail "rule -a bulk rule $i failed"
done
bulk_out=$("$SHALEC_BIN" rule -l)
[ "$(printf '%s\n' "$bulk_out" | grep -c ': Bulk')" -eq 40 ] ||
	fail "rule -l expected all 40 bulk rules, got $(printf '%s\n' "$bulk_out" | grep -c ': Bulk')"
"$SHALEC_BIN" rule -r all || fail "rule -r all after bulk rule list failed"
