#!/usr/bin/env bash
set -euo pipefail
: "${1:?usage: 0004-beads.sh REPO_PATH}"
cd -- "$1"
# Run only against an initialized shale-prefix beads database. This creates new issues.
declare -A ids

ids[maintainability]=$( bd create maintainability -t epic -p 0 -l maintainability --description 'Complete the remaining maintainability units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[correctness-debt]=$( bd create correctness-debt -t epic -p 0 -l correctness-debt --description 'Complete the remaining correctness-debt units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[prd-lua-config]=$( bd create prd-lua-config -t epic -p 0 -l prd-lua-config --description 'Complete the remaining prd-lua-config units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[prd-workspace-groups]=$( bd create prd-workspace-groups -t epic -p 0 -l prd-workspace-groups --description 'Complete the remaining prd-workspace-groups units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[prd-native-zoom]=$( bd create prd-native-zoom -t epic -p 3 -l prd-native-zoom --description 'Complete the remaining prd-native-zoom units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[prd-overview]=$( bd create prd-overview -t epic -p 1 -l prd-overview --description 'Complete the remaining prd-overview units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[performance]=$( bd create performance -t epic -p 1 -l performance --description 'Complete the remaining performance units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[release-gates]=$( bd create release-gates -t epic -p 0 -l release-gates --description 'Complete the remaining release-gates units from audits 0001–0003. Follow the child acceptance checks and recorded gates.' --acceptance 'All child tasks are closed with the stated acceptance evidence.' --silent )
ids[ledger-features]=$( bd create ledger-features -t epic -p 3 -l ledger-features --description 'MASTER.md F-NN ledger features outside the PRDs: non-BSP layouts, richer events, sticky windows, animated dim, app rules catalogue, screenshot/clipboard IPC. Gated by the MASTER fix order.' --silent )
ids[M01]=$( bd create 'Share retained-buffer capture primitives' -t task -p 1 -l maintainability,buffers --description 'Sources: TD-17, TD-18, MAINT-1, MAINT-5, MAINT-10, OV-L275-NFR-3, OV-L386-AC-10. src/surface.c:508,584,643 and src/overview.c:253,339 duplicate capture ownership. Share property copy and retention; keep protocol listeners local.' --acceptance 'Tree, effects_damage, close and capture contracts pass; popup/subsurface replacement preserves crop, opacity and GPU dependencies; repeated Overview close releases all references.' --silent --parent "${ids[maintainability]}" )
ids[M02]=$( bd create 'Isolate border and feedback rendering' -t task -p 2 -l maintainability,model --description 'Sources: TD-17, MAINT-2. src/tree.c:2659,3029 mix model geometry with border and presel translation. Extract the renderer behind geometry inputs.' --acceptance 'Tree model fixture links without the border renderer; layout and pixel contracts keep the same geometry.' --silent --parent "${ids[maintainability]}" )
ids[M03]=$( bd create 'Extract an IPC subject execution boundary' -t task -p 2 -l maintainability,ipc --description 'Sources: TD-17, MAINT-3. src/ipc/dispatch.c:261,919,1359 combine validation, apply and event production. Extract one subject after bounded payload repair.' --acceptance 'Rejected subject commands leave state unchanged; accepted commands retain status and event order.' --silent --parent "${ids[maintainability]}" )
ids[M04]=$( bd create 'Extract a narrow subsystem header' -t task -p 2 -l maintainability,headers --description 'Sources: TD-17, MAINT-4. src/shale.h:1 exposes subsystem internals; src/overview_layout.h:1 provides the existing narrow API example. Extract one ownership boundary.' --acceptance 'A pure layout fixture includes only its narrow API and does not need unrelated protocol headers.' --silent --parent "${ids[maintainability]}" )
ids[M05]=$( bd create 'Complete owned-store cleanup and startup unwind' -t task -p 2 -l maintainability,lifecycle --description 'Sources: TD-17, TD-22, MAINT-6. src/config_lua.c:986,1217 and src/main.c:267 have broad apply/startup ownership and a no-op Lua finish. Define cleanup for each owned store.' --acceptance 'Repeated init/reload/finish and injected partial startup failures produce no sanitizer leaks or double frees.' --silent --parent "${ids[maintainability]}" )
ids[M06]=$( bd create 'Extract a checked IPC subject parser' -t task -p 2 -l maintainability,ipc --description 'Sources: TD-17, TD-20, MAINT-7. src/ipc/parse.c:168,680,877 contain large subject branches. Extract one branch after payload bounds are fixed.' --acceptance 'Existing subject syntax passes; oversized payloads and excess arguments fail explicitly.' --silent --parent "${ids[maintainability]}" )
ids[M07]=$( bd create 'Centralize focus and pointer-grab ownership' -t task -p 2 -l maintainability,input --description 'Sources: TD-17, TD-22, MAINT-8. src/seat.c:382,1038 and focused_toplevel writes in src/surface.c:2255, src/xwayland.c:132,159 and src/monitor.c:775 split focus ownership.' --acceptance 'Unmap, destroy and migration during a grab clear or restore valid keyboard and pointer focus.' --silent --parent "${ids[maintainability]}" )
ids[M08]=$( bd create 'Share bounded modal action parsing' -t task -p 0 -l maintainability,ipc --description 'Sources: TD-19, TD-21, MAINT-13. src/easymotion.c:456,476 and src/overview.c:176,200 duplicate substitution and tokenization. Share the bounded parser needed by TD-21.' --acceptance 'Overview and EasyMotion reject long text/excess arguments and handle spaces and braces under the same documented quoting policy.' --silent --parent "${ids[maintainability]}" )
ids[M09]=$( bd create 'Align internal names and house style' -t task -p 2 -l maintainability,style --description 'Sources: TD-20, HWP-L159. src/keybind.c:185 and src/surface.c:2185 retain shale_hkd_state and NODE names. Limit renames to the reviewed ownership slices.' --acceptance 'clang-format --dry-run --Werror passes for changed C files; the style guide states permitted prefixes without changing public terms.' --silent --parent "${ids[maintainability]}" )
ids[M10]=$( bd create 'Consolidate daily-drive launch helpers' -t task -p 2 -l maintainability,tooling --description 'Sources: TD-24, MAINT-15. scripts/clean_launch.sh:11 and test/phase4_tty_daily_drive.sh:6 plus its release variant duplicate launch flow. Classify helpers before consolidation.' --acceptance 'Shell syntax and lint pass; one parameterized helper rejects unsupported renderer choices and BUILD_ONLY has its documented effect.' --silent --parent "${ids[maintainability]}" )
ids[C01]=$( bd create 'Assert compositor exit in contract cleanup' -t task -p 0 -l correctness-debt,tests --description 'Sources: TD-10. test/contract_test.sh:35,93 kills leftovers without asserting the compositor exit status. Preserve failed exit evidence.' --acceptance 'An abort-on-quit fixture fails the harness; clean quit and reexec pass with lock and capture active.' --silent --parent "${ids[correctness-debt]}" )
ids[C02]=$( bd create 'Run behavioral gates on ordinary pull requests' -t task -p 0 -l correctness-debt,ci,tests --description 'Sources: TD-11. .github/workflows/ci.yml:1 leaves contracts workflow_dispatch-only; test/meson.build:238 defines behavioral cases. This is a planned CI change; implementation needs user approval.' --acceptance 'A failing contract blocks an ordinary pull request; failed renderer provisioning cannot produce a passing job; sanitizer checks run.' --silent --parent "${ids[correctness-debt]}" )
ids[C03]=$( bd create 'Bound nonblocking IPC response queues' -t task -p 0 -l correctness-debt,ipc --description 'Sources: TD-02. src/ipc/server.c:71,97 and src/ipc/subscribe.c:358 need nonblocking accepted FDs and bounded response/event queues.' --acceptance 'A stalled large-response reader cannot stop frames or a second query; partial writes resume and queue limits disconnect slow readers.' --silent --parent "${ids[correctness-debt]}" )
ids[C04]=$( bd create 'Enforce shared IPC framing limits' -t task -p 0 -l correctness-debt,ipc --description 'Sources: TD-03. src/ipc/server.c:130,148,154 and shalec/main.c:35 leave terminator, argv overflow, endian and resource-limit gaps.' --acceptance 'Unterminated and 65-argument frames reject; explicit little-endian byte fixtures pass in server and shalec.' --silent --parent "${ids[correctness-debt]}" )
ids[C05]=$( bd create 'Use one checked JSON writer' -t task -p 0 -l correctness-debt,ipc --description 'Sources: TD-04, TD-19, MAINT-11. src/ipc/query.c:19,54, src/ipc/state.c:16,39, src/ipc/subscribe.c:16,358 and src/ipc/dispatch.c:135 duplicate string growth and escaping.' --acceptance 'An independent JSON decoder accepts long query/state/event strings, every control byte, quotes and backslashes without truncation.' --silent --parent "${ids[correctness-debt]}" )
ids[C06]=$( bd create 'Make JSON parsing strict and bounded' -t task -p 0 -l correctness-debt,ipc --description 'Sources: TD-05. src/ipc/json_parse.c:275 and parse_string_raw/append_utf8 lack strict number/Unicode and resource policies.' --acceptance 'Direct parser units reject 01, 1., overflow, NUL, excessive nesting and node count; duplicate-key policy is tested; non-BMP text round trips.' --silent --parent "${ids[correctness-debt]}" )
ids[C07]=$( bd create 'Validate configuration through one typed schema' -t task -p 0 -l correctness-debt,config,decision --description 'Sources: TD-06, F-14. src/config.c:246,413 and src/input.c:151 validate only an input subset. Define types/ranges and reference metadata; F-14 stays deferred pending the stated decision.' --acceptance 'Lua and IPC reject unknown keys, bad colors, NaN, trailing text and unsupported overflow values without mutation; retain float-only policy unless a concrete failure and user decision unlock expansion.' --silent --parent "${ids[correctness-debt]}" )
ids[C08]=$( bd create 'Validate state files before mutation' -t task -p 0 -l correctness-debt,ipc,config --description 'Sources: TD-16. src/ipc/state.c:320,381,396 needs strict version/chord validation and a safe special-file policy.' --acceptance 'Negative/fractional versions, invalid chords/config and duplicate entries reject atomically; a FIFO request cannot block the session.' --silent --parent "${ids[correctness-debt]}" )
ids[C09]=$( bd create 'Reject truncated names and payloads' -t task -p 0 -l correctness-debt,ipc,config --description 'Sources: TD-21. src/config.c:254, src/config_lua.c:26,76 and src/ipc/dispatch.c:880 use unchecked fixed-buffer copies and flattened storage. Cover all fixed-size ingress paths.' --acceptance 'Oversized keys, names, rules and commands reject before mutation; space-containing rule values preserve semantics or fail clearly.' --silent --parent "${ids[correctness-debt]}" )
ids[C10]=$( bd create 'Introduce committed and pending geometry' -t task -p 1 -l correctness-debt,rendering --description 'Sources: TD-12. src/surface.c:2328,2333,2378 needs a bounded transaction boundary between layout requests and committed client geometry.' --acceptance 'A delayed-commit client has correct intermediate and settled resize/fullscreen frames with effects enabled and disabled; no one-pixel configure wiggle remains.' --silent --parent "${ids[correctness-debt]}" )
ids[C11]=$( bd create 'Reconcile dependency provenance and fresh builds' -t task -p 1 -l correctness-debt,build,decision --description 'Sources: TD-14, LUA-L87-1, LUP-L80-2, LUA-L204-No-new-external-runtime-dependencies, LUP-L212-2, LUP-L213, LUP-L219, LUP-L222. meson.build:52,59,77 and src/meson.build:14 repair probes/public headers; flake.nix buildInputs omits LuaJIT and package/check outputs. Resolve the original vendoring requirement before a build-system change; obtain required user approval.' --acceptance 'Record the system-versus-vendored LuaJIT decision; fresh system and fallback builds pass with recorded revisions; the Nix dev shell resolves LuaJIT and its intended checks/package outputs.' --silent --parent "${ids[correctness-debt]}" )
ids[C12]=$( bd create 'Classify and register behavioral helpers' -t task -p 1 -l correctness-debt,tests --description 'Sources: TD-25, MAINT-15. test/meson.build:238,566 and test/layer_shell_smoke.sh:1 show remaining inventory/registration gaps. Do not infer hardware passes from test definitions.' --acceptance 'Every helper is automatic, manual or retired; useful layer smoke appears in Meson introspection; independent role/reconnect and visual differential coverage is assigned and run.' --silent --parent "${ids[correctness-debt]}" )
ids[C13]=$( bd create 'Add touch cancellation and fallback coverage' -t task -p 1 -l correctness-debt,input,tests --description 'Sources: TD-25, MAINT-14. src/touch.c:1 has no dedicated registered touch case at test/meson.build:238. Add the discriminating behavioral fixture.' --acceptance 'A client observes correct touch IDs, multitouch, pointer fallback, cancellation and session-lock transitions in a registered fixture.' --silent --parent "${ids[correctness-debt]}" )
ids[C14]=$( bd create 'Add non-BSP layouts through the geometry seam' -t task -p 3 -l correctness-debt,feature,model --description 'Sources: F-01. src/tree.c:1 and src/surface.c:2328 do not establish a general non-BSP seam. Preserve core monocle and use the extracted model boundary.' --acceptance 'The new layout passes resize, focus and client-commit contracts through the tested layout-to-scene boundary.' --silent --parent "${ids[ledger-features]}" )
ids[C15]=$( bd create 'Extend JSON events without breaking subscribers' -t task -p 3 -l correctness-debt,feature,ipc --description 'Sources: F-06. src/ipc/subscribe.c:358,368 uses fixed frozen shapes. Expand only after transport, framing and JSON repairs pass.' --acceptance 'Versioned richer events decode fully under backpressure; frozen subscribers keep their current event shapes.' --silent --parent "${ids[ledger-features]}" )
ids[C16]=$( bd create 'Define and implement sticky visibility' -t task -p 3 -l correctness-debt,feature,decision --description 'Sources: F-08. src/surface.c:2185 has the rule flag, but full tree/monitor visibility is unproven. Reconcile specification before claiming the feature ships.' --acceptance 'Record the cross-desktop policy; a sticky client remains visible and input-reachable across desktop changes.' --silent --parent "${ids[ledger-features]}" )
ids[C17]=$( bd create 'Animate inactive-window dim transitions' -t task -p 3 -l correctness-debt,feature,rendering --description 'Sources: F-15. src/surface.c:1766 and src/scene_effects.c:35 have instant focus dim; src/idle.c:12 already owns idle/power fades. Add only the missing inactive-window transition.' --acceptance 'Focus changes fade inactive dim and retarget from its current value; session lock covers immediately without waiting for a fade.' --silent --parent "${ids[ledger-features]}" )
ids[L01]=$( bd create 'Validate the full Lua candidate before commit' -t task -p 0 -l prd-lua-config,config --description 'Sources: TD-07, LUA-L130-9, LUA-L198-Reload-atomicity:, LUP-L93-7, LUP-L141-Stage-4a-—-Lua-VM-core, LUP-L201, LUP-L225-3, LUP-L226, LUP-L228, LUP-L234, LUP-L241. src/config_lua.c:985,1053,1066,1206 clears stores before bind rejection. Validate proposed cross-references before any live removal and roll back failed apply.' --acceptance 'Invalid chords and late invalid config preserve every old store; same-file role references and bad-startup fallback pass; no partially applied candidate is observable.' --silent --parent "${ids[prd-lua-config]}" )
ids[L02]=$( bd create 'Preserve Lua and live state ownership on reload' -t task -p 0 -l prd-lua-config,config --description 'Sources: TD-07, LUA-L138-11, LUA-L142-12, HWG-L56-4, LUA-L223-4, LUP-L95-8, HWG-L152-7. src/config.c:247,279 and src/config_lua.c:1053,1057 reset shared stores and can overwrite live state. Preserve full-replace only for Lua-owned entries.' --acceptance 'Remove Lua keys/profiles/roles then reload; prior defaults/live layers are restored and separate IPC-owned entries survive according to the recorded ownership rule; restart behavior is tested.' --silent --parent "${ids[prd-lua-config]}" )
ids[L03]=$( bd create 'Reconcile profile APIs and Lua contract coverage' -t task -p 2 -l prd-lua-config,config,decision,tests --description 'Sources: TD-28, LUA-L118, LUP-L112-12, LUP-L126-17, LUP-L147-Stage-4b-—-profile()/monitor()/autostart{}, LUA-L46-2, LUA-L109-7, LUP-L90-6, LUP-L322, LUP-L324-9, LUP-L325, LUP-L329, LUP-L333, LUP-L337, LUP-L345-10, LUP-L346, LUP-L348, LUP-L353, LUP-L357, LUP-L361, LUP-L366, LUP-L369, LUP-L375, LUP-L490, LUP-L494, LUP-L498, LUP-L501, LUP-L504, LUP-L507. src/config_lua.c:440,774,937 and test/test_lua_config.c:125,348 diverge from the original API and omit lifecycle cases. Preserve named animation profiles while settling the public contract.' --acceptance 'Record profile(name, opts) versus profile(kind, opts) and effect/EasyMotion promises; load each agreed profile; run startup/reload API lifecycles, disconnected monitor config and once-only autostart checks.' --silent --parent "${ids[prd-lua-config]}" )
ids[L04]=$( bd create 'Define Lua evaluation hang policy' -t task -p 0 -l prd-lua-config,config,decision --description 'Sources: TD-07, LUA-L201-Crash-isolation:. src/config_lua.c:883 catches runtime errors, but protected evaluation alone does not limit execution time. Decide the policy before changing evaluation behavior.' --acceptance 'Record the user-approved nonterminating-script policy; throwing and nonterminating startup/reload cases meet it without an unbounded compositor hang.' --silent --parent "${ids[prd-lua-config]}" )
ids[L05]=$( bd create 'Install portable first-run Lua defaults' -t task -p 2 -l prd-lua-config,config,packaging --description 'Sources: TD-15, LUA-L50-3, LUA-L95-4, LUA-L52-4, LUP-L119-14, OV-L263-FR-D2, LUA-L210-1, LUA-L213-4, LUA-L218-1. src/config_lua.c:142,1177 and meson.build:121,131 provide embedded foot defaults but no installed portable init.lua. Keep external auth/notification/lock responsibilities explicit; obtain approval before build changes.' --acceptance 'A staged install includes the portable default init.lua; an empty/bad user config can launch a terminal, move/close windows and create/switch desktops; example includes Overview bind and two working tunables.' --silent --parent "${ids[prd-lua-config]}" )
ids[L06]=$( bd create 'Complete per-binding repeat inheritance' -t task -p 0 -l prd-lua-config,input,config --description 'Sources: TD-09. src/config.c:87, test/contract/config.sh:21,80 and src/keybind.c:202 show the default fix is done. Implement only the remaining daily-driver repeat behavior after selection/focus checks.' --acceptance 'Global/local inheritance, partial overrides, explicit disable, invalid rollback and modal/lock cancellation pass; preserve the repaired zero default.' --silent --parent "${ids[prd-lua-config]}" )
ids[W01]=$( bd create 'Share desktop transfer and history ownership' -t task -p 0 -l prd-workspace-groups,model --description 'Sources: TD-08, TD-19, TD-22, MAINT-12, HWG-L74-16, HWP-L20, HWP-L22, HWP-L23, HWP-L32-3, HWP-L60, HWP-L62, HWP-L64, HWP-L65, HWP-L66, HWP-L67, HWP-L68, HWP-L69, HWP-L70, HWP-L71, HWP-L72, HWP-L73, HWP-L74, HWP-L75, HWP-L76, HWP-L83, HWP-L84, HWP-L89, HWP-L108, HWP-L113, HWP-L128. src/workspace_group.c:263,299,369, src/monitor.c:828, src/tree.c:1040 and src/history.c:1 split fallback, migration and history. Reuse the transfer primitive and define the history owner.' --acceptance 'Park/collapse/move tiled, floating and fullscreen clients across unequal outputs; scene parents, geometry, rings and focus remain valid; independent fixtures do not share history.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[W02]=$( bd create 'Preserve the initiating monitor on group activation' -t task -p 1 -l prd-workspace-groups,model --description 'Sources: TD-31, HWG-L18-2, HWG-L67-11, HWG-L70-14, HWG-L105-2, HWG-L107-4, HWG-L108-5, HWG-L109-6, HWG-L128-1, HWG-L130-3, HWG-L146-1. src/workspace_group.c:561,612,614 focuses every member in turn. Preserve the initiating monitor and cover the exact 1-to-3-to-1 case.' --acceptance 'From each of three outputs switch empty and populated groups, launch and move a client; initiating live output stays active, nonmembers stay unchanged and unplug fallback is deterministic.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[W03]=$( bd create 'Exercise role topology and stable-identity restore' -t task -p 1 -l prd-workspace-groups,model,tests --description 'Sources: TD-08, TD-25, HWG-L98-Testability, HWG-L20-4, HWG-L73-15, HWG-L76-18, HWG-L19-3, HWG-L75-17, HWG-L77-19, HWG-L96-Determinism, HWG-L97-No-data-loss, HWG-L104-1, HWG-L106-3, HWG-L112-1, HWG-L113-2, HWG-L114-3, HWG-L115-4, HWG-L118-1, HWG-L119-2, HWG-L120-3, HWG-L123-1, HWG-L124-2, HWG-L129-2, HWG-L147-2, HWG-L148-3, HWG-L149-4, HWG-L154-9, HWP-L17, HWP-L18, HWP-L19, HWP-L21, HWP-L24, HWP-L31-2, HWP-L143, HWP-L144, HWP-L145, HWP-L149, HWP-L150, HWP-L151, HWP-L152, HWP-L153, HWP-L154, HWP-L155, HWP-L156, HWP-L157, NEXT-L128-3, NEXT-L134-4, NEXT-L209-7. test/contract/group.sh:8 omits stable-identity reconnect; src/workspace_group.c:252,394,457 and src/output.c:383,388 need lifecycle acceptance.' --acceptance 'Fabricated stable EDID reconnects on a new connector restore promised desktops/focus; repeated park/collapse/move/fallback-loss cycles retain reachable windows; parked focus rejects and permanent move restores only after reclaim.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[W04]=$( bd create 'Complete group status and transition reporting' -t task -p 2 -l ipc,model,prd-workspace-groups --description 'Sources: HWG-L21-5, HWG-L84-22, HWG-L85-23, HWG-L86-24, HWP-L127, HWP-L129, HWP-L130, HWP-L131. src/ipc/query.c:627 emits the declared mapping. Track actual last-active state or record an explicit user-approved contract revision. src/ipc/subscribe.c:96,223 and src/ipc/query.c:799 have terse events but no role/group report extension. Use the accepted richer-event compatibility boundary.' --acceptance 'Switch one member independently and query the group; last-active desktop and declared mapping are distinguishable and correct under the agreed contract. Initial/live declarations and missing-to-live-to-park/collapse-to-restore emit one event per transition; report status reflects role/group changes without breaking frozen formats.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[W05]=$( bd create 'Reconcile direct Lua and IPC group operations' -t task -p 2 -l prd-workspace-groups,config,decision --description 'Sources: HWG-L22-6, HWG-L80-20, HWG-L89-25, HWG-L125-3, HWP-L33-4, HWP-L86, HWP-L87, HWP-L88, HWP-L90, HWP-L91, HWP-L92, HWP-L93, HWP-L94, HWP-L116, HWP-L117, HWP-L118, HWP-L119, HWP-L120, HWP-L121, HWP-L122, HWP-L123, HWP-L124, HWP-L125. src/config_lua.c:774 registers declarations; src/ipc/dispatch.c:1174 and src/workspace_group.c:457 expose runtime operations. Shell execution from Lua does not prove API parity.' --acceptance 'Record the accepted parity matrix; Lua and IPC can perform every adopted activation, policy-update and reclaim operation, including disconnected declarations.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[W06]=$( bd create 'Define fallback and last-output role policy' -t task -p 0 -l prd-workspace-groups,model,decision --description 'Sources: HWG-L58-6, HWG-L92-26, HWG-L99-Consistency-with-Stage-4b, HWG-L153-8, HWP-L82. src/config_lua.c:646 allows missing fallback; src/monitor.c:641 dispatches role policy before ordinary last-output handling. Preserve the later parallel-store choice at src/workspace_group.c:6.' --acceptance 'Record the accepted parallel-store and zero-output contracts; Lua/IPC reject missing required fallbacks; removing the last output under every policy retains a valid placeholder and all clients.' --silent --parent "${ids[prd-workspace-groups]}" )
ids[Z01]=$( bd create 'Prove the native zoom rendering path' -t task -p 3 -l prd-native-zoom,feature,decision,rendering --description 'Sources: F-02, ZOOM-L81-FR-R2, ZOOM-L167-1, ZOOM-L170-2, ZOOM-L54-5, ZOOM-L157-NFR-1. prd-native-zoom.md:81,167,170 leaves rendering and sequencing open; src/overview.c:339 and src/surface.c:584 provide snapshots, not a zoom controller.' --acceptance 'Record a viable pinned-wlroots/SceneFX spike, subject/verb choice, capture/lock/input policy and disabled-path measurement; add no custom protocol, shader, fork or external process.' --silent --parent "${ids[prd-native-zoom]}" )
ids[Z02]=$( bd create 'Render live cursor-centered native zoom' -t task -p 3 -l prd-native-zoom,feature,rendering --description 'Sources: F-02, ZOOM-L39-1, ZOOM-L77-FR-R1, ZOOM-L103-FR-R3, ZOOM-L108-FR-R4, ZOOM-L116-FR-C1, ZOOM-L121-FR-C2, ZOOM-L160-NFR-2, ZOOM-L51-4. prd-native-zoom.md:39,77,103,108,116,121,160 has no implementation in src/test/contrib per audit 0002. Use the approved render-only input/capture policy.' --acceptance 'Scoped cursor.zoom_factor defaults to 1 and rejects values below 1; raw changes apply instantly; focused-output zoom follows the cursor through transforms/scales; lock and EasyMotion hit testing stay correct; factor 1 adds no render pass or measured frame cost.' --silent --parent "${ids[prd-native-zoom]}" )
ids[Z03]=$( bd create 'Add native zoom tween and toggle controls' -t task -p 3 -l prd-native-zoom,feature,rendering,decision --description 'Sources: F-02, ZOOM-L43-2, ZOOM-L48-3, ZOOM-L128-FR-A1, ZOOM-L136-FR-A2, ZOOM-L141-FR-A3, ZOOM-L147-FR-A4, ZOOM-L176-3. prd-native-zoom.md:43,48,128,136,141,147 specifies native animation and an optional event. Resolve the event decision without changing frozen payloads implicitly.' --acceptance 'One compositor IPC call animates a target with existing easing/duration vocabulary; default toggle goes 1-to-2-to-1; document optional event disposition and command errors; compare active and disabled frame timing.' --silent --parent "${ids[prd-native-zoom]}" )
ids[O01]=$( bd create 'Reconcile Overview scope and rendering policies' -t task -p 1 -l prd-overview,decision --description 'Sources: TD-28, TD-30, OV-L28-1, OV-L144-FR-B1, OV-L151-FR-B3, OV-L415-1, OV-L421-2, OV-L425-3, OV-L430-4, OV-L436-5, OV-L439-6, OV-L442-7, OV-L444-8, OV-L95-FR-S1, OV-L147-FR-B2, OV-L400. src/overview.c:1186 exceeds focused-monitor v1; src/config.c:107,114 defaults differ. Audit 0002 retains eight original open questions; reconcile them against current MASTER scope before further UX changes.' --acceptance 'Record adopted connected-monitor scope, blur/label defaults, scaling/fullscreen/layer policy, release ordering, relayout and close affordance; retain deferred phases and unresolved historical provenance explicitly.' --silent --parent "${ids[prd-overview]}" )
ids[O02]=$( bd create 'Verify Overview target activation and dismissal' -t task -p 1 -l prd-overview,tests,input --description 'Sources: TD-30, OV-L182-FR-Sel2, OV-L196-FR-I2, OV-L199-FR-I3, OV-L281-NFR-5, PERF-13, OV-L292-1, OV-L295-3, OV-L300-1, OV-L302-2, OV-L308-1, OV-L309-2, OV-L310-3, OV-L313-1, OV-L320-1, OV-L327-1, OV-L328-2, OV-L370-AC-4, OV-L373-AC-5. src/overview.c:1254,1306,1391,1418,1450,1539 has pending selection but lacks complete behavioral evidence. Check final client focus and visible desktop, not only IPC success.' --acceptance 'Enter/click/modifier-release activate the actual selected client and desktop across empty desktops, destroyed targets and hotplug; Escape restores focus; Activities keyboard navigation reaches each workspace strip item.' --silent --parent "${ids[prd-overview]}" )
ids[O03]=$( bd create 'Keep visible Activities previews live' -t task -p 1 -l prd-overview,rendering --description 'Sources: TD-30, OV-L131-FR-P4, OV-L359-AC-1, OV-L383-AC-9. src/overview.c:1457,1539,1668 has dirty reconciliation, but MASTER retains the static-preview observation. Trace commit through capture replacement.' --acceptance 'A visible clock/video changes across several captured frames without reopening Overview; dirty source commits replace retained buffers and schedule frames; hidden clients are not forced to repaint.' --silent --parent "${ids[prd-overview]}" )
ids[O04]=$( bd create 'Render Overview labels and jump keys' -t task -p 2 -l prd-overview,rendering,input --description 'Sources: TD-30, OV-L31-2, OV-L102-FR-S3, OV-L112-FR-S6, OV-L193-FR-I1, OV-L230-FR-C1, NEXT-L154-2, OV-L39-5, OV-L244-FR-C3, OV-L293-2, OV-L314-2, OV-L363-AC-2, NEXT-L210-8. src/overview.c:29,370,540,1296 lacks title/name drawing and arbitrary jump lookup; src/config.c:103,114 has tunables without consumers. Implement the shared label-rendering work.' --acceptance 'Each card has a unique configurable jump key; typing it focuses that client; section identity/title/icon and label/font tunables follow the reconciled policy and defaults.' --silent --parent "${ids[prd-overview]}" )
ids[O05]=$( bd create 'Move Overview cards by dragging to desktops' -t task -p 2 -l prd-overview,input,rendering --description 'Sources: TD-30, OV-L215-FR-Ops2, OV-L221-FR-Ops3, OV-L224-FR-Ops4, NEXT-L163-3, OV-L34-3, OV-L321-2, OV-L323-3, OV-L378-AC-7. src/overview.c:1391,1418 has no drag state or move path; src/overview.c:192,1450 already uses IPC for other actions. Add one complete drag interaction.' --acceptance 'A drag ghost follows the pointer and highlights valid sections; drop moves via existing internal IPC/tree operations and regroups without closing Overview; cancel/destroy/hotplug clears drag state.' --silent --parent "${ids[prd-overview]}" )
ids[O06]=$( bd create 'Verify multi-surface preview fidelity' -t task -p 2 -l prd-overview,rendering,tests --description 'Sources: TD-30, OV-L122-FR-P2, NEXT-L148-1, OV-L284-NFR-6, OV-L381-AC-8, OV-L397-AC-14. src/overview.c:246,430 transforms retained buffers; test/contract/overview.sh does not prove all visual fidelity or inactive regressions. Record the current rendering-spike result.' --acceptance 'Popup/subsurface previews retain proportional geometry without client resize; fullscreen and transformed-output captures match intermediate/settled expectations; Overview-inactive tiling/focus/scratchpad/EasyMotion/animation contracts pass unchanged.' --silent --parent "${ids[prd-overview]}" )
ids[O07]=$( bd create 'Log Overview lifecycle transitions' -t task -p 2 -l prd-overview,diagnostics --description 'Sources: TD-30, OV-L286-NFR-7. src/overview.c:192 logs action errors; audit 0002 found no activation/dismissal log. Add only the missing lifecycle diagnostics; TD-23 itself is done.' --acceptance 'Open, dismiss and failed action each produce the documented log at the appropriate level under normal/debug controls.' --silent --parent "${ids[prd-overview]}" )
ids[O08]=$( bd create 'Add physical Overview gesture navigation' -t task -p 3 -l prd-overview,feature,hardware --description 'Sources: F-03, OV-L402-P2-1. src/gestures.c:98,125 forwards client gestures but does not implement the deferred Overview gestures. Complete the core interaction first.' --acceptance 'Record the dated gesture scope decision; physical four-finger toggle has continuous progress, three-finger section navigation works and lock cancels safely.' --silent --parent "${ids[prd-overview]}" )
ids[O09]=$( bd create 'Present parked and collapsed role previews' -t task -p 3 -l prd-overview,feature --description 'Sources: F-09, OV-L405-P2-2. src/overview.c:339 and src/workspace_group.c:299 lack dedicated missing-role presentation. Preserve the distinction from existing connected-monitor collection.' --acceptance 'Park/collapse/reconnect sections expose reachable targets and restore only state promised by the accepted role policy.' --silent --parent "${ids[prd-overview]}" )
ids[O10]=$( bd create 'Add scratchpad previews to Overview' -t task -p 3 -l prd-overview,feature --description 'Sources: F-10, OV-L408-P2-3. src/overview.c:1254 and src/scratchpad.c:1 lack the deferred scratchpad-preview interaction. Reuse enumeration and retained-buffer ownership.' --acceptance 'Shown/hidden scratchpad previews have stable identity, safe selection and teardown; focus follows the documented policy.' --silent --parent "${ids[prd-overview]}" )
ids[O11]=$( bd create 'Add desktop creation and removal in Overview' -t task -p 3 -l prd-overview,feature --description 'Sources: F-10, OV-L409-P2-4. src/overview.c:1254 has no deferred desktop-edit path. Use existing internal operations and preserve core desktop invariants.' --acceptance 'Create/remove desktops inside Overview with valid rings, reachable clients, safe focus and teardown.' --silent --parent "${ids[prd-overview]}" )
ids[O12]=$( bd create 'Decide and implement opt-in force-live previews' -t task -p 4 -l prd-overview,feature,decision --description 'Sources: F-11, OV-L410-P2-5. src/overview.c:1457,1668 retains dirty captures, which is not forced hidden repaint. Keep the original deferral until policy is adopted.' --acceptance 'Record the user-adopted hidden-preview policy; ordinary Overview does not force hidden repaint; only explicit opt-in produces the promised hidden live frames with measured cost.' --silent --parent "${ids[prd-overview]}" )
ids[P01]=$( bd create 'Keep client damage local through effects' -t task -p 2 -l performance,rendering,hardware --description 'Sources: PERF-6. src/surface.c:49,109 still resets helper opacity and invalidates transforms on every commit; src/scene_effects.c:155 only avoids contained crop. Repair the demonstrated amplification.' --acceptance 'Real 8x16 damage at opacity 0.8 with CSD stays local; record damaged pixels and GPU time before/after.' --silent --parent "${ids[performance]}" )
ids[P02]=$( bd create 'Update only changed surface branches' -t task -p 2 -l performance,rendering --description 'Sources: PERF-7. src/surface.c:116,218,257 walks whole trees and all surfaces. Replace repeated hierarchy search with owned branch mapping and precise invalidation.' --acceptance 'Nested 1/10/100-surface fixtures count visits; one child commit does not visit all surface/buffer pairs.' --silent --parent "${ids[performance]}" )
ids[P03]=$( bd create 'Measure terminal and shell damage sources' -t task -p 2 -l performance,hardware,measurement --description 'Sources: PERF-9, PERF-29. contrib/quickshell/services/Shale.qml:71 has helpers, not widget measurements; src/surface.c:109 cannot infer client pixel changes. Distinguish app-originated damage from compositor amplification.' --acceptance 'Measure each named widget and quiet terminal alone; record dimensions, incoming commits/damage per second and matched baseline; bound redraws where the evidence permits.' --silent --parent "${ids[performance]}" )
ids[P04]=$( bd create 'Match concurrent scratchpad launches by identity' -t task -p 2 -l performance,model --description 'Sources: PERF-10. src/scratchpad.c:50,186 consumes the oldest pending launch. Match the promised profile to its client identity/token.' --acceptance 'Launch profiles A and B, map B first and verify each receives its own profile; unmatched/cancelled launches remain safe.' --silent --parent "${ids[performance]}" )
ids[P05]=$( bd create 'Expose workspace capture metadata' -t task -p 3 -l performance,feature,rendering,decision --description 'Sources: PERF-11. src/surface.c:2533 supplies per-toplevel capture and src/overview.c:339 captures cards internally. Settle the public interface within MASTER exclusions before implementation.' --acceptance 'Under an adopted scope-compliant interface, a shell client enumerates/captures a workspace with stacking, wallpaper and geometry metadata; no custom protocol is introduced.' --silent --parent "${ids[performance]}" )
ids[P06]=$( bd create 'Include scratchpads in window enumeration' -t task -p 2 -l performance,ipc --description 'Sources: PERF-12. src/ipc/query.c:393 uses managed nodes, while src/scratchpad.c:184 has separate entries. Extend enumeration without losing stable identity.' --acceptance 'query --windows returns both shown and hidden scratchpads with stable IDs and correct membership.' --silent --parent "${ids[performance]}" )
ids[P07]=$( bd create 'Reuse blur kernels for explicit strengths' -t task -p 2 -l performance,rendering --description 'Sources: PERF-15. src/fx.c:100,254 restricts cache to full-strength policy and updates the global fractional radius. Preserve conservative live-blur semantics.' --acceptance 'Repeated unchanged strength-7 frames reuse the kernel while independent overlap screenshots remain correct.' --silent --parent "${ids[performance]}" )
ids[P08]=$( bd create 'Invalidate global reconciliation explicitly' -t task -p 2 -l performance,rendering,model --description 'Sources: PERF-16, TD-17, TD-25, MAINT-9. src/output.c:659,676 still performs shell/idle/DnD/transient global work per frame; workspace publication already has scheduling. Move refreshes to explicit invalidation in tested slices.' --acceptance 'In a two-output static fixture unrelated frames neither scan all windows nor schedule workspace reconciliation; activation/lock/urgency contracts pass.' --silent --parent "${ids[performance]}" )
ids[P09]=$( bd create 'Count effective blur visibility accurately' -t task -p 2 -l performance,measurement --description 'Sources: PERF-17. src/output.c:574,719 already separates some counters; src/ipc/dispatch.c:1581 and src/ipc/query.c:881 count enabled nodes without complete ancestor visibility.' --acceptance 'A hidden ancestor excludes a blur node; a no-op frame increments handler/commit counts but not rendered frames; GPU timing stays separately labelled.' --silent --parent "${ids[performance]}" )
ids[P11]=$( bd create 'Bound and reuse GPU release-wait ownership' -t task -p 1 -l buffers,performance --description 'Sources: PERF-26, PERF-25. src/syncobj.c:78 retains failed waits until shutdown. Add bounded recovery without weakening synchronization ownership. src/syncobj.c:69 allocates one sync_wait per sampled release. Measure before pooling/deduplication and preserve release dependencies.' --acceptance 'Inject waiter initialization failure; retained memory reaches a bounded plateau and no buffer is reused before GPU completion. Multi-output snapshot churn allocates fewer wait records; every buffer remains retained until its final GPU read completes.' --silent --parent "${ids[performance]}" )
ids[P12]=$( bd create 'Preserve interrupted scratchpad animation continuity' -t task -p 2 -l performance,rendering --description 'Sources: PERF-18. src/scratchpad.c:128 and src/surface.c:861 split entry-transition ownership. Retarget from the current sampled state.' --acceptance 'Reverse hide/show halfway; sampled geometry and opacity stay continuous within stated pixel/float tolerance.' --silent --parent "${ids[performance]}" )
ids[P13]=$( bd create 'Finish synchronized workspace transitions' -t task -p 3 -l performance,feature,rendering,hardware --description 'Sources: F-07, HWG-L68-12. src/animation.c:1, src/animation_profile.c:1 and src/overview.c:1668 provide hooks but no full workspace-transition acceptance; src/workspace_group.c:612 has no physical presentation proof.' --acceptance 'Capture intermediate/settled transitions on two physical outputs; starts are synchronized and focus/geometry remain correct within measured frame budgets.' --silent --parent "${ids[performance]}" )
ids[P14]=$( bd create 'Benchmark many overlapping backdrops' -t task -p 3 -l performance,rendering,measurement --description 'Sources: PERF-30. src/fx.c:346,718 walks actual scene geometry for each path. Keep this evidence-gated optimization separate from proven cache repairs.' --acceptance 'Benchmark 10/100/1000 overlapping nodes; adopt an index/dependency cache only if visit count improves and restack/move never leaves stale pixels.' --silent --parent "${ids[performance]}" )
ids[R01]=$( bd create 'Validate fail-closed lock on real outputs' -t task -p 0 -l release-gates,hardware,security --description 'Sources: TD-01, NEXT-L65-4. src/session_lock.c:15,84 and test/session_lock_contract.py provide source support, not physical acceptance. Save build/device identity and artifacts.' --acceptance 'Crash swaylock/hyprlock on physical outputs; desktop remains covered and input/capture stay locked through output hotplug and client death.' --silent --parent "${ids[release-gates]}" )
ids[R02]=$( bd create 'Validate physical input configuration' -t task -p 1 -l release-gates,hardware,input --description 'Sources: TD-32. src/input.c:44,79,151 and test/meson.build:8 have implementation/unit evidence. Complete daily step 5 on actual devices.' --acceptance 'Real touchpad and two keyboards show requested layout/repeat/tap/scroll through reload/hotplug; invalid reload preserves settings; unsupported capabilities are safe; physical touch/tablet cancellation passes.' --silent --parent "${ids[release-gates]}" )
ids[R03]=$( bd create 'Validate real window and output behavior' -t task -p 1 -l release-gates,hardware,rendering --description 'Sources: TD-33, TD-36, F-05, NEXT-L48-2, NEXT-L204-2. src/surface.c:2036,2521,2692, src/main.c:352,385,546, src/output.c:493 and src/output_management.c:82 have repairs but physical real-client evidence remains. Check intermediate and settled effects frames.' --acceptance 'Browser/mpv tiled/floating fullscreen and restore, delayed unsaved Cancel/Save/Discard, GTK/Ghostty/Wine popups and layer focus pass; registry advertises globals once; EDID refresh, mixed scale/rotation, atomic bad-scale rejection and X11 startup with/without startup command pass.' --silent --parent "${ids[release-gates]}" )
ids[R04]=$( bd create 'Validate selection, drag, idle and wake lifecycles' -t task -p 1 -l release-gates,hardware,security,decision --description 'Sources: TD-34, TD-35, LUA-L158-16, LUP-L99-9, LUP-L150-Stage-4c-—-idle{}, LUP-L403, LUP-L405-12, LUP-L406, LUP-L411, LUP-L415, LUP-L419. src/dnd.c:75,143, src/main.c:168,215, src/protocols.c:57,98,146,366 and src/idle.c:165 have source support. Audit 0002 retains ext-idle-notify versus internal event-loop timer divergence. Preserve immediate TD-34 isolation investigation in baseline evidence.' --acceptance 'Real middle paste/file/text DnD survives source/target death and lock; restricted globals reject sandboxed clients; visible playback inhibits and hidden/closed playback follows policy; explicit lock, multi-output wake and suspend/resume work; record the idle timer-architecture decision.' --silent --parent "${ids[release-gates]}" )
ids[R05]=$( bd create 'Validate affected-user IME, pointer lock and NVIDIA' -t task -p 1 -l release-gates,hardware,input --description 'Sources: TD-37. src/constraints.c:21, src/text_input.c:68, src/input_method.c:55, src/syncobj.c:149 and src/main.c:172 implement policy/lifecycles. Keep the NVIDIA pre-stable gate; move affected-user checks earlier only by an explicit recorded decision.' --acceptance 'Real IME preedit/commit survives focus changes; Blender pointer lock escapes/unlocks; virtual keyboard allow/deny works; proprietary NVIDIA triple-output Wayland/Xwayland Vulkan, explicit sync, VT and monitor transitions have dated driver/GPU/build artifacts.' --silent --parent "${ids[release-gates]}" )
ids[R06]=$( bd create 'Complete package defaults, manuals and CLI behavior' -t task -p 2 -l release-gates,packaging --description 'Sources: TD-26, TD-27, NEXT-L189-3. shalec/main.c:193 conflates read errors with EOF; meson.build:121,131 already installs session/portal integration, while manuals/packages/defaults and flake.nix package outputs remain. Obtain approval before build changes. Define portable session activation requirements without assuming systemd on Artix.' --acceptance 'cli_contract and injected subscription EINTR/read failure distinguish EOF/error; exact staged install/source manifests include approved defaults, manuals, session/portal files and package outputs; no developer paths leak.' --silent --parent "${ids[release-gates]}" )
ids[R07]=$( bd create 'Validate real capture and portal sessions' -t task -p 1 -l release-gates,hardware,capture --description 'Sources: F-13, TD-27, TD-36, NEXT-L71-5, NEXT-L206-4, NEXT-L40-1, NEXT-L203-1. meson.build:131, contrib/xdg-desktop-portal-wlr/config:1 and test/ext_image_copy_smoke.sh:1 do not establish real PipeWire/portal acceptance. Validate session activation and file picker from package-only login.' --acceptance 'Exact packaged session runs grim cold-idle capture and OBS/browser/video-call monitor/window share; cursor/hidden/resize/close/lock/scale/transform/hotplug and sustained SHM/DMA-BUF pass; record multi-GPU/fps limitations and troubleshooting.' --silent --parent "${ids[release-gates]}" )
ids[R08]=$( bd create 'Validate physical monitor identity and role recovery' -t task -p 1 -l release-gates,hardware,model --description 'Sources: TD-08, TD-25, F-05, NEXT-L116-1, NEXT-L134-4. src/output.c:383 and src/workspace_group.c:299,394,457 have no physical port-move acceptance. Keep synthetic reconnect evidence distinct.' --acceptance 'Physical disconnect/reconnect and same-EDID port move preserve promised roles/rings/floating/fullscreen reachability, scale/rotation and focus; VT/suspend plus kanshi/wlr-randr pass.' --silent --parent "${ids[release-gates]}" )
ids[R09]=$( bd create 'Diagnose freezes and publish matched performance gates' -t task -p 1 -l release-gates,hardware,measurement,decision --description 'Sources: TD-13, TD-29, PERF-28, LUA-L194-Startup-cost:, OV-L268-NFR-1, OV-L271-NFR-2, NEXT-L91-1, NEXT-L97-2, NEXT-L101-3, NEXT-L106-4, NEXT-L207-5. src/fx.c:98, src/main.c:564 and test/performance_compare.py:1 plus test/perf_capture_release.sh:1 cannot establish current live outcomes. Give the freeze an actionable disposition; do not equate the later X11 lifetime repair with the old libwayland GPF.' --acceptance 'Match /proc/PID/exe hash and revisions; repeat cold grim/full-display share plus window creation; retain stacks/core/kernel/perf artifacts for freeze and old GPF separately; compare optimized CPU/RSS/PSS/GPU/frame data against sway/swayfx/bspwm+picom on identical workloads; adopt numeric limits; Lua startup overhead is at most 50 ms and 30-window Overview opens within 100 ms with measured live refresh.' --silent --parent "${ids[release-gates]}" )
ids[R10]=$( bd create 'Pass the exact-candidate fresh-install and soak matrix' -t task -p 1 -l release-gates,hardware,packaging --description 'Sources: TD-27, TD-25, NEXT-L196-4, NEXT-L80-6, NEXT-L208-6. test/session_packaging.py:1, meson.build:121 and .wiki/MASTER.md:548 do not prove fresh-install/hardware acceptance. An unavailable environment stays not run; no release/tag is authorized by this plan.' --acceptance 'Exact candidate on fresh Arch/greetd with empty config completes terminal/window/desktop workflow, real portals and full-workday profiles/reload/autostart/idle/apps/capture soak; all eight MASTER release-matrix gates have dated identity, workload, raw artifacts, results and limits.' --silent --parent "${ids[release-gates]}" )
ids[R11]=$( bd create 'Ship the tested daily-driver application rules' -t task -p 3 -l release-gates,hardware,config --description 'Sources: F-12, NEXT-L56-3, NEXT-L205-3. src/rule.c:1 and contrib/user-config/rules.lua:1 provide the engine and examples, but no complete audited daily-driver catalogue. Ship portable matches from real app evidence.' --acceptance 'Record real Electron/Vesktop/transient/launcher/file-picker IDs; portable rules produce the requested float/center behavior for real applications.' --silent --parent "${ids[ledger-features]}" )
ids[R12]=$( bd create 'Reconcile historical plans and current reference docs' -t task -p 2 -l release-gates,decision,docs-master,docs --description 'Sources: TD-28, LUA-L173-20, LUA-L181-21, LUA-L185-22, LUA-L189-23, HWG-L99-Consistency-with-Stage-4b, HWP-L133, OV-L249-FR-G1, OV-L260-FR-D1, NEXT-L168-4, NEXT-L184-2, LUA-L294-10, LUP-L77-1, LUP-L116-13, LUP-L203-1, LUP-L204, LUP-L206, LUP-L209, LUP-L438-15, LUP-L444-16, LUP-L450-17, LUP-L456-18, LUP-L537-10, HWP-L134, HWP-L135, HWP-L136, OV-L394-AC-13. .wiki/MASTER.md:498,528 and scripts/check-wiki.py:1, scripts/sync-wiki-master.py:1, scripts/gen-reference.py:1 retain stale/missing-original claims despite recovered sources. Keep historical records dated, preserve the adopted parallel group store and connected-monitor scope, and record absent scope provenance honestly.' --acceptance 'Resolve provenance of the recovered originals and scope amendments; update all ten stale MASTER groups from audit 0001 without inferring test passes; map Lua/IPC/events, ownership, groups and Overview into normative wiki pages; wiki/sync/reference checks pass; a clean-account migration guide covers reload, groups and OBS, with manuals and changelog linked.' --silent --parent "${ids[release-gates]}" )
ids[R13]=$( bd create 'Add screenshot and clipboard IPC convenience operations' -t task -p 3 -l release-gates,feature,capture --description 'Sources: F-04, NEXT-L178-1. contrib/shale-screenshot:1 already supplies region capture, but src/ipc/parse.c:1490 has no screenshot/clipboard subjects. Define command/error/dependency UX after basic first-run and protocol validation. This deferred feature does not block release.' --acceptance 'Defined screenshot and clipboard IPC commands round trip and report missing dependency/error cases without weakening protocol capture gates.' --silent --parent "${ids[ledger-features]}" )

# Add blocking dependencies only after all records exist.
bd dep add "${ids[M01]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[M02]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[M03]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[M04]}" "${ids[M02]}" >/dev/null
bd dep add "${ids[M05]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[M05]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[M06]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[M06]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[M07]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[M07]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[M08]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[M08]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[M09]}" "${ids[M03]}" >/dev/null
bd dep add "${ids[M09]}" "${ids[M06]}" >/dev/null
bd dep add "${ids[M10]}" "${ids[C12]}" >/dev/null
bd dep add "${ids[C03]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C04]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C05]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C06]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C07]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C08]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C08]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C08]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C08]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[C09]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[C09]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C09]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C03]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C08]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[L04]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[M08]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[R01]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[C10]}" "${ids[W06]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C03]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C08]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[L04]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[M08]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[R01]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[C11]}" "${ids[W06]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C03]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C08]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[L04]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[M08]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[R01]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[C12]}" "${ids[W06]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C03]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C08]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[C12]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[L04]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[M08]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[R01]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[C13]}" "${ids[W06]}" >/dev/null
bd dep add "${ids[C14]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[C14]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[C14]}" "${ids[M02]}" >/dev/null
bd dep add "${ids[C14]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[C15]}" "${ids[C03]}" >/dev/null
bd dep add "${ids[C15]}" "${ids[C04]}" >/dev/null
bd dep add "${ids[C15]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[C15]}" "${ids[C06]}" >/dev/null
bd dep add "${ids[C15]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[C16]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[C16]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[C16]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[C17]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[C17]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[C17]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[L01]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[L01]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[L01]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[L02]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[L02]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[L03]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[L04]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[L05]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[L05]}" "${ids[L03]}" >/dev/null
bd dep add "${ids[L06]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[L06]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[L06]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[L06]}" "${ids[W02]}" >/dev/null
bd dep add "${ids[W01]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[W02]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[W02]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[W03]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[W03]}" "${ids[W06]}" >/dev/null
bd dep add "${ids[W04]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[W04]}" "${ids[C15]}" >/dev/null
bd dep add "${ids[W04]}" "${ids[W02]}" >/dev/null
bd dep add "${ids[W04]}" "${ids[W03]}" >/dev/null
bd dep add "${ids[W05]}" "${ids[L02]}" >/dev/null
bd dep add "${ids[W05]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[W06]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[W06]}" "${ids[L01]}" >/dev/null
bd dep add "${ids[W06]}" "${ids[W01]}" >/dev/null
bd dep add "${ids[Z01]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[Z01]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[Z01]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[Z02]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[Z02]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[Z02]}" "${ids[Z01]}" >/dev/null
bd dep add "${ids[Z03]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[Z03]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[Z03]}" "${ids[Z02]}" >/dev/null
bd dep add "${ids[O02]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[O02]}" "${ids[O01]}" >/dev/null
bd dep add "${ids[O02]}" "${ids[W02]}" >/dev/null
bd dep add "${ids[O03]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O04]}" "${ids[C07]}" >/dev/null
bd dep add "${ids[O04]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O04]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O05]}" "${ids[M08]}" >/dev/null
bd dep add "${ids[O05]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O05]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O06]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[O06]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[O06]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O07]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[O04]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[O05]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[O06]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[O08]}" "${ids[W03]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[O04]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[O05]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[O06]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[O09]}" "${ids[W03]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[O04]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[O05]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[O06]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[P06]}" >/dev/null
bd dep add "${ids[O10]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[O04]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[O05]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[O06]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[O11]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[O02]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[O04]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[O05]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[O06]}" >/dev/null
bd dep add "${ids[O12]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[P01]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P02]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P03]}" "${ids[C11]}" >/dev/null
bd dep add "${ids[P04]}" "${ids[C09]}" >/dev/null
bd dep add "${ids[P05]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P05]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[P05]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[P06]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[P06]}" "${ids[P04]}" >/dev/null
bd dep add "${ids[P07]}" "${ids[P01]}" >/dev/null
bd dep add "${ids[P08]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P08]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[P09]}" "${ids[C05]}" >/dev/null
bd dep add "${ids[P11]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P11]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[P12]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P13]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[P13]}" "${ids[M01]}" >/dev/null
bd dep add "${ids[P13]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[P13]}" "${ids[W02]}" >/dev/null
bd dep add "${ids[P14]}" "${ids[P07]}" >/dev/null
bd dep add "${ids[P14]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[R01]}" "${ids[C01]}" >/dev/null
bd dep add "${ids[R02]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[R03]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[R03]}" "${ids[L06]}" >/dev/null
bd dep add "${ids[R03]}" "${ids[O03]}" >/dev/null
bd dep add "${ids[R04]}" "${ids[R02]}" >/dev/null
bd dep add "${ids[R04]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[R05]}" "${ids[R02]}" >/dev/null
bd dep add "${ids[R05]}" "${ids[R04]}" >/dev/null
bd dep add "${ids[R06]}" "${ids[C11]}" >/dev/null
bd dep add "${ids[R06]}" "${ids[L05]}" >/dev/null
bd dep add "${ids[R06]}" "${ids[R05]}" >/dev/null
bd dep add "${ids[R07]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[R07]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[R08]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[R08]}" "${ids[W02]}" >/dev/null
bd dep add "${ids[R08]}" "${ids[W03]}" >/dev/null
bd dep add "${ids[R09]}" "${ids[C10]}" >/dev/null
bd dep add "${ids[R09]}" "${ids[C11]}" >/dev/null
bd dep add "${ids[R09]}" "${ids[C12]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R01]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R02]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R03]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R04]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R05]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R07]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R08]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R11]}" >/dev/null
bd dep add "${ids[R10]}" "${ids[R12]}" >/dev/null
bd dep add "${ids[R11]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[R11]}" "${ids[R07]}" >/dev/null
bd dep add "${ids[R11]}" "${ids[R09]}" >/dev/null
bd dep add "${ids[R12]}" "${ids[L03]}" >/dev/null
bd dep add "${ids[R12]}" "${ids[O01]}" >/dev/null
bd dep add "${ids[R12]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[R12]}" "${ids[W05]}" >/dev/null
bd dep add "${ids[R13]}" "${ids[R06]}" >/dev/null
bd dep add "${ids[R13]}" "${ids[R07]}" >/dev/null
bd dep add "${ids[R13]}" "${ids[R09]}" >/dev/null


mk() { bd create "$1" -t task -p "$2" -l "$3" --parent "${ids[$4]}" --description "$5" --acceptance "$6" --silent; }
ids[D01]=$(mk 'Fix the stale MASTER.md statements' 1 'correctness-debt,docs-master' correctness-debt 'Sources: docs/briefs/0001.report.md "Stale MASTER text" (10 items: TD-09 repeat default, TD-27 session entry, TD-14, TD-23, TD-26, TD-18/19, F-04, TD-25, config table, missing-documents list). Edit the Obsidian vault note, then run scripts/sync-wiki-master.py. The vault is not on every machine.' 'python3 scripts/sync-wiki-master.py --check reports no divergence; each of the 10 statements matches the code evidence in 0001.report.md; check-wiki.py passes.')
ids[B01]=$(mk 'Apply the popup-parent NULL fix and delete its patch file' 1 'correctness-debt,bug' correctness-debt 'contrib/quickshell/integration/shale-popup-parent.patch fixes a crash: src/surface.c passes a NULL xdg_popup->parent to wlr_xdg_surface_try_from_wlr_surface. Apply it to src/surface.c, add a regression test, delete the patch file and its README note (contrib/quickshell/README.md:120).' 'A layer-shell client that creates a popup before get_popup does not crash shale (registered test); the .patch file is gone.')
ids[B02]=$(mk 'Find why the cursor is hidden in Minecraft' 1 'correctness-debt,bug,hardware' correctness-debt 'User report 2026-11-11: no cursor at all in Minecraft (GLFW, likely Xwayland). Start at src/seat.c seat_request_cursor (:1266, pointer-focus check) and seat_request_set_shape (:1289, serial and cursor_mode checks), then src/constraints.c lock/unlock and cursor restore.' 'Cursor visible in Minecraft menus and hidden only while the game locks the pointer; regression test for the set_cursor/shape path that was wrong.')
ids[M11]=$(mk 'Port to the SceneFX rect fill API before bumping the pin' 3 'maintainability,build' maintainability 'SceneFX 248f696 (gradients) moves wlr_scene_rect.color to fill.solid_color. Uses: src/fx.c:366, test/test_idle.c:56-75, test/test_session_lock.c:131. Do it when SceneFX tags a release with this API; then bump subprojects/scenefx.wrap.' 'Build and shale:unit pass with the new pin; README pin note updated.')
ids[M12]=$(mk 'Remove dead exports and make single-file helpers static' 2 'maintainability,style' maintainability 'docs/briefs/0007.report.md ranks 14-15, 18: unused shale_monitor_profile_apply_output, shale_dnd_scene_at, shale_dnd_position; non-static single-file helpers (src/tree.c:20, src/output.c:330, src/surface.c:1555); nested ternaries (src/overview.c:61, src/touch.c:132).' 'grep finds no unused exported functions from the list; meson compile and shale:unit pass.')
ids[M13]=$(mk 'Shorten long comments module by module' 3 'maintainability,style' maintainability 'docs/briefs/0006.report.md category 5: 133 comments break STYLE_GUIDE.md (over two lines). Move long rationale to .wiki/reference/design-notes.md with a short pointer. Do it per module with the TD-17 splits.' 'Each touched module has no comment over the STYLE_GUIDE limit; comment-only diff (gcc -fpreprocessed) except moved text in design-notes.md.')
ids[M14]=$(mk 'Fix stale, redundant and missing comments' 2 'maintainability,style' maintainability 'docs/briefs/0009-fix-comments.md: 28 rows (categories 1, 2, 6) from 0006.report.md. Worker fix-0009.' 'Comment-only diff; luna review ACCEPT; merged to main.')
bd dep add "${ids[M11]}" "${ids[C11]}" >/dev/null
bd dep cycles
for k in "${!ids[@]}"; do printf "%s %s\n" "$k" "${ids[$k]}"; done | sort
