# Desktop capture, Wine palettes and attention

Implemented and validated on 2026-10-15. Current project status lives in [the master record](../MASTER.md). Reproduction logs are in [desktop-repair evidence](../evidence/desktop-repair/).

## Screenshot policy

Flameshot 13.3 uses one Qt capture widget for the desktop-wide screenshot. A native `xdg_toplevel` fullscreen request belongs to one output; it does not grant a window a desktop-spanning fullscreen placement. Stretching that surface into one output changes selection coordinates and is not a correct compositor fix. Shale retains normal fullscreen semantics. Native multi-output Flameshot remains unsupported; a client using separate output surfaces or an appropriate overlay protocol is needed.

The supported practical route is **Flameshot alone on Qt XCB**, capturing the **Wayland desktop through grim**, not the X11 root. Install `contrib/shale-flameshot` as `~/.local/bin/flameshot`, use it in the Flameshot desktop entry, and retain `[General] useGrimAdapter=true` in `~/.config/flameshot/flameshot.ini`. The wrapper selects XCB only inside Shale and removes inherited GNOME/KDE detection markers only for this process. It leaves other Qt applications and other desktop sessions alone. An already running Flameshot daemon must also have been started through this wrapper; a new CLI invocation cannot change an existing daemon's Qt platform.

Add this policy **before the catch-all blur rule** in the Shale Lua configuration:

```lua
profile("selection", {
    open={duration_ms=0}, show={duration_ms=0}, hide={duration_ms=0},
    close={duration_ms=0}, geometry={duration_ms=0},
})
config("animation.layer.selection", "selection")
rule("flameshot", {focus=true})
rule("selection", {blur=false})
rule("*", {blur=true})
```

`selection` is slurp's actual layer-shell namespace. Matching is first-match per option. Transparent selection must not blur the desktop, scale during opening, or leave a close-animation snapshot in the subsequent capture. The app-specific `focus` rule lets the interactive X11 utility receive keyboard input immediately, including Escape before the first click; ordinary unmanaged utility windows retain the wlroots focus heuristic.

`contrib/shale-screenshot` is the cancellation-safe slurp/grim wrapper installed at `~/.local/bin/shale-screenshot`. Selection failure or an empty result exits before creating a file. Captures are written to a hidden temporary PNG and renamed into `~/Pictures/Screenshots` only after grim succeeds. `--full` captures the desktop without a selector. Personal bindings are Super+Ctrl+S for region and Super+Shift+S for full desktop.

## Client coordinates, decorations and stacking

X11 ConfigureRequest positions and size hints describe **client content**. Shale's node rectangle describes the **outer frame**. On a floating request, preserve unspecified fields, subtract requested frame offsets only for supplied X/Y, constrain client width/height using valid min/max hints, then add the effective border once. Initial mapping and hint changes also apply the constraints; otherwise a palette that first maps collapsed stays unusable. Send target client coordinates to Xwayland rather than animated scene coordinates, so repeated requests do not drift.

`_MOTIF_WM_HINTS` with no border suppresses Shale's border, default rounded clipping and compositor shadow. Wine already draws its title bars and controls. Explicit `border=on/off` rules override the Motif preference; fullscreen, borderless flags and borderless monocle can still suppress a frame. An explicit corner rule remains an intentional override. Decorated windows retain normal Shale frame behavior. `_NET_FRAME_EXTENTS` reports the four actual compositor border extents; the X11 window's own X border remains zero.

Listen for decoration and size-hint changes after map. When border policy changes on a floating window, preserve its client origin and content dimensions while adjusting the outer frame; refresh effects and frame extents together. The same effective border width drives layout, content offsets/cropping, border drawing and input geometry. Tiled windows keep their layout allocation.

Keep mapped floating transients above their parent, including when the parent is focused or fullscreen. Preserve the explicit layer and the ordering of unrelated window families. Correct dimensions alone are insufficient if the main Paint.NET window covers its palettes.

## Attention policy

A successful normal focus clears `NODE_FLAG_URGENT`, including repeated focus of an already focused window. This covers pointer, key-binding and explicit user activation paths after the lock/exclusive-layer checks. Animation updates retain the urgent border until acknowledgement.

A denied activation requests attention rather than stealing focus. The attention helper checks actual keyboard focus, enabled scene content and the visible owning desktop, rather than a cached focused-window pointer. A request from the already focused visible client is acknowledged immediately. Pending pre-map activation follows the same policy.

X11 `_NET_ACTIVE_WINDOW` has no validated input token in wlroots' compositor event. Shale permits requests within the already foreground process's transient family on visible desktops; this is needed for Wine's internal palette focus. Background/unrelated requests mark urgency without switching desktop or application. Explicit compositor key bindings, clicks and user IPC focus remain available. WM_HINTS urgency and demands-attention requests are consumed; debug logging records the application, node and reason. The historical request that made Ghostty orange remains unknown.

## Code surface

| Surface | Responsibility |
| --- | --- |
| [surface.c](../../src/surface.c) | Skip managed effects on override-redirect content; target X11 client coordinates; initial transient constraints; rule reapplication; activation attention helper; urgent color during animations. |
| [xwayland.c](../../src/xwayland.c) | Partial ConfigureRequests, client hints, dynamic Motif policy, frame extents, initial/hint attention, foreground-family activation, opt-in unmanaged utility keyboard focus and unmap cleanup. |
| [tree.c](../../src/tree.c) | Shared decoration/border calculation; matching corner/shadow policy; outer-box frame extents; transient-family stacking. |
| [seat.c](../../src/seat.c) | Clear attention on successful user focus after access checks. |
| [shale.h](../../src/shale.h) | Decoration bookkeeping and Xwayland event listeners. |
| [shale-flameshot](../../contrib/shale-flameshot), [shale-screenshot](../../contrib/shale-screenshot) | App-specific launcher and atomic/cancellation-safe region capture. |

