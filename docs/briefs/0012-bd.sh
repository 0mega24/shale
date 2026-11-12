#!/usr/bin/env bash
# 0012: bd changes for the release plan (docs/roadmap.md).
# The orchestrator reviews this file, then runs it once from the repo root.
# Lines marked "DECIDE" are commented out. They need a user decision first.
set -euo pipefail

# ---------------------------------------------------------------------------
# 1. Milestone labels. Same sets as docs/roadmap.md.
#    Do this before step 2: new child tasks inherit their parent's labels.
# ---------------------------------------------------------------------------
bd label add shale-bf9.1 shale-bf9.2 shale-tah.4 shale-bf9.14 shale-bf9.15 milestone:m1
bd label add shale-bf9.3 shale-bf9.4 shale-bf9.5 shale-bf9.6 shale-bf9.7 shale-bf9.9 shale-mux.8 milestone:m2
bd label add shale-43k.4 shale-43k.1 shale-43k.2 shale-bf9.8 shale-y9w.1 \
	shale-y9w.6 shale-y9w.2 shale-y41.1 milestone:m3
bd label add shale-2cc.1 shale-2cc.2 shale-2cc.3 shale-43k.6 shale-bf9.10 shale-bf9.11 \
	shale-bf9.12 shale-bf9.13 shale-43k.3 shale-y9w.3 shale-y9w.5 shale-43k.5 \
	shale-mux.1 shale-9nc.10 milestone:m4
bd label add shale-y41.3 shale-y41.9 shale-y41.2 shale-y41.8 shale-y41.4 shale-y41.5 \
	shale-bf9.16 milestone:m5
bd label add shale-y41.6 shale-y41.7 shale-y41.11 shale-7v6.5 shale-y41.10 milestone:m6
bd label add \
	shale-9nc.1 shale-9nc.2 shale-9nc.3 shale-9nc.4 shale-9nc.5 shale-9nc.6 shale-9nc.7 \
	shale-9nc.8 shale-9nc.9 shale-9nc.11 shale-9nc.12 shale-9nc.13 \
	shale-mux.2 shale-mux.3 shale-mux.4 shale-mux.5 shale-mux.6 shale-mux.7 shale-mux.9 \
	shale-mux.10 shale-mux.11 shale-mux.12 shale-mux.13 \
	shale-2cc.4 shale-2cc.5 shale-2cc.6 shale-2cc.7 shale-2cc.8 shale-2cc.9 shale-2cc.10 \
	shale-2cc.11 shale-2cc.12 shale-y9w.4 \
	shale-7v6.1 shale-7v6.2 shale-7v6.3 shale-7v6.4 shale-7v6.6 \
	shale-lcz.1 shale-lcz.2 shale-lcz.3 milestone:later

# ---------------------------------------------------------------------------
# 2. Re-slice tasks that are bigger than one session.
#    Each slice is a child of the old task and gets the old task's blockers.
#    Close the parent when all its children are closed.
# ---------------------------------------------------------------------------
# slice PARENT "BLOCKERS" TITLE ACCEPTANCE [extra bd create args...]
slice() {
	local parent=$1 blockers=$2 title=$3 acceptance=$4 id d
	shift 4
	id=$(bd create "$title" --parent "$parent" --acceptance "$acceptance" --silent "$@")
	for d in $blockers; do
		bd dep add "$id" "$d"
	done
	echo "$parent -> $id: $title"
}

B_Y41_3="shale-bf9.10 shale-2cc.3 shale-43k.6"
slice shale-y41.3 "$B_Y41_3" "Validate real windows, dialogs and popups" \
	"Browser/mpv tiled/floating fullscreen and restore, delayed unsaved Cancel/Save/Discard, GTK/Ghostty/Wine popups and layer focus pass; record in the release-checklist Rendering gate." -p 1
slice shale-y41.3 "$B_Y41_3" "Validate real output configuration and X11 startup" \
	"Registry advertises globals once; EDID refresh, mixed scale/rotation, atomic bad-scale rejection and X11 startup with/without startup command pass; regression for any fix in contract_multimonitor or contract_xwayland." -p 1

B_Y41_4="shale-y41.2 shale-y41.3"
slice shale-y41.4 "$B_Y41_4" "Validate real selection and drag-and-drop lifecycles" \
	"Real middle paste and file/text DnD survive source/target death and lock; restricted globals reject sandboxed clients (security_context_smoke stays green)." -p 1
