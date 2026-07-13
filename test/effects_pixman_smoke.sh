#!/bin/sh
set -u

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

FAILURES=0

. "$SCRIPT_DIR/contract/lib.sh"

export XDG_RUNTIME_DIR="$(mktemp -d)"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALE_LOG="$XDG_RUNTIME_DIR/shale.log"
CLIENT_LOG="$XDG_RUNTIME_DIR/client.log"

SHALE_PID=""
CLIENT_PID=""

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	rm -rf "$XDG_RUNTIME_DIR"
}
trap cleanup EXIT INT TERM

WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" >"$SHALE_LOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$SOCKET" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		fail "shale never created $SOCKET"
		cat "$SHALE_LOG" >&2
		exit 1
	fi
	sleep 0.1
done

"$SHALEC_BIN" config opacity.default 0.75 || fail "config opacity.default failed"
"$SHALEC_BIN" config corner.radius 8 || fail "config corner.radius failed"
"$SHALEC_BIN" config blur.enabled true || fail "config blur.enabled failed"
"$SHALEC_BIN" config blur.strength 5 || fail "config blur.strength failed"
"$SHALEC_BIN" config shadow.enabled true || fail "config shadow.enabled failed"
"$SHALEC_BIN" config shadow.radius 12 || fail "config shadow.radius failed"
"$SHALEC_BIN" config shadow.opacity 0.45 || fail "config shadow.opacity failed"
"$SHALEC_BIN" config shadow.offset "4,6" || fail "config shadow.offset failed"
"$SHALEC_BIN" config animation.window_open 100 || fail "config animation.window_open failed"
"$SHALEC_BIN" config animation.window_close 110 || fail "config animation.window_close failed"
"$SHALEC_BIN" config animation.move 120 || fail "config animation.move failed"
"$SHALEC_BIN" config animation.resize 130 || fail "config animation.resize failed"
"$SHALEC_BIN" config animation.workspace 140 || fail "config animation.workspace failed"
"$SHALEC_BIN" rule -a PixmanEffectProbe opacity=0.65 corner=10 blur=on ||
	fail "rule -a PixmanEffectProbe effects failed"

SHALE_HEADLESS_APP_ID=PixmanEffectProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "PixmanEffectProbe never appeared in query -N"
		break
	fi
	sleep 0.1
done

tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"effects":{"opacity":0.6500,"corner":10,"blur":true,"shadow":{"enabled":true,"radius":12,"opacity":0.4500,"offset":{"x":4,"y":6}},"animation":{"window_open":100,"window_close":110,"move":120,"resize":130,"workspace":140}}'*'"app_id":"PixmanEffectProbe"'*) ;;
	*) fail "query -T expected effective Pixman effect metadata, got '$tree'" ;;
esac

i=0
effects=$("$SHALEC_BIN" query --effects)
while ! printf '%s\n' "$effects" | grep -q '"last_buffers":[1-9]'; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "query --effects never reported visible scene buffers, got '$effects'"
		break
	fi
	sleep 0.1
	effects=$("$SHALEC_BIN" query --effects)
done

case "$effects" in
	*'"renderer":"pixman"'*'"software":true'*'"effect_frame_requests":'*'"name":"opacity"'*'"runs":'*'"invalidations":'*'"enabled":true'*'"default":0.7500'*'"name":"corner"'*'"visual":"shader-pending"'*'"radius":8'*'"name":"blur"'*'"runs":'*'"excluded":'*'"invalidations":'*'"enabled":true'*'"strength":5'*'"name":"shadow"'*'"runs":'*'"invalidations":'*'"enabled":true'*'"visual":"rect"'*'"radius":12'*'"opacity":0.4500'*'"offset":{"x":4,"y":6}'*'"name":"animation"'*'"runs":'*'"skips":'*'"dirty":'*'"clean":'*'"invalidations":'*'"enabled":true'*'"window_open":100'*'"window_close":110'*'"move":120'*'"resize":130'*'"workspace":140'*) ;;
	*) fail "query --effects expected Pixman software effect metadata, got '$effects'" ;;
