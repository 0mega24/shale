# Wayland protocols

This page lists the Wayland protocols that shale offers to clients, for application and tool authors. A client in a sandbox
does not see [some of them](#hidden-from-a-sandbox).

| Area | Protocols |
| --- | --- |
| Buffers and timing | `wl_compositor`, `wl_subcompositor`, `wl_shm`, `linux-dmabuf-v1`, `single-pixel-buffer-v1`, `viewporter`, `fractional-scale-v1`, `alpha-modifier-v1`, `presentation-time`, `fifo-v1`, `commit-timing-v1`, `content-type-v1` |
| Windows | `xdg-shell`, `xdg-decoration`, KDE `server-decoration`, `xdg-activation-v1`, `xdg-dialog-v1`, `xdg-foreign-v2`, `xdg-toplevel-icon-v1`, `xdg-toplevel-drag-v1`, `xdg-system-bell-v1` |
| Shells | `wlr-layer-shell-v1` version 5, `ext-session-lock-v1`, `ext-workspace-v1`, `wlr-foreign-toplevel-management-v1`, `ext-foreign-toplevel-list-v1`, `ext-idle-notify-v1`, `idle-inhibit-v1` |
| Input | `wl_seat`, `cursor-shape-v1`, `tablet-v2`, `pointer-gestures-v1`, `pointer-constraints-v1`, `relative-pointer-v1`, `text-input-v3`, `input-method-v2`, `virtual-keyboard-v1`, `wlr-virtual-pointer-v1`, `keyboard-shortcuts-inhibit-v1`, `ext-transient-seat-v1` |
| Clipboard | `wl_data_device_manager`, `primary-selection-v1`, `wlr-data-control-v1`, `ext-data-control-v1` |
| Outputs | `wl_output`, `xdg-output`, `wlr-output-management-v1`, `wlr-output-power-management-v1` |
| Capture | `wlr-screencopy-v1`, `ext-image-copy-capture-v1` with outputs and windows as sources |

These protocols depend on the hardware or are only partly supported:

| Protocol | Limit |
| --- | --- |
| `linux-drm-syncobj-v1` | Only when the DRM driver supports timelines |
| `wl_drm` | Only when the renderer has a DRM device. For old clients |
| `wlr-gamma-control-v1` | Only when the output has a gamma table |
| `drm-lease-v1` | Only on the DRM backend, for outputs that are not part of the desktop, such as a headset. Locking the session ends the lease |
| `color-management-v1` | SDR descriptions. With `hdr` in `init.lua`, also PQ and BT.2020. No ICC profiles |
| `tearing-control-v1` | Only for a fullscreen window, with `render.allow_tearing` |

## Hidden from a sandbox

A client that connects through `security-context-v1`, as Flatpak applications do, does not see these globals and cannot bind
them. It captures the screen through the portal instead. `test/contract/protocols.py` reads this list and compares it with what
such a client receives.

- `zwlr_screencopy_manager_v1`
- `ext_image_copy_capture_manager_v1`
- `ext_output_image_capture_source_manager_v1`
- `ext_foreign_toplevel_image_capture_source_manager_v1`
- `zwlr_data_control_manager_v1`
- `ext_data_control_manager_v1`
- `zwp_virtual_keyboard_manager_v1`
- `zwlr_virtual_pointer_manager_v1`
- `zwp_input_method_manager_v2`
- `ext_transient_seat_manager_v1`
- `ext_foreign_toplevel_list_v1`
- `zwlr_foreign_toplevel_manager_v1`
- `ext_workspace_manager_v1`
- `zwlr_layer_shell_v1`
- `ext_session_lock_manager_v1`
- `zwlr_output_manager_v1`
- `zwlr_output_power_manager_v1`
- `zwlr_gamma_control_manager_v1`
- `wp_security_context_manager_v1`

`wp_drm_lease_device_v1` is hidden as well. No test checks it, because it exists only on the DRM backend.
