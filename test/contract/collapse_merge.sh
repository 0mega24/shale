# shale-y9w.17: a collapse shows the desktop beside the one of the fallback that it shares a group
# with, also after a group activation, and the replug returns tiled and floating windows.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	cm_monitors=$("$SHALEC_BIN" query -M --json | python3 -c '
import json, sys
m = json.load(sys.stdin)
ident = lambda x: "%(make)s:%(model)s:%(serial)s" % x["identity"]
print(m[0]["name"], ident(m[0]), m[1]["name"], ident(m[1]))
')
	set -- $cm_monitors
	cm_base=$1
	cm_side=$3
	"$SHALEC_BIN" group -r cm-base "$2" || fail "collapse_merge: group -r cm-base failed"
	"$SHALEC_BIN" group -r cm-side "$4" || fail "collapse_merge: group -r cm-side failed"
	"$SHALEC_BIN" group --policy cm-side collapse --fallback cm-side cm-base ||
		fail "collapse_merge: policy failed"
	"$SHALEC_BIN" group -g cmg cm-base:cm1 cm-side:cm1 || fail "collapse_merge: group -g failed"
	"$SHALEC_BIN" group -a cmg || fail "collapse_merge: group -a failed"

	"$SHALEC_BIN" monitor -f "$cm_base" || fail "collapse_merge: focus base failed"
	SHALE_HEADLESS_APP_ID=MergeA "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG" 2>&1 &
	CLIENT_PID=$!
	wait_for_mapped_client "$CLIENT_LOG"
	"$SHALEC_BIN" monitor -f "$cm_side" || fail "collapse_merge: focus side failed"
	SHALE_HEADLESS_APP_ID=MergeB "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG2" 2>&1 &
	CLIENT_PID2=$!
	wait_for_mapped_client "$CLIENT_LOG2"
	SHALE_HEADLESS_APP_ID=MergeF "$HEADLESS_CLIENT_BIN" >"$CLIENT_LOG3" 2>&1 &
	CLIENT_PID3=$!
	wait_for_mapped_client "$CLIENT_LOG3"
	"$SHALEC_BIN" node -t floating || fail "collapse_merge: float MergeF failed"

	# cm_where <where>: all three windows are visible, on the base side by side ("base") or B
	# and F back on the side monitor ("side"). B and F keep their desktop.
	cm_where() {
		"$SHALEC_BIN" query --windows | CM_WHERE="$1" CM_BASE="$cm_base" CM_SIDE="$cm_side" \
			python3 -c '
import json, os, sys
w = {x["app_id"]: x for x in json.load(sys.stdin)}
a, b, f = w["MergeA"], w["MergeB"], w["MergeF"]
assert a["visible"] and b["visible"] and f["visible"], (a, b, f)
assert a["monitor"]["name"] == os.environ["CM_BASE"], a
want = os.environ["CM_BASE" if os.environ["CM_WHERE"] == "base" else "CM_SIDE"]
assert b["monitor"]["name"] == want and f["monitor"]["name"] == want, (b, f)
assert a["desktop"]["id"] != b["desktop"]["id"] == f["desktop"]["id"], (a, b, f)
ra, rb = a["rectangle"], b["rectangle"]
if os.environ["CM_WHERE"] == "base":
    assert ra["x"] + ra["width"] <= rb["x"] and ra["width"] == rb["width"], (a, b)
'
	}
	remove_monitor
	wait_until "collapse_merge: windows side by side on the base" 3 cm_where base
	"$SHALEC_BIN" group -a cmg || fail "collapse_merge: group -a after collapse failed"
	wait_until "collapse_merge: group activation shows both desktops" 3 cm_where base

	add_monitor
	wait_until "collapse_merge: replug returns the windows" 3 cm_where side

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
