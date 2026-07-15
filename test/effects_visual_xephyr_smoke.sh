#!/bin/sh
set -u

SHALE_BIN=${SHALE_BIN:-./build/src/shale}
SHALEC_BIN=${SHALEC_BIN:-./build/shalec/shalec}
DISPLAY_NUM=${SHALE_XEPHYR_DISPLAY:-:219}
HOST_DISPLAY=${DISPLAY:-}

[ -n "$HOST_DISPLAY" ] || {
	echo "effects_visual_xephyr_smoke: DISPLAY is not set" >&2
	exit 77
}
for tool in Xephyr xdotool import magick alacritty; do
	command -v "$tool" >/dev/null 2>&1 || {
		echo "effects_visual_xephyr_smoke: $tool is required" >&2
		exit 77
	}
done

TMPDIR=$(mktemp -d /tmp/shale-visual.XXXXXX)
RUNTIME=$TMPDIR/runtime
mkdir -p "$RUNTIME"
XLOG=$TMPDIR/xephyr.log
SLOG=$TMPDIR/shale.log
CLOG=$TMPDIR/client.log
PNG=${SHALE_VISUAL_PNG:-$TMPDIR/visual.png}

XEPHYR_PID=
SHALE_PID=
CLIENT_PID=

cleanup() {
	[ -n "$CLIENT_PID" ] && kill "$CLIENT_PID" 2>/dev/null
	[ -n "$SHALE_PID" ] && kill "$SHALE_PID" 2>/dev/null
	[ -n "$XEPHYR_PID" ] && kill "$XEPHYR_PID" 2>/dev/null
	if [ "${SHALE_VISUAL_KEEP:-0}" != "1" ]; then
		rm -rf "$TMPDIR"
	else
		echo "effects_visual_xephyr_smoke: kept $TMPDIR"
	fi
}
trap cleanup EXIT INT TERM

env DISPLAY="$HOST_DISPLAY" Xephyr "$DISPLAY_NUM" -screen 1000x700 -resizeable -noreset -ac \
	>"$XLOG" 2>&1 &
XEPHYR_PID=$!

i=0
while ! env DISPLAY="$HOST_DISPLAY" xdotool search --name "Xephyr.*$DISPLAY_NUM" >/dev/null 2>&1; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "effects_visual_xephyr_smoke: Xephyr window did not appear" >&2
		cat "$XLOG" >&2
		exit 1
	fi
	sleep 0.1
done
WIN=$(env DISPLAY="$HOST_DISPLAY" xdotool search --name "Xephyr.*$DISPLAY_NUM" | head -n 1)

env XDG_RUNTIME_DIR="$RUNTIME" DISPLAY="$DISPLAY_NUM" WLR_BACKENDS=x11 WLR_X11_OUTPUTS=1 \
	WLR_RENDERER=gles2 WLR_LIBINPUT_NO_DEVICES=1 "$SHALE_BIN" >"$SLOG" 2>&1 &
SHALE_PID=$!

i=0
while [ ! -S "$RUNTIME/shale-socket" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "effects_visual_xephyr_smoke: Shale IPC socket did not appear" >&2
		cat "$SLOG" >&2
		if grep -q 'Cannot create GLES2 renderer: no DRM FD available' "$SLOG"; then
			echo "effects_visual_xephyr_smoke: GLES renderer unavailable under this X11 backend" >&2
			exit 77
		fi
		exit 1
	fi
	sleep 0.1
done

env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" config focused_border_color "#304FFE"
env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" config normal_border_color "#D81B60"
env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" config border_width 6
env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" config corner.radius 18

WAYLAND_DISPLAY=$(sed -n 's/.*Running shale on WAYLAND_DISPLAY=\([^ ]*\).*/\1/p' "$SLOG" | tail -n 1)
[ -n "$WAYLAND_DISPLAY" ] || WAYLAND_DISPLAY=wayland-0

env XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$WAYLAND_DISPLAY" WINIT_UNIX_BACKEND=wayland \
	alacritty --class VisualProbe -e sh -c 'printf visual-check; sleep 10' >"$CLOG" 2>&1 &
CLIENT_PID=$!

i=0
while ! env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" query -T 2>/dev/null |
		grep -q 'VisualProbe\|Alacritty'; do
	i=$((i + 1))
	if [ "$i" -gt 80 ]; then
		echo "effects_visual_xephyr_smoke: VisualProbe never mapped" >&2
		cat "$CLOG" >&2
		cat "$SLOG" >&2
		exit 1
	fi
	sleep 0.1
done

sleep 0.5
env DISPLAY="$HOST_DISPLAY" import -window "$WIN" "$PNG"

identify=$(magick identify -format "%wx%h" "$PNG")
mean=$(magick "$PNG" -format "%[fx:mean]" info:)
case "$identify" in
	0x*|*x0|"") echo "effects_visual_xephyr_smoke: empty screenshot $identify" >&2; exit 1 ;;
esac
awk "BEGIN { exit !($mean > 0.01 && $mean < 0.99) }" ||
	{ echo "effects_visual_xephyr_smoke: screenshot mean looked blank: $mean" >&2; exit 1; }

tree=$(env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" query -T -n focused)
case "$tree" in
	*'"app_id":"VisualProbe"'*) ;;
	*) echo "effects_visual_xephyr_smoke: unexpected focused tree: $tree" >&2; exit 1 ;;
esac
case "$tree" in
	*'"corner":18'*) ;;
	*) echo "effects_visual_xephyr_smoke: expected corner metadata in tree: $tree" >&2; exit 1 ;;
esac

effects=$(env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" query --effects)
case "$effects" in
	*'"renderer":"gles2"'*'"corner":{"configured_radius":18,"visual":"scenefx"}'*) ;;
	*) echo "effects_visual_xephyr_smoke: unexpected effects row: $effects" >&2; exit 1 ;;
esac

if command -v grim >/dev/null 2>&1; then
	env XDG_RUNTIME_DIR="$RUNTIME" WAYLAND_DISPLAY="$WAYLAND_DISPLAY" grim "$TMPDIR/grim.png" \
		>"$TMPDIR/grim.out" 2>&1
	grim_status=$?
	if [ "$grim_status" -ne 0 ]; then
		echo "effects_visual_xephyr_smoke: grim unavailable for Shale: $(tr '\n' ' ' <"$TMPDIR/grim.out")"
	fi
fi

env XDG_RUNTIME_DIR="$RUNTIME" "$SHALEC_BIN" wm -q
echo "effects_visual_xephyr_smoke: captured $PNG ($identify, mean=$mean)"
