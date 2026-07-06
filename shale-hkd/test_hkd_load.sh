#!/bin/sh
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

SHALE_HKD_TEST_LOG=$LOG PATH="$FAKEBIN:$PATH" timeout 1s "$HKD_BIN" -c "$FIXTURE" >/dev/null 2>"$TMPDIR/stderr"
status=$?
if [ "$status" -ne 124 ]; then
	echo "expected shale-hkd to stay running until timeout, got status $status" >&2
	cat "$TMPDIR/stderr" >&2
	exit 1
fi

count=$(wc -l <"$LOG")
if [ "$count" -ne 6 ]; then
	echo "expected 6 shalec calls, got $count" >&2
	cat "$LOG" >&2
	exit 1
fi

grep -q 'wm --bind super+Return -- sh -c alacritty' "$LOG" || exit 1
grep -q 'wm --bind super+shift+q -- sh -c shalec node -c' "$LOG" || exit 1
grep -q "wm --bind super+1 -- sh -c shalec desktop -f '^1'" "$LOG" || exit 1
grep -q "wm --bind super+2 -- sh -c shalec desktop -f '^2'" "$LOG" || exit 1
grep -q 'wm --bind super+r:h -- sh -c shalec node -z left -20 0' "$LOG" || exit 1
grep -q 'wm --bind super+r:l -- sh -c shalec node -z right 20 0' "$LOG" || exit 1

grep -q 'loaded 6 binding(s)' "$TMPDIR/stderr" || {
	cat "$TMPDIR/stderr" >&2
	exit 1
}

echo "test_hkd_load: all checks passed"
