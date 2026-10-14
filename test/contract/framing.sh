# Wire-framing subject (.wiki/reference/ipc.md §2): oversized length prefix and
# non-UTF-8 payloads must close the connection without a status byte, per
# "Malformed frames ... close the connection rather than returning a status
# byte." Talks to the raw socket with python3 since shalec always frames
# well-formed requests.

FRAMING_OUT="$XDG_RUNTIME_DIR/framing.out"

python3 - "$SOCKET" "$FRAMING_OUT" <<'PYEOF'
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


# 1. Length prefix exceeding the 1 MiB max: connection must close with no
# status byte, even though no payload bytes were ever sent.
s = connect()
s.sendall(struct.pack("<I", 2 * 1024 * 1024))
data = s.recv(16)
results.append(("oversized_length_closes", data == b""))
s.close()

# 2. Well-formed length, but payload is not valid UTF-8: connection must
# close with no status byte.
s = connect()
payload = b"node\x00" + bytes([0xFF, 0xFE])
s.sendall(struct.pack("<I", len(payload)) + payload)
data = s.recv(16)
results.append(("invalid_utf8_closes", data == b""))
s.close()

# 3. Sanity: a normal well-formed request on a fresh connection still gets
# a real status byte, proving the malformed frames above didn't wedge the
# server.
s = connect()
payload = b"query\x00-M\x00"
s.sendall(struct.pack("<I", len(payload)) + payload)
status = s.recv(1)
results.append(("valid_frame_still_works", len(status) == 1))
s.close()

with open(out_path, "w") as f:
    for name, ok in results:
        f.write("%s %s\n" % (name, "OK" if ok else "FAIL"))
PYEOF

if [ ! -f "$FRAMING_OUT" ]; then
	fail "framing: python3 harness produced no output"
else
	while read -r name result; do
		if [ "$result" != "OK" ]; then
			fail "framing: $name"
		fi
	done < "$FRAMING_OUT"
fi
