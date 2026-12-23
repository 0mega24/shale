> Reference only. Current scope, implementation status and plans are kept in bd and `docs/roadmap.md`.

# Screen and window capture

Shale supports both capture paths used by current wlroots desktop portals:

- `wlr-screencopy-v1` for legacy monitor capture and screenshot tools;
- `ext-image-copy-capture-v1`, output image sources, and foreign-toplevel
  image sources for modern monitor and isolated application-window capture.

Applications such as OBS, Zoom, browsers, and Electron clients normally do
not bind these compositor protocols themselves. They call the XDG ScreenCast
portal, receive a PipeWire stream, and leave source selection to the portal.

## Session setup

Install `xdg-desktop-portal`, `xdg-desktop-portal-wlr`, PipeWire, and a chooser
supported by xdpw (`slurp`, `fuzzel`, `wofi`, or another documented chooser).
The Shale package installs the portal routes, and a session from `shale-session` needs no more
setup: D-Bus starts the portals on demand. See [session integration](session-integration.md).
To choose another picker, set `chooser_type` and `chooser_cmd` in
`~/.config/xdg-desktop-portal-wlr/config` (`man 5 xdg-desktop-portal-wlr`).

After changing portal routing, terminate existing portal processes and start a
fresh Shale login session. Mixing portal processes inherited from another
desktop session is a common cause of an absent picker or a black stream.

## Verification

Check the public portal before testing a calling application:

```sh
busctl --user get-property org.freedesktop.portal.Desktop \
  /org/freedesktop/portal/desktop \
  org.freedesktop.portal.ScreenCast AvailableSourceTypes
```

The returned bitmask must contain monitor (`1`) and window (`2`) support. Then
test both source types in OBS or a WebRTC test page. A release validation run
must cover:

- monitor and individual-window selection;
- cursor hidden and visible modes;
- an obscured window and a window on an inactive workspace;
- resizing and closing the selected window;
- 30/60 fps sustained capture through idle and animated periods;
- DMA-BUF and SHM fallback, including a multi-GPU system when available;
- monitor disable, hotplug, scale, and transform changes during capture;
- session lock while capture is active.

The in-tree `capture_smoke` test checks sustained legacy output capture, then
exercises modern ext-image-copy output capture, foreign-toplevel discovery and
isolated SHM window capture. It requires a renderer-capable test environment;
the SceneFX GLES renderer cannot run in a container with no DRM render node.

`capture_hidden` hides a captured window in each way that takes its screen away, and checks that
the window keeps drawing. The capture then sets the pace of the window.

## Security model

Capture globals are hidden from clients carrying a Wayland security context.
Sandboxed applications must therefore use the desktop portal and its
user-controlled picker. Unsandboxed clients belonging to the logged-in user
retain direct access, matching the conventional wlroots trust model and
allowing portal and screenshot helpers to operate.