slice shale-y41.4 "$B_Y41_4" "Decide the idle timer design and validate inhibitors" \
	"Record the idle timer-architecture decision in docs/design-notes.md; visible playback inhibits and hidden/closed playback follows policy; test_idle covers the adopted policy." -p 1
slice shale-y41.4 "$B_Y41_4" "Validate explicit lock, multi-output wake and suspend" \
	"Explicit lock, multi-output wake and suspend/resume work on real outputs; session_lock_contract stays green; record in the release-checklist Input, idle and lock gate." -p 1

B_Y41_5="shale-y41.2 shale-y41.4"
# NVIDIA moves out of 0.1 (stable-release gate, see docs/roadmap.md M5).
slice shale-y41.5 "$B_Y41_5" "Validate the proprietary NVIDIA triple-output session" \
	"Proprietary NVIDIA triple-output Wayland/Xwayland Vulkan, explicit sync, VT and monitor transitions have dated driver/GPU/build artifacts; record in the release-checklist NVIDIA gate." \
	-p 2 --no-inherit-labels -l hardware,input,release-gates,milestone:later
bd update shale-y41.5 --acceptance "Real IME preedit/commit survives focus changes; Blender pointer lock escapes/unlocks; virtual keyboard allow/deny works; record in the release-checklist Input, idle and lock gate. NVIDIA is a separate child task (milestone:later)."

B_Y41_6="shale-43k.5 shale-bf9.11 shale-y41.5"
slice shale-y41.6 "$B_Y41_6" "Distinguish shalec EOF and read errors" \
	"cli_contract and an injected subscription EINTR/read failure distinguish EOF from error; cli_contract is registered in test/meson.build." -p 2
slice shale-y41.6 "$B_Y41_6" "Stage the install with defaults, manuals and session files" \
	"Exact staged install and source manifests include the approved defaults, manuals, session/portal files and package outputs; session_packaging.py passes; no developer paths leak." -p 2

B_Y41_7="shale-y41.6 shale-y41.3"
slice shale-y41.7 "$B_Y41_7" "Validate grim, OBS, browser and video-call capture" \
	"Exact packaged session runs grim cold-idle capture and OBS/browser/video-call monitor and window share; record in the release-checklist Capture and portal gate." -p 1
slice shale-y41.7 "$B_Y41_7" "Validate capture edge cases and write troubleshooting" \
	"Cursor/hidden/resize/close/lock/scale/transform/hotplug and sustained SHM/DMA-BUF pass; docs/screen-capture.md lists multi-GPU/fps limits and troubleshooting; screencopy_smoke and ext_image_copy_smoke stay green." -p 1

B_Y41_8="shale-y9w.2 shale-y9w.3 shale-y41.3"
slice shale-y41.8 "$B_Y41_8" "Validate physical reconnect and same-EDID port moves" \
	"Physical disconnect/reconnect and same-EDID port move preserve promised roles/rings/floating/fullscreen reachability, scale/rotation and focus; record in the release-checklist Multi-monitor gate." -p 1
slice shale-y41.8 "$B_Y41_8" "Validate VT switch, suspend, kanshi and wlr-randr" \
	"VT switch and suspend/resume keep monitors and desktops; kanshi and wlr-randr profiles apply; record in the release-checklist Multi-monitor gate." -p 1

B_Y41_9="shale-bf9.11 shale-bf9.12 shale-bf9.10"
slice shale-y41.9 "$B_Y41_9" "Reproduce the freeze and old GPF with matched binaries" \
	"Match /proc/PID/exe hash and revisions; repeat cold grim/full-display share plus window creation; keep stacks/core/kernel/perf artifacts for the freeze and the old GPF separately; a reproduction or a recorded disposition exists." -p 1
slice shale-y41.9 "$B_Y41_9" "Measure performance against sway, swayfx and bspwm" \
	"Optimized CPU/RSS/PSS/GPU/frame data on identical workloads against sway/swayfx/bspwm+picom (test/performance_compare.py); numeric limits adopted in docs/roadmap.md; Lua startup at most 50 ms; 30-window Overview opens within 100 ms." -p 1

B_Y41_10="shale-y41.1 shale-y41.2 shale-y41.3 shale-y41.4 shale-y41.5 shale-y41.6 shale-y41.7 shale-y41.8 shale-y41.9 shale-y41.11 shale-7v6.5"
slice shale-y41.10 "$B_Y41_10" "Pass the fresh-install test of the exact candidate" \
	"Exact candidate on fresh Arch/greetd with empty config completes the terminal/window/desktop workflow and real portals; record in the release-checklist Fresh install gate." -p 1
