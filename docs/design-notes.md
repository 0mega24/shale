> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Design Notes

This file holds rationale that is too long for inline comments under
`docs/STYLE_GUIDE.md`.

## Logging Split

Shale keeps `wlr_log_init(WLR_DEBUG, NULL)` in `main.c` to configure wlroots'
internal logging. Project-owned messages go through `shale_log_*`, which adds a
stable prefix and terminal color handling without coupling non-wlroots code to
wlroots headers.

## Allocation Policy

The current codebase does not propagate allocation errors through public APIs or
IPC response paths consistently. The checked allocation helpers therefore log
and abort on out-of-memory. This keeps failures explicit and prevents unchecked
`NULL` dereferences after partial setup.

## Lua Config Staging

A fresh LuaJIT state is created for every load/reload
attempt, evaluated once end to end with lua_pcall, and staged into a
shale_lua_pending struct rather than mutating the live config/rule/binding
stores directly. After the script ends, the staged items are compared with those of the last load,
and only the differences go to the live stores. This is what lets a bad item be skipped on its own,
and what makes an error in init.lua itself leave the live state whole on a reload.

The state of the applied load stays for the functions of bind(). They run in the key handler of shale,
not in another process: the next key then sees what the function did. A count hook ends a loop, and
what would wait is refused (docs/configuration-and-features.md).

A hook of on() runs inside shale too, at the end of a turn. What it changes calls no hook, as with the
autocommands of Vim: two hooks that answer each other would never end, and a limit on the depth would end them
in the middle. That is why the changes of the hooks get a turn of their own, at once: no other change can get
into it and be missed.

Default init.lua is used when neither `$XDG_CONFIG_HOME/shale/init.lua` (or
`~/.config/shale/init.lua`) nor `/etc/xdg/shale/init.lua` exist. It is baked in
rather than installed.

plugin() is require() with a time limit and a module number of its own: the items of a load carry the number
of the module that set them, so after an error exactly those of the plugin go. The limit of 500 ms is inside the
one of the load: without it, a loop in a plugin would cost the whole config.

## Monitor Profile Store

The pending monitor-profile store (identity format: docs/ipc.md §11). Every
monitor()/config_for() Lua declaration that targets an
identity selector (`<MAKE>:<MODEL>:<SERIAL>`) is recorded here, keyed by identity
string rather than by shale_monitor. Monitor ids are ephemeral (reused across
unplug/replug, reassigned per connect), so identity is the only stable key
across a physical monitor's whole lifetime. shale_monitor_profile_apply() is
called right after a fresh connect (src/output.c), regardless of which port it lands on. A
reload (src/config/lua_apply.c) gives a connected monitor only the fields that changed in the file.

This store is entirely Lua-owned: nothing else in the tree writes to it, so every
Lua apply (initial load or SIGUSR1 reload) wholesale-clears and rebuilds it from
that run's monitor()/config_for() calls.

## VT Output Preservation

wlroots destroys compositor-facing DRM output objects when a session becomes
inactive and recreates them after the VT resumes. Those object-destroy events do
not imply physical disconnection. Shale therefore caches connector and EDID
identity on each logical monitor, preserves its desktop ring while inactive,
and identity-matches replacement output objects after resume. Reconciliation is
deferred until the session-active signal finishes so every DRM backend has had
an opportunity to rescan. Only identities that remain absent then enter normal
physical-unplug policy.

Monitor profiles still reapply output mode, position, name, and scoped settings
after a resume. The desktop list applies only when it differs from the one that the
output got last, because the existing ring, active desktop, focus stack, and window
trees are authoritative session state.

## CSD Geometry

GTK and libadwaita buffers may include invisible client-side shadow margins;
`xdg_surface.geometry` identifies the visible content within that allocation.
Firefox can draw the visible window in nested subsurfaces instead of the root.
Shale preserves scene-helper source boxes (including buffer scale, transforms,
and viewports), transforms all content positions and logical destination sizes
around the geometry origin, and gives every content buffer the same rounded
window boundary. Popups have their own surface roots and are excluded.

