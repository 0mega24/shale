# Killing a client mid-request must not crash or wedge the server: a
# connection that dies after only the length prefix, or after a truncated
# payload, has to be handled the same way any other short read/EOF is
# (the server just drops the connection), and later connections must still
# be served normally. Talks to the raw socket with python3, same style as
# contract/framing.sh.

CLIENT_KILL_OUT="$XDG_RUNTIME_DIR/client_kill.out"

python3 - "$SOCKET" "$CLIENT_KILL_OUT" <<'PYEOF'
import socket
import struct
import sys

sock_path, out_path = sys.argv[1], sys.argv[2]
results = []


def connect():
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(2)
    s.connect(sock_path)
    return s


# 1. Client sends only the length prefix (declaring a real request), then
# is killed (socket closed) before sending any payload bytes at all.
s = connect()
s.sendall(struct.pack("<I", 64))
s.close()

# 2. Client sends a well-formed length prefix and part of the payload, then
# is killed mid-request before completing it.
s = connect()
payload = b"query\x00-M\x00"
s.sendall(struct.pack("<I", len(payload)))
s.sendall(payload[: len(payload) // 2])
s.close()

# 3. A fresh connection with a normal, complete request must still work,
# proving neither kill above wedged or crashed the server.
s = connect()
payload = b"query\x00-M\x00"
s.sendall(struct.pack("<I", len(payload)) + payload)
status = s.recv(1)
results.append(("server_survives_client_kill", len(status) == 1))
s.close()

with open(out_path, "w") as f:
    for name, ok in results:
        f.write("%s %s\n" % (name, "OK" if ok else "FAIL"))
PYEOF

if [ ! -f "$CLIENT_KILL_OUT" ]; then
	fail "client_kill: python3 harness produced no output"
else
	while read -r name result; do
		if [ "$result" != "OK" ]; then
			fail "client_kill: $name"
		fi
	done < "$CLIENT_KILL_OUT"
fi

# Sanity: the shale process itself must still be alive after both kills.
kill -0 "$SHALE_PID" 2>/dev/null || fail "client_kill: shale process died after mid-request client kill"
