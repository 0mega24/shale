#!/bin/sh
# Loads the user's actual daily-drive sxhkdrc (fixtures/real_sxhkdrc, a
# verbatim copy of ~/.config/sxhkd/sxhkdrc -- see docs/roadmap.md's Phase 4
# exit criteria: "An existing sxhkdrc is copied in unmodified and every
# binding fires correctly"). Unlike fixtures/phase4.sxhkdrc (hand-written
# directly against shalec), every command line in this real file is
# prefixed `bspc`, exercising the documented `alias bspc=shalec`
# compatibility posture (docs/ipc.md's "Compatibility posture" section).
#
# shale-hkd shells every bound command verbatim through `sh -c` at fire
# time (see main.c's bind_one/expand.c) -- it does not text-substitute
# `bspc` -> `shalec` anywhere. That substitution only needs to exist on
# $PATH when a binding actually *fires*, which this test does not drive
# (see docs/phase-audit.md's Phase 4 section for why the headless
# input-injection layer is/isn't covered separately). This test only
# exercises shale-hkd's own config parsing and `wm --bind` registration,
# so the fake binary intercepted here is `shalec` (what shale-hkd execs
# directly to register each binding), not `bspc`.
set -u

HKD_BIN=${HKD_BIN:?}
FIXTURE=${HKD_FIXTURE:?}

TMPDIR=$(mktemp -d)
LOG=$TMPDIR/shalec.log
FAKEBIN=$TMPDIR/bin
mkdir -p "$FAKEBIN"

cat >"$FAKEBIN/shalec" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" >>"$SHALE_HKD_TEST_LOG"
exit 0
EOF
chmod +x "$FAKEBIN/shalec"

cleanup() {
	rm -rf "$TMPDIR"
}
trap cleanup EXIT INT TERM

SHALE_HKD_TEST_LOG="$LOG" PATH="$FAKEBIN:$PATH" timeout 1s "$HKD_BIN" -c "$FIXTURE" >/dev/null 2>"$TMPDIR/stderr"
status=$?
if [ "$status" -ne 124 ]; then
	echo "expected shale-hkd to stay running until timeout, got status $status" >&2
	cat "$TMPDIR/stderr" >&2
	exit 1
fi

# 30 hotkey blocks in the real file expand to 90 individual key bindings
# (brace-expansion cartesian products included, e.g. the 2x10-way
# super+{_,shift+}{1-9,0} desktop-focus/send block alone is 20 of them).
count=$(wc -l <"$LOG")
if [ "$count" -ne 90 ]; then
	echo "expected 90 shalec calls from the real sxhkdrc, got $count" >&2
	cat "$LOG" >&2
	exit 1
fi

fail=0
check() {
	grep -qF "$1" "$LOG" || { echo "missing expected binding: $1" >&2; fail=1; }
}

# plain literal command, no braces
check 'wm --bind super+Return -- sh -c alacritty'
# multi-word literal command with flags
check 'wm --bind super+alt+Escape -- sh -c pkill -USR1 -x sxhkd'
# the "_" placeholder alternative expands to nothing (super+q, not super+_+q)
check 'wm --bind super+q -- sh -c bspc node -c'
check 'wm --bind super+shift+q -- sh -c bspc node -k'
# two same-size brace groups combine as a positional pair, not a cartesian
# product, when both sides have one group each of equal size
check "wm --bind super+1 -- sh -c bspc desktop -f '^1'"
check "wm --bind super+shift+0 -- sh -c bspc node -d '^10'"
# numeric range group ({1-9})
check 'wm --bind super+ctrl+1 -- sh -c bspc node -o 0.1'
check 'wm --bind super+ctrl+9 -- sh -c bspc node -o 0.9'
# XF86 keysyms, bare and modified
check 'wm --bind XF86MonBrightnessDown -- sh -c brightnessctl set 5%-'
check 'wm --bind shift+XF86AudioLowerVolume -- sh -c pactl set-sink-volume @DEFAULT_SINK@  -25%'
# real bspwm '!' selector negation, passed through verbatim (sh, not
# shale-hkd, is what later strips the escaping backslash at fire time)
check 'wm --bind alt+Tab -- sh -c bspc node -f next.local.leaf.\!hidden.\!scratch'
# the real file's "-p"/presel-dir line (see docs/phase-audit.md's Phase 4
# fix for the -p/-i flag-letter swap)
check 'wm --bind super+c -- sh -c bspc node -p east'
check 'wm --bind super+v -- sh -c bspc node -p south'

if [ "$fail" -ne 0 ]; then
	cat "$LOG" >&2
	exit 1
fi

grep -q 'loaded 90 binding(s)' "$TMPDIR/stderr" || {
	cat "$TMPDIR/stderr" >&2
	exit 1
}

echo "test_real_sxhkdrc: all checks passed (90 bindings, 0 parse errors)"