SceneFX exposes a buffer-local rounding boundary independent
of the buffer destination. Rendering, opaque-region calculation and direct
scanout eligibility all honor it, including single-pixel buffers. Content
listeners reapply the transform after independent subsurface commits. Input
callbacks invert the destination scaling before invoking the surface helper;
no extra root geometry offset is needed. Retained snapshots and overview
previews copy and animate the shared boundary along with the buffers.

## Live Blur Damage

Live blur reads pixels below a window that ordinary opaque-region culling can
hide (for example, the background behind a terminal's opaque glyphs). Visibility
updates include the blur sampling margin and restore those dependencies before
walking lower nodes. Partial repainting propagates damage upward through blur
and collects the lower layers' sampling dependencies separately. Temporary
backdrop pixels outside the final damage are restored after rendering, avoiding
feedback from old composited windows without repainting every blur footprint.

Window opacity uses a separate SceneFX buffer multiplier. The wlroots scene
surface helper owns client opacity and restores it on every commit; sharing that
field with window opacity made each commit toggle alpha and damage the entire
window. Rendering, opaque culling and black-buffer optimizations use both alpha
values, and close snapshots capture their product. Unchanged window opacity is
now a no-op while client alpha-modifier changes remain effective.

The renderer checks full damage by region coverage, not just bounding extents.
The `blur_render` GLES pixel regression compares incremental frames with full
repaints for three tiled transparent windows, cursor updates, resizing, moving,
hiding/showing, strength changes, and wallpaper removal/restoration.

## Retained Close Animations

Close and hide animations cannot safely run on a client-owned surface after
unmap. Shale captures its buffers into an independent scene subtree before
focus/tree teardown, scales multi-buffer snapshots as one unit, and destroys
the snapshot when animation completes. Compositor close and kill requests
capture immediately before signaling the client. Client-initiated closes use
an early unmap listener while the scene buffer is still available.

## Touch Compatibility

Touch delivery mirrors X11/XI2. A client that bound `wl_touch` receives every
contact as `wl_touch` from the first finger, so touch-aware apps (Krita,
Xournal++) get one-finger pan and multi-finger pinch/rotate, and toolkits apply
their own pointer emulation where a widget wants it. A client without
`wl_touch` gets pointer emulation from one contact only: it begins as pending
pointer input and crosses a movement threshold into a held left-button drag;
further contacts on such clients are ignored. Each contact remains bound to its
original surface until touch-up or cancellation, even after moving outside that
surface. Pen and finger are separate devices; libinput's touch arbitration
suppresses finger input while a paired pen is in proximity.
A move or resize that a client starts from an emulated press follows the finger or
the pen that holds it, and ends with the last such press. A client that has
`wl_touch` or tablet-v2 asks with the serial of its own press (GTK, Qt and Chromium
do). Shale then ends that press for the client, with a touch cancel or a proximity
out, and it goes on as an emulated press. Shale refuses while another press is held.
A touch drag ends when its client loses its contacts in this way or by a cancel of the
device: wlroots keeps such a drag, and then no window gets the keyboard or a touch.

## Output Commit Retry

A rejected `wlr_scene_output_commit()` can otherwise leave an output with no
future frame scheduled after transient KMS busy or pending-page-flip states.
Shale explicitly schedules the next frame. Debug logs include the output render
lock count because screencopy consumers hold those locks while forcing
composited rendering, making leaked or long-lived capture state diagnosable.

## Scratchpad Pending Spawns

A scratchpad profile spawn (toggle() with no existing entry for that profile)
takes a moment before the client's first map; until then, find_for_profile() has
nothing to find. Without tracking that a spawn is already in flight, every toggle
press in that window forks another instance of the same profile instead of
waiting for the first one, which a held/repeated bind shows as terminals opening
rather than one toggling.

shale_scratchpad_add() resolves the oldest pending entry FIFO, not by PID:
shale_spawn_command() forks `sh -c CMD`, and a profile's spawn command often
forks again through `setsid`, so there is no reliable client PID to match. The
resolved profile name becomes entry->profile, not the client's app_id/class. FIFO
matching can mis-assign if two profiles are toggled in the same map-delay
window, but that edge case is narrower than named-profile toggle never working.

## Runtime Headless Hotplug

Test-only runtime output hotplug. wlroots' headless backend can add and destroy
outputs after boot. shale adds headless outputs only at startup
(`SHALE_HEADLESS_EXTRA_OUTPUTS`), so the signals below give monitor_connect and
monitor_disconnect a contract-test path through `subscribe`. SIGUSR2 adds one headless output; SIGHUP
drops the most recently runtime-added one, else a startup output, so a test can remove the last
output.

Both signals are gated on finding a headless backend via wlr_multi_for_each_backend.
On a real session they no-op. This is deliberately test scaffolding, not a
documented runtime-hotplug API for real hardware.

## Guest Desktop Home

An unplugged monitor hands its whole ring to the primary monitor (`shale_monitor_hand_over`), or to
the focused monitor when the primary is the one that leaves or has no output. Each
moved desktop keeps the identity of the monitor that owned it in `home`, and `home_visible` says if
it was that monitor's visible desktop. The tag lives on the desktop, not on the monitor or a role,
because the monitor is freed at unplug and a monitor with no role has no other place to keep it. A
desktop tagged before keeps its first home through a chained unplug. A window that a collapse
merged into another desktop does the same with its own tag (`home` of the node), as long as its role
exists and is collapsed. So a window that is alone on its desktop waits on the laptop for its own
output, and one that shares the desktop goes along with the others. A permanent move
(`move_to_fallback`) does not tag. A handover marks each desktop as a `guest`, until it comes home, is
reclaimed, or the user moves or swaps it to another monitor; the role tag is only the key for `group -m` and stays after that. A desktop whose `home` is the
monitor it is on is no guest: after zero outputs an output takes its own desktops from a placeholder.

A floating window gets a place on the other monitor, which can be smaller. Its place at home waits in
its floating entry, from the corner of that monitor, and it goes back there with its desktop unless the
user moved it meanwhile (`lodge_floating`, `unlodge_floating`, shale-fhom). The centre decides, because a
client can take another size on the other monitor. A guest that the user moves to a third monitor, alone
or with its desktop, has its home there from then on.

When a monitor with the same identity returns (`shale_monitor_restore_home`), every desktop whose
`home` is that identity moves back in ring order, and the one with `home_visible` becomes its
visible desktop. The returning monitor first drops its empty desktops (the bootstrap and profile
ones); a desktop with windows stays. A monitor whose visible desktop leaves (a guest that goes home,
`desktop -m`, `desktop -r`) shows the desktop it showed last before that, else the ring neighbour
(`desktop_after`). That history belongs to the ring, not to the monitor id: a monitor swap takes it
along, and a returning monitor gets its old ring back from its guests (`home_ring`).
After that a role gets its merged windows back by desktop name, and then the `desktop` list of its profile applies, if it changed since the output got it last
(`server->applied_desktops`, by identity, because the monitor is freed at unplug). A new monitor that takes
no guests back gets the list in any case.
The last step is `shale_refocus` (see Focus Rules). The collapse ends here, so a
chained collapse returns each desktop to its own monitor and not to a recorded monitor id.

## Monitor Roles and the Last Output

Roles and workspace groups live in their own stores on the server (`server->monitor_roles`,
`server->workspace_groups`, in `src/workspace_group.c`), parallel to the monitor list. They are
keyed by identity and role name, because a monitor is freed at unplug and its id is reused; a
monitor carries only its role name. A role thus outlives its monitor, and a reload rebuilds the
store and keeps the collapse state (`shale_workspace_group_store_keep`).

Zero outputs (shale-y9w.6): when the last output goes away, the monitor stays as a placeholder with
no output. It keeps its desktops and every client, `server->mon` points to it, and the model check
passes. A role has no destination then: `park` parks, and `collapse` or `move_to_fallback` with no
live fallback role and no other monitor also leaves the monitor in place, as a park does. Lua and
IPC accept a role with no fallback. `query -M` lists the placeholder with `enabled` false. When the
same output returns, it binds the placeholder again. A monitor with another identity first takes its
own desktops, windows and new list from the placeholders, as on each return (`adopt_placeholders`,
shale-aw8). Then each placeholder hands over its ring with the home tag, so its own output takes the
desktops back later (Guest Desktop Home, shale-lee). A placeholder with a role collapses, also a
parked one: with the lid closed the dock shows the laptop's windows on its own desktop of the same
workspace group, and they go home when the lid opens. Without a group they stay on the laptop's
desktops, after those of the dock. A monitor with no window of its own and a placeholder with no role
shows the last desktop of that placeholder. A monitor suspended with its session keeps its ring.

A new output binds at an automatic position, and its profile moves it after that. So the floating
windows of a monitor move with its rectangle (`shale_monitor_set_rect`), at a bind and at each later
move. Without this they stay at a place that no output shows (shale-aw8).

An output that goes away leaves the scene first, before its lock cover, its mirrors and its desktops go
(`output_destroy`, shale-ib0). wlroots drops what a surface holds on an output only through the destroy
signal of the output, and a surface that enters while that signal runs is not reached: wlroots then aborts.
Each of these steps can show a window at the place of the old output.

## Shutdown Ordering

Every quit path (IPC `wm -q`, SIGTERM/SIGINT, or wl_display_run returning for
any other reason) funnels through the same cleanup path so spawned children are
always reaped, not just on `wm -R`'s hard restart.

Backend/outputs must be torn down before the scene tree: destroying each
wlr_output fires Shale's output_destroy listener (src/output.c), which calls
wlr_scene_output_destroy() on that output's wlr_scene_output. That internally
walks scene_output->scene->tree.node (scene_node_output_update(), see
subprojects/scenefx/types/scene/wlr_scene.c) to update per-node primary-output
tracking. If the scene tree is destroyed first, as it used to be with
wlr_scene_node_destroy() ahead of wlr_backend_destroy(), that is a use-after-free.
It reproduced as a SIGSEGV inside wlr_addon_finish() during a clean `wm -q`
shutdown, previously masked by cursor/backend-listener asserts aborting first.

wl_display_destroy() tears down every remaining wlroots global (xdg_shell,
xdg_decoration_manager, xdg_activation, layer_shell, session_lock_manager, ...),
and each asserts its own signals' listener lists are empty first, same as
wlr_backend_finish()/wlr_cursor_destroy(). Their listeners must be removed before
wl_display_destroy() or shutdown SIGABRTs on whichever global's assert comes
first.

## Blur Fast Path

SceneFX keeps one blurred picture of the background for each output. A window that reads it
(`should_only_blur_bottom_layer`) costs little. Live blur renders again whatever is below the window,
each time that something changes within reach of the kernel: a key press in a transparent terminal is enough.

The cached picture is right when nothing but the background is below the window. `backdrop_path()` in `fx.c`
decides that for each window:

- A tile never covers another tile. It takes the cache, and the little that its neighbours would add at the
  edge, or while it moves across them, is left out (`blur.tiled_backdrop = "wallpaper"`). In a monocle the tiles lie on each other, so there,
  and with `"exact"`, the next rule holds.
- Any other window, floating and scratchpad too, takes the cache when no node between the background and the
  window is within reach.
- A window that two outputs show blurs live: it has one path, but each output has its own cache. A part
  outside of all outputs does not count.

`query --blur` shows the path of each window and what blocks the cache.

## New Binary Without a Relogin

A reload reads the config again; new compositor code needs a new process. That is not planned. It would need:

- Clients that live on. A Wayland connection ends with the process, and wlroots cannot save and restore the
  protocol objects behind it. A small parent process could keep the listening socket, so that a client
  can connect again, but only a toolkit that supports this does so. All others exit.
- Xwayland outside the compositor process, or each X11 program ends too.
- The seat. The DRM and input devices belong to the libseat session, so the parent process would have to hold
  it, or the screen goes to the VT in between.
- The session state. `shalec wm -d` writes the tree, but shale cannot load it. A load would need the
  desktops, splits and flags, and a way to find the same window again after its client came back.
- The lock. A restart under a locked screen must start locked, or it opens the session.

## Child Spawning

main.c's `-s` startup command, scratchpad spawns, autostart{}, and idle{}'s
lock/suspend/arbitrary-command actions all use one fork/setsid/exec path.
Centralizing that path ensures every spawned child is watched and reaped on
every quit path by shale_child_terminate_all(), not just on `wm -R` hard restart.

## Borderless X11 effects and workspace focus

An X11 client's no-border decoration hint controls Shale's border width. Rounded
content clipping and configured shadows remain independent, including for Steam.
Fullscreen still suppresses both rounding and shadows; explicit corner overrides
and the borderless monocle policy retain their existing behavior.

Floating workspace transfers update the floating entry's desktop without
reinserting its node into the BSP tree. Cross-monitor moves translate and fit
the geometry to the destination. Transfer events include the source desktop,
and workspace reports count floating windows as occupied or urgent.

Successful window focus activates the owning desktop for tiled and floating
windows before delivering keyboard focus. The common focus path publishes node
and workspace/monitor changes so pointer and protocol focus also refresh bars.
IPC `node TARGET -f` and `desktop MONITOR/WORKSPACE -f` use TARGET when the focus
flag has no additional selector; a selector following the flag overrides it.

A foreign-toplevel selection or a `node -f` from an exclusive layer-shell window
picker can arrive before the panel commits its keyboard-focus release. Remember that
activation on the layer until release, then activate and focus the selected
window instead of restoring the prior window. This also activates an inactive
target workspace. Clear queued references when their toplevel unmaps.

## Focus Rules

What the code does today for each event that moves keyboard focus or the focused monitor
(`server->mon`, read through `shale_focused_monitor`). Owner decisions (shale-fve.1, 2026-12-08 and
2026-12-09): close focuses the most recently used window on the desktop, tiled or floating; a new
window without a rule opens on the focused monitor, not the pointer's; the keys
`focus_follows_pointer`, `pointer_follows_focus` and `pointer_follows_monitor` exist, each off by
default (shale-fve.7).

Every hotplug path and group activation ends in `shale_refocus`. The focused window is the
authority: while a live monitor shows it, it keeps the keyboard and its monitor is the focused one.
Only when it left the screen does the focused monitor pick a window. A layer surface that has the
keyboard keeps it.

| Event | Keyboard focus goes to | Focused monitor becomes | Code |
|---|---|---|---|
| Tiled window closes | The newest window of the history on that desktop, tiled or floating. With none in the history: the first leaf, else the newest floating window, else none. | Unchanged | `src/tree.c:shale_tree_remove_toplevel`, `shale_unlink_from_tree`; `src/seat.c:shale_focus_history`; `src/monitor.c:shale_desktop_focus_target` |
| Floating window closes | The owning parent, else the newest window of the history on the desktop, tiled or floating, else the newest floating window; else none. | Unchanged | `src/surface.c:toplevel_unmanage`; `src/seat.c:shale_focus_fallback` |
| Dialog closes | Its parent window when it can take focus, else as a floating close. | Unchanged | `src/seat.c:shale_focus_fallback` |
| Last window on the desktop closes | None: the seat focus is cleared. | Unchanged | `src/seat.c:shale_focus_fallback`; `src/tree.c:shale_tree_remove_toplevel` |
| Desktop switch (IPC, protocol, Overview, group) | The floating window when the desktop's last focus was floating, else its remembered tiled node, else the first leaf, else none. A fullscreen window in front of that window gets the focus instead. | The monitor that owns the desktop | `src/monitor.c:shale_desktop_focus`, `focus_desktop_window`, `shale_desktop_focus_target` |
| Monitor switch (`monitor -f`, click on empty monitor area) | The window a switch to that monitor's desktop focuses (see desktop switch), else none: an empty monitor clears the seat focus. While the Overview is open or a window is dragged or resized, an empty monitor leaves the focus where it was. | The chosen monitor | `src/monitor.c:shale_monitor_focus`, `focus_monitor_window`; `src/seat.c:server_cursor_button` |
| Shown desktop moves to another monitor (`desktop -m`) or is swapped (`desktop -s`, `monitor -s`) | Unchanged when the focused window is still on screen, else the window a switch to the focused monitor's desktop focuses, else none. | Unchanged, unless the focused window is now shown on the other monitor | `src/monitor.c:shale_desktop_move_to_monitor`, `shale_desktop_swap`, `shale_monitor_swap_desktops`, `shale_refocus` |
| Window moves with `node -d`, `-m` or `-n` | Unchanged when the focused window is still on screen, else the window a switch to the focused monitor's desktop focuses, else none. | Unchanged | `src/ipc/dispatch.c:exec_node`; `src/monitor.c:shale_refocus_hidden` |
| Monitor unplug (hand over to the primary or the focused monitor) | Unchanged when the focused window is still on screen, also when a collapse merged it into a shown desktop. When a fullscreen window now covers it, that one gets the focus. Else the window a switch to the focused monitor's desktop focuses, else none. With no output left: none. | The monitor that shows the focused window; else the destination when the leaving monitor was the focused one (a park: a monitor with an output) | `src/monitor.c:shale_refocus`, `shale_monitor_unbind_output` |
| Monitor returns (desktops come home) | The same rule: a focused window still on screen keeps focus, else a window of the focused monitor's desktop, else none. Also after a role reclaim (`group -m`). | The returning monitor, when the focused window moved to it or no other monitor has an output | `src/monitor.c:shale_refocus`, `shale_monitor_restore_home`; `src/workspace_group.c:shale_workspace_role_reclaim` |
| Workspace group activation | The member desktop of the initiating monitor (else the desktop it shows); the other members are focused first, so this one is last. | The initiating monitor | `src/workspace_group.c:shale_workspace_group_activate`; `src/monitor.c:shale_refocus` |
| New window, no rule | The new window, when the focused desktop is visible. Under a fullscreen window: unchanged, the new one waits there, as after a desktop switch, and an activation token only marks it urgent. Nobody sees it, so the text that a person types would go to it blind. A dialog of the fullscreen window and a window that opens fullscreen are in front, so they get the focus. `node -f` still focuses a covered window. | Unchanged: the window opens on the focused monitor's desktop. Matches the decision. | `src/surface.c:shale_toplevel_map` (`mapped_from`, `shale_focused_desktop`, `shale_toplevel_covered_by`) |
| New window, rule `monitor` or `desktop` that names another desktop | Unchanged: the new window does not take focus. With rule `follow`, the target desktop is focused and then the window. | Unchanged; with `follow`, the target's monitor | `src/surface.c:shale_toplevel_map` (`allow_focus`, `follow`), `rule_monitor`, `rule_desktop` |
| New window with an exclusive layer surface focused | None: the activation waits until the layer releases keyboard focus. | Unchanged | `src/surface.c:shale_toplevel_activate_visible`; `src/layer.c:shale_layer_defer_activation` |
| Layer surface with keyboard interactivity | The layer surface. The focused window is deactivated and remembered, and is restored when the layer releases focus (if it is gone, or after a desktop or monitor switch: the window a switch to the focused desktop focuses). | Unchanged. A surface without an output is placed on the focused monitor, as a new window is (`shale_focused_monitor`). | `src/layer.c:focus_layer`, `restore_layer_focus`, `output_for_layer_surface` |
| Window asks for activation (xdg-activation, `_NET_ACTIVE_WINDOW`) | The window, when it is mapped and no exclusive layer holds focus; its desktop is made visible first. Otherwise the window is marked urgent only. | The monitor of the window's desktop | `src/surface.c:shale_toplevel_activate_visible`, `shale_toplevel_request_attention` |
| Unlock | The window a switch to the focused monitor's desktop focuses, else none. | Unchanged | `src/session_lock.c:session_lock_unlock`; `src/monitor.c:shale_refocus` |
| Any of these when the window is hidden (`node -g hidden`, minimized, or a rule) | An explicit request (`node -f`, a taskbar click, an accepted activation) shows the window first, unless the session is locked or the window has no screen. While an exclusive layer surface holds the keyboard, the last request waits until it lets go, also a scratchpad toggle; after a desktop or monitor switch in that time, the window that the switch focuses gets the focus. A choice of shale itself never takes a hidden window. | As its row says | `src/seat.c:shale_toplevel_show_for_focus`, `shale_focus_toplevel` |
| Any of these while a menu (a popup with a grab) is open | As its row says. The menu closes, as at a lock, when the focus goes to another surface or to none: wlroots gives a grab all keys. It stays open when its own window gets the focus. | As its row says | `src/seat.c:shale_keyboard_enter` |
| Pointer moves to another window or monitor | Unchanged. While a button is held, the surface that got the press keeps the pointer (except in a drag and drop, and in a menu that opened after the press). With `focus_follows_pointer`, the window the pointer enters, also where that window has still to draw its new size; an empty area changes nothing. | Unchanged. With `focus_follows_pointer`, the monitor of the entered window. | `src/seat.c:process_cursor_motion` |
| Pointer click on a window | That window, also where it has still to draw its new size; its desktop is made visible first. | The monitor of the window's desktop | `src/seat.c:server_cursor_button`, `shale_focus_toplevel`, `shale_desktop_note_focus` |
| Pointer click on empty monitor area | The same window as a monitor switch, else none. | That monitor | `src/seat.c:server_cursor_button`; `src/monitor.c:shale_monitor_focus` |
| Window dragged to another monitor or desktop | The dragged window. | The monitor that now holds it | `src/seat.c:shale_focus_moved_toplevel` |

The pointer follows the focus in one step, `shale_pointer_follow`, which runs when the current event
is done. A group activation or a `node -f` on a hidden desktop focuses several windows on the way;
only the result counts. A focus change by pointer, touch or pen moves no pointer. Focus by pointer
needs a motion that starts outside the window and ends in it. Both ends are looked up in the current
scene, so a window that a layout change, an unlock or a pointer move put under the pointer does not
take the focus at the next small motion. That is what stops a loop with all three keys on.

A window that moves or changes its size under a still pointer gets the pointer at its new place in
one step too, `shale_pointer_rebase`, however many windows moved. It moves no focus. The lookup
waits, and the last window keeps the pointer if it is still shown, in two cases. While a button is
held, it waits for the release: the window that got the press must get its release too. While the
window that will be under the pointer still moves (an X11 window: until X has moved it too) or has
not drawn its new size, it waits for that: a pointer that stays inside a window gets no leave, which
would also end a pointer lock. A lookup that waits runs before a press: the click is for the window on
the screen, also where it has not drawn yet. X may be behind then, so an X11 window gets the press
when X has caught up ([architecture](architecture.md)).

## Place of a window out of the tree

A tiled window that floats or goes fullscreen leaves an empty leaf in the tree (`place`, `place_of`),
and returns into it. Open, close, swap, flip and resize change the tree around the leaf, so it needs no
update. The leaf of a fullscreen window has its space: the others do not redraw twice for each video.
The leaf of a floating window has none: `apply_layout_edges` gives the split to the other child.

The walks over the leaves (`shale_first_extrema`, `shale_next_leaf`) skip a place. So no query,
selector, focus or rotation finds one, and a desktop with only places is empty. What works on the
split of a node (ratio, flip, resize, a drop on an edge) uses `shale_node_outer`, which goes past the
splits that do not show.

A place is on the desktop of its window; `SHALE_CHECK_MODEL` checks this. It ends when the window
closes, moves to another desktop or becomes a scratchpad, and when the role of its monitor parks or
collapses. A window with no place goes in as a new one. A place wins over a preselection.

## Maximize

A maximize request of a client counts only for a floating window. Firefox and others ask for it before
they map; a tiled window that got it left its tile and covered the other tiles with the gaps
(shale-qxry). i3, sway and bspwm ignore it for a tiled window too. The request still gets its answer:
a configure without the maximized state, or a new `_NET_WM_STATE` for an X11 window
(`shale_toplevel_request_maximized`).

The user decides over the client: `node -t` ends maximize first, and a rule with `state = "floating"`
wins over a request from before the map. A taskbar (foreign-toplevel) is the user, so it can maximize
a tiled window; that one floats over the tiles and goes back to its place when it is restored.

## Collapse merge

A collapse grafts the role desktop's tiled root into the group peer as one split, so the windows
keep their layout and the peer's windows keep theirs. The return path needs the origin, so the
subtree root and each moved window carry the role and desktop name (`node->home`). They
are names, not pointers: a monitor or desktop may be gone when the tag is read. The tag of the root
keeps the layout and the tag of a window says whose it is: it moves with the window in a swap or a
rotation, and a window with no tag that opened inside the subtree stays when the subtree goes home.
When a tagged root dissolves because a window closed, the tag moves to the split that takes its place.
A reload that gives the role of a monitor another name renames its tags, also when another role gets
the old name: windows go back to the monitor they came from. A window whose desktop has another name
by then goes to the desktop that the returning output shows. The empty
role desktop stays as a guest, so the existing restore path moves it back unchanged.

## Upstream SceneFX Effects
Shale owns its opacity and content cropping in `src/scene_effects.c`, using
public wlroots/SceneFX APIs. Client alpha is multiplied by compositor opacity,
including after surface commits. Rectangular content boundaries are enforced
by cropping the source and destination rectangles, and input coordinates are
translated back before surface hit testing. Snapshots capture cropped buffers.
Upstream can round buffer corners but does not expose Shale's old shared
rounded boundary: a child surface covering only part of a window corner may
remain square there. Internal subsurface seams are not independently rounded.

The custom live-blur cache, shader edits, opacity multiplier field and shared
clip extension are removed. `query --perf` reports `blur_renderer` rather than
inventing counters for a cache that upstream does not provide. The blur render
fixture compares incremental damage with a full redraw through upstream.
The current scene uses upstream visibility and partial damage; Shale does not
force full redraws on outputs with blur. Live blur expands damage by its kernel
footprint. SceneFX repaints the whole output for any damage under an enabled
background cache, so Shale enables the cache only while a visible blur node reads
it, and renders it again in the first frame that needs it
(`src/fx.c:shale_fx_blur_prepare_output`).
Xray blur can reuse the preblurred backdrop at full strength; a
configured strength below 10 (other than the default -1) recomputes the kernel.
Window opacity fades blur alpha independently of strength.
Static tiled windows blur only the cached, preblurred background by default
(`blur.tiled_backdrop = "wallpaper"`, as SwayFX does), so content changes never
re-blur them. `"exact"` also samples neighbouring tiles within the blur's reach,
which keeps those windows on the per-frame live path. Floating, scratchpad,
animating and output-spanning windows always use the live path unless xray is
set. A layer-surface rule `blur_xray = "auto"` uses xray while nothing from
another client lies under the surface's bounds and live blur once something
does, so a shell bar stays cached while its drawers blur the windows they
cover. `shalec query --blur` reports each blur node's path and why.
