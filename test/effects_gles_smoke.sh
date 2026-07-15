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

WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 \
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
"$SHALEC_BIN" rule -a GlesEffectProbe opacity=0.65 corner=10 blur=on ||
	fail "rule -a GlesEffectProbe effects failed"

SHALE_HEADLESS_APP_ID=GlesEffectProbe "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
CLIENT_PID=$!
wait_for_mapped_client "$CLIENT_LOG"

i=0
while [ "$("$SHALEC_BIN" query -N 2>/dev/null | wc -l)" -lt 1 ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ]; then
		fail "GlesEffectProbe never appeared in query -N"
		break
	fi
	sleep 0.1
done

tree=$("$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"effects":{"opacity":0.6500,"corner":10,"blur":true,"shadow":{"enabled":true,"radius":12,"opacity":0.4500,"offset":{"x":4,"y":6}},"animation":{"window_open":100,"window_close":110,"move":120,"resize":130,"workspace":140}}'*'"app_id":"GlesEffectProbe"'*) ;;
	*) fail "query -T expected effective GLES effect metadata, got '$tree'" ;;
esac

effects=$("$SHALEC_BIN" query --effects)
case "$effects" in
	*'"version":2'*'"type":"effects"'*'"renderer":"gles2"'*'"scenefx_version":"0.5.0"'*'"opacity":{"enabled":true,"default":0.7500}'*'"blur":{"enabled":true,"strength":5,"exclude":"","excluded":0}'*'"corner":{"configured_radius":8,"visual":"scenefx"}'*'"shadow":{"enabled":true,"radius":12,"opacity":0.4500,"offset":[4,6]}'*'"animation":{"enabled":true,"window_open":100,"window_close":110,"move":120,"resize":130,"workspace":140}'*) ;;
	*) fail "query --effects expected SceneFX/GLES effect metadata, got '$effects'" ;;
esac

"$SHALEC_BIN" wm -q || fail "wm -q failed"

if [ "$FAILURES" -gt 0 ]; then
	echo "$FAILURES failure(s)" >&2
	exit 1
fi
echo "effects_gles_smoke: all checks passed"
exit 0
