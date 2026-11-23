# shale-bf9.3: a stopped subscriber cannot stall IPC. Its events wait in a queue and arrive after
# it resumes.
>"$SUB_OUT"
"$SHALEC_BIN" subscribe desktop_layout >"$SUB_OUT" 2>&1 &
SUB_PID=$!
sleep 0.3
kill -STOP "$SUB_PID"
stalled=0
i=0
while [ "$i" -lt 300 ]; do
	timeout 1 "$SHALEC_BIN" desktop -l next >/dev/null 2>&1 || stalled=$((stalled + 1))
	i=$((i + 1))
done
[ "$stalled" -eq 0 ] || fail "queue: $stalled of 300 commands got no answer while a subscriber was stopped"
timeout 1 "$SHALEC_BIN" query -M >/dev/null || fail "queue: query -M got no answer in 1 s"
kill -CONT "$SUB_PID"
i=0
until [ "$(grep -c '^desktop_layout' "$SUB_OUT")" -ge 300 ]; do
	i=$((i + 1))
	[ "$i" -gt 50 ] && { fail "queue: the resumed subscriber got $(grep -c '^desktop_layout' "$SUB_OUT") of 300 events"; break; }
	sleep 0.1
done
kill "$SUB_PID" 2>/dev/null
wait "$SUB_PID" 2>/dev/null
SUB_PID=""
