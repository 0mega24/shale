#!/bin/sh
# Wraps phase4_tty_daily_drive_release.sh with the actual instrumentation
# .wiki/archive/docs/perf-plan-2026-07-29.md Open Item 2 asked for and never captured:
# a `perf record -g` CPU profile, an optional `valgrind --tool=massif` heap
# profile, `intel_gpu_top` GPU-busy sampling, and periodic `shalec query
# --perf` frame-timing snapshots (avg/max wlr_scene_output_commit us, live
# blur node count) layered on top of the existing status/events capture.
#
# Must be run from a real TTY (DRM/logind seat), same as
# phase4_tty_daily_drive_release.sh -- this is not runnable from a
# nested/headless dev shell.
set -eu

MODE=perf
BUILD_DIR=build-release
RUN_TIMEOUT=36000
STATUS_INTERVAL=10
NO_BUILD=0
CLEAN_BUILD=0

usage() {
	cat <<EOF
usage: $0 [--mode perf|massif|none] [--build-dir DIR] [--no-build] [--clean]
          [--timeout SECONDS|--no-timeout] [--status-interval SECONDS]

Modes:
  perf    (default) run shale under \`perf record -g\` for a full
          call-graph CPU profile. Requires \`perf\` and either root or
          kernel.perf_event_paranoid <= 1.
  massif  run shale under \`valgrind --tool=massif\` for a heap profile.
          Much slower than a native run -- expect noticeably worse
          interactive feel during this session; that's the tool, not a
          regression. Do not run perf and massif in the same session,
          the results won't be comparable to either baseline alone.
  none    no CPU/heap profiler attached; still runs intel_gpu_top and the
          --perf status snapshots. Use this for the "how does it actually
          feel" pass, or when perf_event_paranoid can't be lowered.

--clean wipes BUILD_DIR's compiled artifacts (\`meson compile --clean\`)
before compiling, so the binary that gets profiled is guaranteed to reflect
the current source tree -- not a stale object left over from an interrupted
or concurrent build. Slower than the default incremental build; reach for
it when you're not sure the build dir is current (e.g. right after pulling
changes or editing source moments before running this). Incompatible with
--no-build.

Also captures, for the whole session:
  - intel_gpu_top -J, one JSON object stream, if intel_gpu_top is present
    (this machine's GPU is Iris Xe; skip silently on other hardware)
  - a \`shalec query --perf\` line every --status-interval seconds,
    alongside the existing wm -g / query -M / query -D snapshot

Output lands in the same \$SESSION_DIR phase4_tty_daily_drive_release.sh
uses, plus:
  perf.data       - perf mode only; read with \`perf report -g -i perf.data\`
  massif.out.PID  - massif mode only; read with \`ms_print massif.out.PID\`
  gpu_top.jsonl   - intel_gpu_top samples, if available
  perf_status.log - periodic \`shalec query --perf\` snapshots

Defaults: mode=$MODE build dir=$BUILD_DIR timeout=${RUN_TIMEOUT}s status-interval=${STATUS_INTERVAL}s
EOF
}

while [ "$#" -gt 0 ]; do
	case "$1" in
		--mode)
			shift
			[ "$#" -gt 0 ] || { echo "--mode requires perf|massif|none" >&2; exit 2; }
			MODE=$1
			shift
			;;
		--build-dir)
			shift
			[ "$#" -gt 0 ] || { echo "--build-dir requires a path" >&2; exit 2; }
			BUILD_DIR=$1
			shift
			;;
		--no-build)
			NO_BUILD=1
			shift
			;;
		--clean)
			CLEAN_BUILD=1
			shift
			;;
		--timeout)
			shift
			[ "$#" -gt 0 ] || { echo "--timeout requires seconds" >&2; exit 2; }
			RUN_TIMEOUT=$1
			shift
			;;
		--no-timeout)
			RUN_TIMEOUT=0
			shift
			;;
		--status-interval)
			shift
			[ "$#" -gt 0 ] || { echo "--status-interval requires seconds" >&2; exit 2; }
			STATUS_INTERVAL=$1
			shift
			;;
		-h|--help)
			usage
			exit 0
			;;
		*)
			usage >&2
			exit 2
			;;
	esac
done

case "$MODE" in
	perf|massif|none) ;;
	*) echo "unknown --mode: $MODE (want perf|massif|none)" >&2; exit 2 ;;
esac

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

if [ "$NO_BUILD" -eq 1 ] && [ "$CLEAN_BUILD" -eq 1 ]; then
	echo "--no-build and --clean are mutually exclusive" >&2
	exit 2
fi

if [ ! -d "$BUILD_DIR" ]; then
	echo "$BUILD_DIR does not exist; run: meson setup $BUILD_DIR --buildtype=debugoptimized" >&2
	exit 1
fi
if [ "$CLEAN_BUILD" -eq 1 ]; then
	meson compile -C "$BUILD_DIR" --clean
fi
if [ "$NO_BUILD" -eq 0 ]; then
	meson compile -C "$BUILD_DIR"
fi

if [ "$MODE" = "perf" ] && ! command -v perf >/dev/null 2>&1; then
	echo "--mode perf requires perf on PATH (apt/dnf/pacman package: perf / linux-tools)" >&2
	exit 1
fi
if [ "$MODE" = "massif" ] && ! command -v valgrind >/dev/null 2>&1; then
	echo "--mode massif requires valgrind on PATH" >&2
	exit 1
fi

if [ -z "${XDG_RUNTIME_DIR:-}" ]; then
	if [ -d "/run/user/$(id -u)" ]; then
		XDG_RUNTIME_DIR=/run/user/$(id -u)
	else
		XDG_RUNTIME_DIR=/tmp/shale-runtime-$(id -u)
	fi
fi
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"

export XDG_RUNTIME_DIR
export WLR_BACKENDS=${WLR_BACKENDS:-drm,libinput}
export WLR_RENDERER=${WLR_RENDERER:-gles2}
export LIBSEAT_BACKEND=${LIBSEAT_BACKEND:-logind}
export PATH="$ROOT/$BUILD_DIR/shalec:$PATH"

SESSION_DIR=${SHALE_TTY_SESSION_DIR:-"$XDG_RUNTIME_DIR/shale-perf-$MODE-session-$(date +%Y%m%d-%H%M%S)"}
mkdir -p "$SESSION_DIR"
LOG_FILE="$SESSION_DIR/shale.log"
STATUS_FILE="$SESSION_DIR/status.log"
PERF_STATUS_FILE="$SESSION_DIR/perf_status.log"
GPU_FILE="$SESSION_DIR/gpu_top.jsonl"
SUMMARY_FILE="$SESSION_DIR/summary.txt"
SOCKET="$XDG_RUNTIME_DIR/shale-socket"
SHALEC="$ROOT/$BUILD_DIR/shalec/shalec"
BIN="$ROOT/$BUILD_DIR/src/shale"

if [ -n "${DISPLAY:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ]; then
	echo "warning: DISPLAY/WAYLAND_DISPLAY is set; this helper is intended for a real TTY" >&2
fi

cat <<EOF
Launching perf-capture session (mode=$MODE, build dir: $BUILD_DIR)
  session dir: $SESSION_DIR
  timeout: ${RUN_TIMEOUT}s (0 disables)

Run the representative workload now: idle a few seconds, open/close/switch
a handful of windows, toggle blur, launch rofi, take a grim screenshot.
Then quit shale (Ctrl+Alt+BackSpace / Ctrl+Alt+Escape / Super+Alt+Escape)
to end the capture cleanly -- killing the perf/valgrind wrapper process
directly can leave perf.data or massif.out truncated.
EOF

wait_for_socket() {
	i=0
	while [ ! -S "$SOCKET" ]; do
		i=$((i + 1))
		[ "$i" -le 200 ] || return 1
		sleep 0.1
	done
	return 0
}

run_status_observers() {
	if ! wait_for_socket; then
		echo "observers: shale-socket never appeared, giving up" >>"$STATUS_FILE"
		return
	fi
	while true; do
		{
			printf '=== %s ===\n' "$(date -Iseconds)"
			"$SHALEC" wm -g 2>&1
			"$SHALEC" query -M 2>&1
			"$SHALEC" query -D 2>&1
		} >>"$STATUS_FILE" 2>&1
		"$SHALEC" query --perf 2>&1 >>"$PERF_STATUS_FILE" || true
		sleep "$STATUS_INTERVAL"
	done
}

run_gpu_observer() {
	if ! command -v intel_gpu_top >/dev/null 2>&1; then
		echo "intel_gpu_top not found on PATH, skipping GPU capture" >&2
		return
	fi
	if ! wait_for_socket; then
		return
	fi
	intel_gpu_top -J -s 1000 >"$GPU_FILE" 2>&1 &
	echo "$!" >"$SESSION_DIR/gpu_top.pid"
}

run_status_observers &
STATUS_PID=$!
run_gpu_observer &
GPU_WATCHER_PID=$!

cleanup() {
	if [ -f "$SESSION_DIR/gpu_top.pid" ]; then
		kill "$(cat "$SESSION_DIR/gpu_top.pid")" 2>/dev/null || true
	fi
	kill "$STATUS_PID" 2>/dev/null || true
	kill "$GPU_WATCHER_PID" 2>/dev/null || true
	return 0
}
trap cleanup EXIT INT TERM

START_TIME=$(date +%s)
set +e
case "$MODE" in
	perf)
		if [ "$RUN_TIMEOUT" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
			timeout --foreground "$RUN_TIMEOUT" \
				perf record -g -o "$SESSION_DIR/perf.data" -- "$BIN" >"$LOG_FILE" 2>&1
		else
			perf record -g -o "$SESSION_DIR/perf.data" -- "$BIN" >"$LOG_FILE" 2>&1
		fi
		SHALE_EXIT=$?
		;;
	massif)
		MASSIF_OUT="$SESSION_DIR/massif.out"
		if [ "$RUN_TIMEOUT" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
			timeout --foreground "$RUN_TIMEOUT" \
				valgrind --tool=massif --massif-out-file="$MASSIF_OUT.%p" "$BIN" >"$LOG_FILE" 2>&1
		else
			valgrind --tool=massif --massif-out-file="$MASSIF_OUT.%p" "$BIN" >"$LOG_FILE" 2>&1
		fi
		SHALE_EXIT=$?
		;;
	none)
		if [ "$RUN_TIMEOUT" -gt 0 ] && command -v timeout >/dev/null 2>&1; then
			timeout --foreground "$RUN_TIMEOUT" "$BIN" >"$LOG_FILE" 2>&1
		else
			"$BIN" >"$LOG_FILE" 2>&1
		fi
		SHALE_EXIT=$?
		;;
esac
set -e

cleanup
trap - EXIT INT TERM

END_TIME=$(date +%s)
{
	printf 'mode:         %s\n' "$MODE"
	printf 'exit code:    %s\n' "$SHALE_EXIT"
	printf 'wall time:    %ss\n' "$((END_TIME - START_TIME))"
	printf 'session dir:  %s\n' "$SESSION_DIR"
	case "$MODE" in
		perf)
			printf 'next step:    perf report -g -i %s/perf.data\n' "$SESSION_DIR"
			;;
		massif)
			printf 'next step:    ms_print %s/massif.out.* | less\n' "$SESSION_DIR"
			;;
	esac
	printf 'frame-timing snapshots: %s\n' "$PERF_STATUS_FILE"
	printf 'gpu samples:            %s\n' "$GPU_FILE"
} | tee "$SUMMARY_FILE"

exit "$SHALE_EXIT"
