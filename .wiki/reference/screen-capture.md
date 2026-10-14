> Reference only. Current scope, implementation status, debt, and gates are maintained in [MASTER.md](../MASTER.md).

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
Copy the supplied configurations into the user configuration directory:

```sh
mkdir -p ~/.config/xdg-desktop-portal ~/.config/xdg-desktop-portal-wlr
cp contrib/xdg-desktop-portal/shale-portals.conf \
  ~/.config/xdg-desktop-portal/shale-portals.conf
cp contrib/xdg-desktop-portal-wlr/config \
  ~/.config/xdg-desktop-portal-wlr/config
```

The example Lua configuration imports `WAYLAND_DISPLAY` and the Shale desktop
identity into D-Bus activation and starts the portal processes on non-systemd
sessions. On a desktop with working user-service activation, the services can
instead be allowed to start on demand.

It advertises `XDG_CURRENT_DESKTOP=shale:wlroots`, placing the compositor's
specific portal routing ahead of the generic wlroots fallback.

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

The in-tree `screencopy_smoke` checks sustained legacy output capture. The
`ext_image_copy_smoke` test exercises modern foreign-toplevel discovery and
isolated SHM window capture. Both require a renderer-capable test environment;
the SceneFX GLES renderer cannot run in a container with no DRM render node.

## Security model

Capture globals are hidden from clients carrying a Wayland security context.
Sandboxed applications must therefore use the desktop portal and its
user-controlled picker. Unsandboxed clients belonging to the logged-in user
retain direct access, matching the conventional wlroots trust model and
allowing portal and screenshot helpers to operate.
