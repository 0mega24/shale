> Historical record, archived 2026-10-05. Current scope, status, and work order live only in [MASTER.md](../../MASTER.md). Original location: `docs/rendering-parity-audit-2026-09-10.md`. Claims below are preserved history.

# Rendering parity audit — 2026-09-10

## Trigger screenshot

The long dark bands in `screenshot-20260910-131724.png` are not stale pieces
of the Nautilus or swaybg buffers. They align with the lower Ghostty windows,
contain each terminal's centered title and window controls, and stop at the
terminal edges. They are GTK client-side decorations (CSD).

`swaybg` is a layer-shell background client. It does not create an xdg
toplevel and cannot have an xdg title bar. The black areas in a `grim` capture
of a non-rectangular multi-output layout are also not scene nodes: they are
parts of the bounding rectangle in which no output exists.

The thin background-colored seams are consistent with Shale's configured
outer/inner gaps and rounded corners. This screenshot alone does not show the
old pixels from one unrelated window appearing inside another, so it is not
evidence of incomplete old-position damage.

## Comparison with Sway/SwayFX and Mango

| Concern | Sway/SwayFX/Mango invariant | Shale before this audit | Result |
|---|---|---|---|
| GTK decoration negotiation | Sway/SwayFX advertise both `xdg-decoration` and the legacy KDE server-decoration protocol; Mango also sets the legacy default to server-side | Only `xdg-decoration` was advertised, so Ghostty GTK could fall back to its own header bar | Fixed: advertise the legacy manager with server-side as its default |
| XDG surface ownership | One compositor wrapper owns the xdg surface tree; wlroots owns root/subsurface/popup lifecycle and positioning | Same basic structure | Sound; keep |
| Live surface resizing | Sway clips the xdg subsurface tree to committed geometry; it does not resize every child buffer. Mango filters scene surfaces and scales children selectively during animations | Shale set every buffer below the toplevel wrapper to the root window's destination size | Fixed: only the root surface receives root crop/destination size; children are restored to natural size |
| Corner rounding | The outer view is rounded; a popup is an independent surface | Shale assigned the outer radius to every non-popup child buffer, including subsurfaces | Fixed: apply outer corner radii only to the root surface buffer |
| Move/restack/destroy damage | Scene graph setters damage old and new extents; compositor code should not maintain a second damage model | Shale uses SceneFX scene setters throughout | No duplicate Shale damage tracker should be added |
| Blur-cache invalidation | Background/bottom layer changes invalidate the optimized background cache | Shale invalidates on background/bottom layer commits, maps, and unmaps; the pinned SceneFX revision contains the relevant blur damage fixes | Retain; add real-GPU visual stress tests |
| Configure/resize synchronization | Sway uses configure serials and transactions, showing/clipping a coherent committed surface until the client is ready | Shale uses a one-pixel "wiggle", immediate layout mutation, and root-buffer scaling while waiting | Highest remaining architectural risk |
| Open/close animation | Effects must not distort unrelated subsurfaces or popups; snapshots need explicit lifetime and output scheduling | Shale animates live root buffers on open and snapshots buffers on close | Functional, but should be replaced by a coherent view-level transform/snapshot pipeline for parity |

## Changes made in this audit

1. Added `wlr_server_decoration_manager` with server-side as the default,
   matching Sway/SwayFX protocol coverage. This lets compatible GTK clients
   omit their title bars without a per-application rule.
2. Restricted xdg geometry crop/destination sizing to the root toplevel
   surface. Subsurfaces and popups are no longer stretched to the root window
   size, and any destination size left by an older path is reset to natural.
3. Restricted outer corner radii to the root surface while retaining opacity
   propagation across the whole surface tree.

## Recommended next rendering rewrite

Do not replace SceneFX's damage accumulation with a Shale-owned tracker. The
next large change should instead replace the current live-buffer resize path:

1. Track requested and committed xdg geometry/configure serials separately.
2. Adopt a small transaction object per layout change, following Sway's
   pending/current model.
3. While a client is late, keep its last committed surface coherent and clip
   it to the pending container instead of sending the one-pixel wiggle.
4. Animate a view-level snapshot or a renderer-supported subtree transform;
   never assign the root dimensions to every child buffer.
5. Add a visual matrix with Ghostty, GTK4/libadwaita, Firefox, Chromium,
   layer-shell, popups, and Xwayland, captured with blur both enabled and
   disabled. Compare settled frames pixel-for-pixel and separately inspect
   intermediate animation frames.

Rofi should be treated as a layer-shell/override-style transient surface, not
as an ordinary tiled toplevel animation. A profile/rule disabling scale for
Rofi is a reasonable short-term policy, but it does not replace the transaction
rewrite above.