esac

effect_frame_requests=$(printf '%s\n' "$effects" | sed -n 's/.*"effect_frame_requests":\([0-9][0-9]*\).*/\1/p')
opacity_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"opacity","runs":\([0-9][0-9]*\).*/\1/p')
blur_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"blur","runs":\([0-9][0-9]*\).*/\1/p')
shadow_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"shadow","runs":\([0-9][0-9]*\).*/\1/p')
animation_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"animation","runs":\([0-9][0-9]*\).*/\1/p')
animation_dirty=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"animation","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":\([0-9][0-9]*\).*/\1/p')
opacity_invalidations=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"opacity","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":[0-9][0-9]*,"clean":[0-9][0-9]*,"invalidations":\([0-9][0-9]*\).*/\1/p')
animation_invalidations=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"animation","runs":[0-9][0-9]*,"skips":[0-9][0-9]*,"dirty":[0-9][0-9]*,"clean":[0-9][0-9]*,"invalidations":\([0-9][0-9]*\).*/\1/p')
corner_damage_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"corner"[^}]*"damage_runs":\([0-9][0-9]*\).*/\1/p')
blur_damage_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"blur"[^}]*"damage_runs":\([0-9][0-9]*\).*/\1/p')
shadow_damage_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"shadow".*"offset":{"x":[0-9-]*,"y":[0-9-]*},"damage_runs":\([0-9][0-9]*\).*/\1/p')
animation_damage_runs=$(printf '%s\n' "$effects" | sed -n 's/.*"name":"animation"[^}]*"damage_runs":\([0-9][0-9]*\).*/\1/p')
[ -n "$effect_frame_requests" ] && [ "$effect_frame_requests" -gt 0 ] ||
	fail "effect frame requests should increase in Pixman smoke, got '$effects'"
[ -n "$opacity_runs" ] && [ "$opacity_runs" -gt 0 ] ||
	fail "opacity runs should increase in Pixman smoke, got '$effects'"
[ -n "$blur_runs" ] && [ "$blur_runs" -gt 0 ] ||
	fail "blur runs should increase in Pixman smoke, got '$effects'"
[ -n "$shadow_runs" ] && [ "$shadow_runs" -gt 0 ] ||
	fail "shadow runs should increase in Pixman smoke, got '$effects'"
[ -n "$animation_runs" ] && [ "$animation_runs" -gt 0 ] ||
	fail "animation runs should increase in Pixman smoke, got '$effects'"
[ -n "$animation_dirty" ] && [ "$animation_dirty" -gt 0 ] ||
	fail "animation dirty counter should increase in Pixman smoke, got '$effects'"
[ -n "$opacity_invalidations" ] && [ "$opacity_invalidations" -gt 0 ] ||
	fail "opacity invalidations should increase in Pixman smoke, got '$effects'"
[ -n "$animation_invalidations" ] && [ "$animation_invalidations" -gt 0 ] ||
	fail "animation invalidations should increase in Pixman smoke, got '$effects'"
[ -n "$corner_damage_runs" ] && [ "$corner_damage_runs" -gt 0 ] ||
	fail "corner damage runs should increase in Pixman smoke, got '$effects'"
[ -n "$blur_damage_runs" ] && [ "$blur_damage_runs" -gt 0 ] ||
	fail "blur damage runs should increase in Pixman smoke, got '$effects'"
[ -n "$shadow_damage_runs" ] && [ "$shadow_damage_runs" -gt 0 ] ||
	fail "shadow damage runs should increase in Pixman smoke, got '$effects'"
[ -n "$animation_damage_runs" ] && [ "$animation_damage_runs" -gt 0 ] ||
	fail "animation damage runs should increase in Pixman smoke, got '$effects'"

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "effects_pixman_smoke: all checks passed"
exit 0
