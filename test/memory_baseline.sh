#!/bin/sh
set -u

RENDERER=${WLR_RENDERER:-pixman}
RUN_SECONDS=${RUN_SECONDS:-30}
TOP=${TOP:-20}
SHALE_BIN=${SHALE_BIN:-./build/src/shale}

usage() {
	cat <<EOF
usage: $0 [--renderer pixman|gles2] [--seconds N] [--top N]

Starts a short-lived headless shale session and reports process memory from
/proc. PSS is the main number to compare across runs; RSS includes shared
renderer/driver mappings.
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--renderer)
			shift
			[ "$#" -gt 0 ] || { echo "--renderer requires a value" >&2; exit 2; }
			RENDERER=$1
			shift
			;;
		--seconds)
			shift
			[ "$#" -gt 0 ] || { echo "--seconds requires a value" >&2; exit 2; }
			RUN_SECONDS=$1
			shift
			;;
		--top)
			shift
			[ "$#" -gt 0 ] || { echo "--top requires a value" >&2; exit 2; }
			TOP=$1
			shift
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			echo "unknown argument '$1'" >&2
			usage >&2
			exit 2
			;;
	esac
done

if [ ! -x "$SHALE_BIN" ]; then
	echo "missing executable: $SHALE_BIN" >&2
	echo "run: meson compile -C build" >&2
	exit 1
fi

if [ ! -r /proc/self/smaps ]; then
	echo "/proc smaps is not readable in this environment" >&2
	exit 1
fi

tmpdir=$(mktemp -d /tmp/shale-mem-XXXXXX)
log=$tmpdir/shale.log
pid=

cleanup() {
	if [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null; then
		kill "$pid" 2>/dev/null
		wait "$pid" 2>/dev/null || true
	fi
	rm -rf "$tmpdir"
}
trap cleanup EXIT INT TERM

XDG_RUNTIME_DIR=$tmpdir \
WLR_BACKENDS=headless \
WLR_RENDERER=$RENDERER \
WLR_LIBINPUT_NO_DEVICES=1 \
	"$SHALE_BIN" -s "sleep $RUN_SECONDS" >"$log" 2>&1 &
pid=$!

i=0
while [ ! -S "$tmpdir/shale-socket" ]; do
	i=$((i + 1))
	if [ "$i" -gt 100 ]; then
		echo "shale did not create IPC socket" >&2
		cat "$log" >&2
		exit 1
	fi
	if ! kill -0 "$pid" 2>/dev/null; then
		echo "shale exited before baseline could be captured" >&2
		cat "$log" >&2
		exit 1
	fi
	sleep 0.05
done

echo "renderer: $RENDERER"
echo "pid: $pid"
ps -p "$pid" -o pid,rss,vsz,sz,comm,args

echo
echo "smaps totals:"
awk '
/^Rss:|^Pss:|^Private_Clean:|^Private_Dirty:|^Shared_Clean:|^Shared_Dirty:/ {
	sum[$1] += $2
}
END {
	for (k in sum) {
		printf "%s %d kB\n", k, sum[k]
	}
}
' "/proc/$pid/smaps" | sort

echo
echo "top mapped files by RSS:"
awk '
/^[0-9a-f]/ {
	path = "[anon]"
	if (NF >= 6) {
		path = $6
		for (i = 7; i <= NF; i++) {
			path = path " " $i
		}
	}
	next
}
/^Rss:/ { rss[path] += $2; next }
/^Pss:/ { pss[path] += $2; next }
/^Private_Clean:/ { priv[path] += $2; next }
/^Private_Dirty:/ { priv[path] += $2; next }
END {
	for (p in rss) {
		printf "%8d %8d %8d %s\n", rss[p], pss[p], priv[p], p
	}
}
' "/proc/$pid/smaps" | sort -nr | head -n "$TOP"

echo
echo "log head:"
sed -n '1,40p' "$log"
