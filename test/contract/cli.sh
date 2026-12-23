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

# The end of an answer and a read error are not the same (shale-y41.6.1). The peer answers "query" and closes at
# once on any other command. A watch gets one line. The first one ends well. The peer closes on the second one before
# it has read the request, which is a read error.
DIR=$(mktemp -d)
trap 'kill "$PEER_PID" 2>/dev/null; rm -rf "$DIR"' EXIT
export SHALE_SOCKET="$DIR/peer" SHALE_STREAM="$DIR/stream"
python3 - "$SHALE_SOCKET" "$SHALE_STREAM" <<'EOF' &
import os, select, socket, sys, threading
def listen(path):
    server = socket.socket(socket.AF_UNIX)
    server.bind(path + ".new")
    server.listen()
    os.rename(path + ".new", path)
    return server
stream, server = listen(sys.argv[2]), listen(sys.argv[1])
def watched():
    for ends_well in (True, False):
        conn = stream.accept()[0]
        select.select([conn], [], [])  # the request is there
        if ends_well:
            conn.recv(4096)
        conn.sendall(b"line\n")
        conn.close()
threading.Thread(target=watched, daemon=True).start()
while True:
    conn = server.accept()[0]
    head = conn.recv(4, socket.MSG_WAITALL)
    try:
        if conn.recv(int.from_bytes(head, "little"), socket.MSG_WAITALL) == b"query\0":
            conn.sendall(b"\0\6\0\0\0answer")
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
reads 0 answer none 0 0 query
reads 0 answer none 1 $EINTR query
reads 0 answer none 3 $EINTR query
reads 1 '' 'Input/output error' 1 $EIO query
reads 1 '' 'Input/output error' 3 $EIO query
reads 1 '' 'connection closed before response' 0 0 wm
reads 0 line none 0 0 watch
reads 1 line 'Connection reset' 0 0 watch
[ "$bad" = 0 ] || exit 1
echo "cli contract OK"
