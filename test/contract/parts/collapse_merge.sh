# shale-y9w.17: a subspace that goes to a monitor with another subspace of its workspace is beside that
# one, also after the workspace is shown again, and the replug returns tiled and floating windows.
if [ -x "${HEADLESS_CLIENT_BIN:-}" ]; then
	add_monitor
	cm_base=HEADLESS-1
	cm_side=HEADLESS-2
	workspaces 'workspace("other", {"HEADLESS-1"}) workspace("cmg", {"HEADLESS-1"}, {"HEADLESS-2", "HEADLESS-1"})'
	"$SHALEC_BIN" workspace -a cmg || fail "collapse_merge: workspace -a failed"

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
	# and F back on the side monitor ("side"). B and F keep their subspace.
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
assert a["subspace"]["id"] != b["subspace"]["id"] == f["subspace"]["id"], (a, b, f)
ra, rb = a["rectangle"], b["rectangle"]
if os.environ["CM_WHERE"] == "base":
    assert ra["x"] + ra["width"] <= rb["x"] and ra["width"] == rb["width"], (a, b)
'
	}
	remove_monitor
	wait_until "collapse_merge: windows side by side on the base" 3 cm_where base
	"$SHALEC_BIN" workspace -a cmg || fail "collapse_merge: workspace -a after collapse failed"
	wait_until "collapse_merge: workspace activation shows both subspaces" 3 cm_where base

	add_monitor
	wait_until "collapse_merge: replug returns the windows" 3 cm_where side

	kill "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	wait "$CLIENT_PID" "$CLIENT_PID2" "$CLIENT_PID3" 2>/dev/null
	CLIENT_PID=""
	CLIENT_PID2=""
	CLIENT_PID3=""
fi