slice shale-y41.10 "$B_Y41_10" "Pass the full-workday soak of the exact candidate" \
	"One working day with profiles/reload/autostart/idle/apps/capture on the exact candidate; record in the release-checklist Performance and soak gate." -p 1
bd update shale-y41.10 --acceptance "All gates in docs/release-checklist.md section 4 have dated identity, workload, raw artifacts, results and limits (NVIDIA may be 'not run' for 0.1); both child tasks are closed."

B_Y9W_3="shale-y9w.6 shale-y9w.1"
slice shale-y9w.3 "$B_Y9W_3" "Restore desktops after a stable-EDID reconnect on a new connector" \
	"A fabricated stable EDID reconnect on a new connector restores promised desktops and focus in contract_multimonitor." -p 1
slice shale-y9w.3 "$B_Y9W_3" "Keep windows reachable through repeated role changes" \
	"Repeated park/collapse/move/fallback-loss cycles keep windows reachable; parked focus rejects; permanent move restores only after reclaim; covered in contract_three_monitor." -p 1

B_43K_3="shale-43k.2"
slice shale-43k.3 "$B_43K_3" "Decide the profile API signature and promises" \
	"Record profile(name, opts) versus profile(kind, opts) and the effect/EasyMotion promises in docs/configuration-and-features.md." -p 2 -t decision
slice shale-43k.3 "$B_43K_3" "Test the Lua profile and startup lifecycles" \
	"test_lua_config loads each agreed profile and runs startup/reload API lifecycles, disconnected monitor config and once-only autostart checks." -p 2

B_Y9W_4="shale-bf9.5 shale-y9w.2 shale-7v6.2 shale-y9w.3"
slice shale-y9w.4 "$B_Y9W_4" "Report group status in queries" \
	"Switch one member alone and query the group; last-active desktop and declared mapping are distinct and correct (contract fragment in test/contract/)." -p 3
slice shale-y9w.4 "$B_Y9W_4" "Emit one event per group transition" \
	"Initial/live declarations and missing-to-live-to-park/collapse-to-restore emit one event per transition without breaking frozen formats (contract fragment in test/contract/)." -p 3

# ---------------------------------------------------------------------------
# 3. DECIDE: obsolete or stale tasks after MASTER.md retired.
# ---------------------------------------------------------------------------
# DECIDE: bf9.14 names scripts that no longer exist (sync-wiki-master.py, check-wiki.py).
bd close shale-bf9.14 --reason "MASTER.md retired in 0012; current status is in docs/roadmap.md and docs/features.md"
# DECIDE: y41.11 asks to update MASTER.md groups and wiki pages. Re-scope it to the public docs:
bd update shale-y41.11 --acceptance "A clean-account migration guide covers reload, groups and OBS; manuals and CHANGELOG.md link it; docs/configuration-and-features.md and docs/ipc.md match the code for Lua/IPC/events, ownership, groups and Overview; python3 scripts/check-docs.py passes."

