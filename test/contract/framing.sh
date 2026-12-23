# Wire-framing subject (docs/ipc.md §2): oversized length prefix and
# non-UTF-8 payloads must close the connection without a status byte, per
# "Malformed frames ... close the connection rather than returning a status
# byte." Talks to the raw socket with python3 since shalec always frames
# well-formed requests.

FRAMING_OUT="$XDG_RUNTIME_DIR/framing.out"

python3 - "$SOCKET" "$FRAMING_OUT" <<'PYEOF'
import json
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

# 4. A payload that does not end in NUL is a malformed frame: close, no status byte.
s = connect()
payload = b"query\x00-M"
s.sendall(struct.pack("<I", len(payload)) + payload)
data = s.recv(16)
results.append(("unterminated_closes", data == b""))
s.close()

# 5. More than 64 arguments: a parse error, not a silent cut to 64.
s = connect()
payload = b"query\x00" + b"-M\x00" * 64
s.sendall(struct.pack("<I", len(payload)) + payload)
s.settimeout(2)
reply = b""
while True:
    chunk = s.recv(4096)
    if not chunk:
        break
    reply += chunk
results.append(("too_many_args_rejected",
                reply[:1] == b"\x01" and b"too many arguments" in reply))
s.close()

# 6. Exactly 64 arguments is the limit, not past it: no "too many arguments" error.
s = connect()
payload = b"query\x00" + b"-M\x00" * 63
s.sendall(struct.pack("<I", len(payload)) + payload)
reply = b""
while True:
    chunk = s.recv(4096)
    if not chunk:
        break
    reply += chunk
results.append(("sixty_four_args_accepted",
                len(reply) >= 5 and b"too many arguments" not in reply))
s.close()


def send(*words):
    s = connect()
    payload = b"".join(word.encode() + b"\0" for word in words)
    s.sendall(struct.pack("<I", len(payload)) + payload)
    return s


def answer(s):
    with s, s.makefile("rb") as reader:
        status, size = struct.unpack("<BI", reader.read(5))
        return status, reader.read(size)


# 7. An answer that the socket cannot hold waits for its slow reader, and the others do not wait.
pattern = "a\x01\x1b" * 80
added = [answer(send("rule", "-a", pattern, "state=floating"))[0] for _ in range(400)]
slow = send("wm", "-d")
results.append(("others_answered", answer(send("query", "-M"))[0] == 0))
status, text = answer(slow)
results.append(("slow_reader_gets_all", not any(added) and status == 0 and len(text) > 300000
                and [r["pattern"] for r in json.loads(text)["rules"]].count(pattern) == 400))
slow = send("wm", "-d")
slow.close()
results.append(("answered_after_a_client_left", answer(send("rule", "-r", "all"))[0] == 0))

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

# shalec against a fake server with explicit little-endian byte fixtures.
python3 - "$SHALEC_BIN" "$XDG_RUNTIME_DIR/framing-fake.sock" "$FRAMING_OUT.shalec" <<'PYEOF'
import os
import socket
import subprocess
import sys
import threading

shalec, sock_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
results = []


def run(reply, args):
    """Serve one connection: record the request, send reply bytes."""
    if os.path.exists(sock_path):
        os.unlink(sock_path)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(sock_path)
    srv.listen(1)
    srv.settimeout(5)
    got = {}

    def serve():
        try:
            c, _ = srv.accept()
        except OSError:
            return
        c.settimeout(5)
        data = b""
        while len(data) < 4 or len(data) < 4 + int.from_bytes(data[:4], "little"):
            chunk = c.recv(65536)
            if not chunk:
                break
            data += chunk
        got["req"] = data
        c.sendall(reply)
        c.close()

    t = threading.Thread(target=serve)
    t.start()
    env = dict(os.environ, SHALE_SOCKET=sock_path)
    p = subprocess.run([shalec] + args, env=env, capture_output=True, timeout=10)
    srv.close()
    t.join(6)
    return p, got.get("req")


# Request length prefix is little-endian: 9 bytes is 09 00 00 00.
p, req = run(bytes([0x00, 0x05, 0x00, 0x00, 0x00]) + b"hello", ["query", "-M"])
results.append(("shalec_request_le", req == bytes([0x09, 0x00, 0x00, 0x00]) + b"query\x00-M\x00"))
results.append(("shalec_response_le", p.returncode == 0 and p.stdout == b"hello"))

# A response length over 1 MiB is refused before any read of the payload.
p, _ = run(bytes([0x00, 0x00, 0x00, 0x20, 0x00]), ["query", "-M"])
results.append(("shalec_oversized_response", p.returncode == 1 and b"too large" in p.stderr))

# A request over 1 MiB is refused and never sent.
p, req = run(b"", ["query"] + ["x" * 120000] * 9)
results.append(("shalec_oversized_request",
                p.returncode == 1 and b"request too large" in p.stderr and not req))

with open(out_path, "w") as f:
    for name, ok in results:
        f.write("%s %s\n" % (name, "OK" if ok else "FAIL"))
PYEOF

if [ ! -f "$FRAMING_OUT.shalec" ]; then
	fail "framing: shalec fixture harness produced no output"
else
	while read -r name result; do
		if [ "$result" != "OK" ]; then
			fail "framing: $name"
		fi
	done < "$FRAMING_OUT.shalec"
fi
