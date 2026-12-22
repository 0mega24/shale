#!/bin/sh
# CLI contract: help/version succeed, malformed invocations fail with 2.
set -u
fail() { echo "FAIL: $*"; exit 1; }
expect() { # expect STATUS DESCRIPTION -- COMMAND...
	want=$1; what=$2; shift 3
	"$@" >/dev/null 2>&1
	got=$?
	[ "$got" = "$want" ] || fail "$what: expected exit $want, got $got"
}
expect 0 "shale --help" -- "$SHALE_BIN" --help
expect 0 "shale -h" -- "$SHALE_BIN" -h
expect 0 "shale --version" -- "$SHALE_BIN" --version
expect 2 "shale unknown option" -- "$SHALE_BIN" --no-such-option
expect 2 "shale extra argument" -- "$SHALE_BIN" stray
expect 0 "shalec --help" -- "$SHALEC_BIN" --help
expect 0 "shalec --version" -- "$SHALEC_BIN" --version
expect 2 "shalec without subject" -- "$SHALEC_BIN"
"$SHALE_BIN" --version | grep -Eq '^shale [0-9]+\.[0-9]+\.[0-9]+ \(wlroots ' ||
	fail "shale --version output"
"$SHALEC_BIN" --version | grep -Eq '^shalec [0-9]+\.[0-9]+\.[0-9]+$' ||
	fail "shalec --version output"
"$SHALE_BIN" --help | grep -q -- '--version' || fail "shale --help lists --version"
"$SHALE_BIN" stray 2>&1 >/dev/null | grep -q "unexpected argument 'stray'" ||
	fail "shale names the stray argument on stderr"

# The end of the stream and a read error are not the same (shale-y41.6.1). The peer accepts a
# subscription, sends one event and closes; it closes at once on any other command.
DIR=$(mktemp -d)
trap 'kill "$PEER_PID" 2>/dev/null; rm -rf "$DIR"' EXIT
export SHALE_SOCKET="$DIR/peer"
python3 - "$SHALE_SOCKET" <<'EOF' &
import os, socket, sys
server = socket.socket(socket.AF_UNIX)
server.bind(sys.argv[1] + ".new")
server.listen()
os.rename(sys.argv[1] + ".new", sys.argv[1])
while True:
    conn = server.accept()[0]
    head = conn.recv(4, socket.MSG_WAITALL)
    try:
        if conn.recv(int.from_bytes(head, "little"), socket.MSG_WAITALL) == b"subscribe\0":
            conn.sendall(bytes(5) + b"event\n")
    except OSError:
        pass  # shalec stopped at its first read
    conn.close()
EOF
PEER_PID=$!
for _ in $(seq 100); do [ -S "$SHALE_SOCKET" ] && break; sleep 0.05; done
# reads STATUS OUTPUT ERROR READ ERRNO COMMAND: socket read READ of shalec fails with ERRNO.
reads() {
	out=$(LD_PRELOAD="$FAIL_READ_SO" FAIL_READ_AT=$4 FAIL_READ_ERRNO=$5 "$SHALEC_BIN" "$6" 2>"$DIR/err")
	got=$?
	[ -s "$DIR/err" ] || echo none >"$DIR/err"
	[ "$got" = "$1" ] && [ "$out" = "$2" ] && grep -q "$3" "$DIR/err" ||
		{ echo "FAIL: $6, read $4 fails with $5: exit $got, '$out', '$(cat "$DIR/err")'"; bad=1; }
}
bad=0 EINTR=4 EIO=5
reads 0 event none 0 0 subscribe
reads 0 event none 1 $EINTR subscribe
reads 0 event none 3 $EINTR subscribe
reads 1 '' 'Input/output error' 1 $EIO subscribe
reads 1 '' 'Input/output error' 3 $EIO subscribe
reads 1 event 'Input/output error' 4 $EIO subscribe
reads 1 '' 'connection closed before response' 0 0 query
[ "$bad" = 0 ] || exit 1
echo "cli contract OK"