# ---------------------------------------------------------------------------
# 4. Open tasks with no named test in their acceptance criteria (before step 2).
#    "Named test" means a test target, suite, script or command.
#    Add the test name when the task starts. Slices from step 2 name a test or a checklist gate.
# ---------------------------------------------------------------------------
# shale-y41.1  Validate fail-closed lock on real outputs (hardware)
# shale-y9w.6  Define fallback and last-output role policy
# shale-43k.6  Complete per-binding repeat inheritance
# shale-y9w.1  Share desktop transfer and history ownership
# shale-43k.4  Define Lua evaluation hang policy
# shale-43k.1  Validate the full Lua candidate before commit
# shale-43k.2  Preserve Lua and live state ownership on reload
# shale-bf9.8  Validate state files before mutation
# shale-bf9.9  Reject truncated names and payloads
# shale-bf9.6  Make JSON parsing strict and bounded ("direct parser units", no target name)
# shale-bf9.7  Validate configuration through one typed schema
# shale-bf9.3  Bound nonblocking IPC response queues
# shale-bf9.4  Enforce shared IPC framing limits
# shale-bf9.5  Use one checked JSON writer
# shale-bf9.1  Assert compositor exit in contract cleanup
# shale-bf9.2  Run behavioral gates on ordinary pull requests
# shale-mux.8  Share bounded modal action parsing
# shale-bf9.15 Apply the popup-parent NULL fix and delete its patch file ("registered test", no name)
# shale-bf9.16 Find why the cursor is hidden in Minecraft
# shale-bf9.14 Fix the stale MASTER.md statements (names scripts that no longer exist)
# shale-y41.10 Pass the exact-candidate fresh-install and soak matrix (fixed in step 2)
# shale-y41.9  Diagnose freezes and publish matched performance gates (fixed in step 2)
# shale-y41.7  Validate real capture and portal sessions (fixed in step 2)
# shale-y41.8  Validate physical monitor identity and role recovery (fixed in step 2)
# shale-y41.5  Validate affected-user IME, pointer lock and NVIDIA (hardware)
# shale-y41.2  Validate physical input configuration (hardware)
# shale-y41.3  Validate real window and output behavior (fixed in step 2)
# shale-y41.4  Validate selection, drag, idle and wake lifecycles (fixed in step 2)
# shale-9nc.10 Bound and reuse GPU release-wait ownership
# shale-2cc.2  Verify Overview target activation and dismissal
# shale-2cc.3  Keep visible Activities previews live
# shale-2cc.1  Reconcile Overview scope and rendering policies (decision)
# shale-y9w.2  Preserve the initiating monitor on group activation
# shale-y9w.3  Exercise role topology and stable-identity restore (fixed in step 2)
# shale-bf9.13 Add touch cancellation and fallback coverage ("registered fixture", no name)
# shale-bf9.11 Reconcile dependency provenance and fresh builds
# shale-bf9.12 Classify and register behavioral helpers
# shale-bf9.10 Introduce committed and pending geometry
# shale-y41.11 Reconcile historical plans and current reference docs
# shale-9nc.11 Preserve interrupted scratchpad animation continuity
# shale-9nc.9  Count effective blur visibility accurately
# shale-9nc.7  Reuse blur kernels for explicit strengths
# shale-9nc.8  Invalidate global reconciliation explicitly
# shale-9nc.6  Include scratchpads in window enumeration
# shale-9nc.3  Measure terminal and shell damage sources
# shale-9nc.4  Match concurrent scratchpad launches by identity
# shale-9nc.1  Keep client damage local through effects
# shale-9nc.2  Update only changed surface branches
# shale-2cc.6  Verify multi-surface preview fidelity
# shale-2cc.7  Log Overview lifecycle transitions
# shale-2cc.4  Render Overview labels and jump keys
# shale-2cc.5  Move Overview cards by dragging to desktops
# shale-y9w.4  Complete group status and transition reporting (fixed in step 2)
# shale-y9w.5  Reconcile direct Lua and IPC group operations
# shale-43k.5  Install portable first-run Lua defaults
# shale-43k.3  Reconcile profile APIs and Lua contract coverage (fixed in step 2)
# shale-mux.10 Consolidate daily-drive launch helpers ("shell syntax and lint", no command)
# shale-mux.5  Complete owned-store cleanup and startup unwind
# shale-mux.6  Extract a checked IPC subject parser
# shale-mux.7  Centralize focus and pointer-grab ownership
# shale-mux.3  Extract an IPC subject execution boundary
# shale-mux.4  Extract a narrow subsystem header
# shale-mux.2  Isolate border and feedback rendering
# shale-7v6.6  Add screenshot and clipboard IPC convenience operations
# shale-7v6.5  Ship the tested daily-driver application rules
# shale-9nc.13 Benchmark many overlapping backdrops
# shale-9nc.12 Finish synchronized workspace transitions
# shale-9nc.5  Expose workspace capture metadata
# shale-2cc.11 Add desktop creation and removal in Overview
# shale-2cc.10 Add scratchpad previews to Overview
# shale-2cc.9  Present parked and collapsed role previews
# shale-2cc.8  Add physical Overview gesture navigation
# shale-lcz.3  Add native zoom tween and toggle controls
# shale-lcz.1  Prove the native zoom rendering path
# shale-lcz.2  Render live cursor-centered native zoom
# shale-7v6.2  Extend JSON events without breaking subscribers
# shale-7v6.3  Define and implement sticky visibility
# shale-7v6.4  Animate inactive-window dim transitions
# shale-7v6.1  Add non-BSP layouts through the geometry seam
# shale-2cc.12 Decide and implement opt-in force-live previews

# ---------------------------------------------------------------------------
# 5. User decision 2026-11-12: open P0/P1 tasks outside the closure block the 0.1 gate.
# ---------------------------------------------------------------------------
for d in shale-bf9.2 shale-tah.4 shale-bf9.13 shale-bf9.16 shale-mux.1 shale-9nc.10; do
	bd dep add shale-y41.10 "$d"
done