wlroots intentionally excludes override-redirect windows from its public activation call. For an explicit `focus=on` rule only, Shale temporarily treats the surface as managed during that synchronous XWM activation call, then immediately restores the unmanaged classification. This establishes X11 keyboard focus without applying managed geometry/effects. The real Flameshot Escape regression and the utility-window keyboard fixture cover this compatibility path. Lock and exclusive layer checks still precede focus.

## Validation and reproduction

Build with `meson compile -C build`. Run `meson test -C build --suite unit --suite contract -j 4 --print-errorlogs`.

- `x11_overlay_input_render`: three outputs, 320×240 unmanaged utility, exact 76,800 green pixels before/through/after an actual drag, exact local press/release coordinates, and keyboard delivery before the first click. The saved old binary reproduces the original one-pixel failure; see `overlay-before.txt`.
- `x11_tool_input_render` and both existing Xwayland contracts: initial fixed-size recovery, repeated requests, X-only/Y-only/height-only masks, dynamic Motif changes, zero/two-pixel frame extents, rule override/removal, exact unrounded content pixels and corner/interior input, parent restacking, background attention and focus acknowledgement. The old geometry binary fails initial recovery; see `tool-before.txt`.
- `screenshot_workflow`: actual slurp overlay under catch-all blur, real drag, sharp selected pixels, exact saved 251×181 region, Escape with no output/temporary file. Slurp includes both drag endpoints.
- `wayland_urgency`: real orange border pixels during animation, pointer and actual keyboard-binding acknowledgement, repeated focus, focused activation, denied hidden activation without switching desktop, and later user acknowledgement.
- Optional installed application checks: `python3 test/flameshot_workflow.py` and `python3 test/paint_workflow.py`. Set `SHALE_CAPTURE_DEBUG` to a fresh directory to retain images/logs. The Wine test copies the existing Paint.NET data; it never resets or launches the original prefix.

Real Flameshot passes exact comparisons at both monitor boundaries and across all three outputs, including a native Wayland surface; Escape creates no file. Its down/right QRect selection starts one pixel inside the anchor; the test compares its reported rectangle exactly, without resampling or a pixel tolerance. Real Paint.NET Tools recovers to 119×278 with visible tools; Tools, History, Layers and Colors preserve geometry and parent relationships through repeated requests, report zero compositor frame, and remain above the main window. A real Tools click changes the main toolbar.

All automated application checks use isolated three-output 1280×720 sessions. Physical monitor placement, mixed scales and the user's next real Shale session remain pending. No working application or active compositor was restarted. Existing lock/capture security tests remain mandatory.

## October 15 physical menu failure and replacement fix

The initial isolated checks did not cover Paint.NET top-bar menus or Color Scheme. The user's 11:03:45 physical session segfaulted in SceneFX `scene_node_get_root`; the same crash was reproduced on the first File-menu click under gdb. This was Shale's stale capture-child pointer, not proof of a SceneFX rendering fault.

The Wayland subsurface scene is a surface addon and may auto-destroy before Xwayland emits dissociate. The compositor owns the independent capture scene root; destroying its cached child again is a use-after-free. Dissociate now destroys the root and clears tree/source references. Unlock does not construct a capture tree without an associated surface; a later associate recreates it. Capture/lock security contracts still pass.

Wine popups explicitly advertise InputHint=false even when their window type is insufficient for wlroots' heuristic. Map, grab and ordinary click focus must share that policy. Such popups keep their owner's keyboard focus and X11 grab; pointer events still go to the popup. An explicit interactive OR focus rule still overrides this policy, so Flameshot retains immediate keyboard cancellation.

`test_xwayland_lifecycle.c` directly exercises the dissociate callback in both addon destruction orders over 64 cycles, lock/unlock while dissociated and the no-input policy. Building the fixture with the previous b8d3def callback produces SIGSEGV; the current callback passes. `x11_popup_lifecycle` uses a real X11 parent and no-input popup, checks exact pixels and owner key delivery after a drag and 12 remaps. The installed-app `paint_workflow.py` now checks 21 top-bar open/dismiss cycles, File → New, and actual Dark/Light selection in addition to palettes. The complete suite is **85/85**; real Paint.NET passes in isolation. Physical retest is pending; the user's two other acceptance checks were not reached.

Evidence: [physical crash and gdb reproduction](../evidence/desktop-repair/paint-menu-crash.txt), [old callback failure](../evidence/desktop-repair/paint-menu-unit-before.txt), [real application checks](../evidence/desktop-repair/paint-menus.txt), [current suite](../evidence/desktop-repair/checks.txt).

## Primary references

- [Flameshot 13.3 capture widget](https://github.com/flameshot-org/flameshot/blob/v13.3.0/src/widgets/capture/capturewidget.cpp), [selection widget](https://github.com/flameshot-org/flameshot/blob/v13.3.0/src/widgets/capture/selectionwidget.cpp), [grim/portal backend](https://github.com/flameshot-org/flameshot/blob/v13.3.0/src/utils/screengrabber.cpp), [desktop detection](https://github.com/flameshot-org/flameshot/blob/v13.3.0/src/utils/desktopinfo.cpp).
- [xdg-shell fullscreen semantics](https://wayland.app/protocols/xdg-shell#xdg_toplevel:request:set_fullscreen).
- [EWMH frame extents and activation](https://specifications.freedesktop.org/wm-spec/latest/ar01s05.html), [ICCCM normal size hints](https://www.x.org/releases/X11R7.7/doc/xorg-docs/icccm/icccm.html).
