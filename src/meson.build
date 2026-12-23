pacing_generated = []
foreach protocol : [['fifo-v1', 'fifo/fifo-v1.xml'], ['commit-timing-v1', 'commit-timing/commit-timing-v1.xml'], ['xdg-toplevel-drag-v1', 'xdg-toplevel-drag/xdg-toplevel-drag-v1.xml']]
  pacing_generated += custom_target(protocol[0] + '-server-protocol.h',
    input: wl_protocol_dir / 'staging' / protocol[1], output: protocol[0] + '-server-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
  pacing_generated += custom_target(protocol[0] + '-server-protocol.c',
    input: wl_protocol_dir / 'staging' / protocol[1], output: protocol[0] + '-server-protocol.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach
# wlroots public headers require these generated headers, including in system builds.
wlroots_generated = []
foreach protocol : [
  ['wlr-layer-shell-unstable-v1', meson.project_source_root() / 'protocol/wlr-layer-shell-unstable-v1.xml'],
  ['wlr-output-power-management-unstable-v1', meson.project_source_root() / 'protocol/wlr-output-power-management-unstable-v1.xml'],
  ['pointer-gestures-unstable-v1', wl_protocol_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml'],
]
  wlroots_generated += custom_target(protocol[0] + '-protocol.h',
    input: protocol[1], output: protocol[0] + '-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
endforeach

# No wlroots, SceneFX, wayland or Lua here: these two libraries get no dependencies.
shale_base = static_library('shale_base', files('base/log.c'))
subdir('core')

shale_lib_sources = files(
  'base/child.c',
  'base/session_environment.c',
  'config/config.c',
  'config/lua_api.c',
  'config/lua_apply.c',
  'config/lua_bind.c',
  'config/lua_calls.c',
  'config/lua_commands.c',
  'config/lua_errors.c',
  'config/lua_hooks.c',
  'config/lua_load.c',
  'config/lua_modules.c',
  'config/lua_screen.c',
  'config/lua_timers.c',
  'config/lua_values.c',
  'events/compare.c',
  'events/listen.c',
  'events/messages.c',
  'events/records.c',
  'events/session.c',
  'events/stream.c',
  'input/constraints.c',
  'input/dnd.c',
  'input/focus.c',
  'input/gestures.c',
  'input/input.c',
  'input/input_devices.c',
  'input/input_method.c',
  'input/keybind.c',
  'input/move_chord.c',
  'input/pointer.c',
  'input/pointer_drag.c',
  'input/protocols.c',
  'input/seat.c',
  'input/tablet.c',
  'input/text_input.c',
  'input/tiled_move.c',
  'input/toplevel_drag.c',
  'input/touch.c',
  'input/transient_seat.c',
  'input/triggers.c',
  'ipc/dispatch.c',
  'ipc/names.c',
  'ipc/parse.c',
  'ipc/query.c',
  'ipc/selector.c',
  'ipc/server.c',
  'ipc/state.c',
  'ipc/strbuf.c',
  'output/capture.c',
  'output/drm_lease.c',
  'output/mirror.c',
  'output/monitor.c',
  'output/monitor_profile.c',
  'output/output.c',
  'output/output_management.c',
  'output/pacing.c',
  'output/private.c',
  'output/vrr.c',
  'output/zoom.c',
  'render/animation.c',
  'render/animation_profile.c',
  'render/context.c',
  'render/fx.c',
  'render/scene_effects.c',
  'render/syncobj.c',
  'render/tree_effects.c',
  'render/window_animation.c',
  'render/window_effects.c',
  'shell/foreign_toplevel.c',
  'shell/idle.c',
  'shell/layer.c',
  'shell/overview.c',
  'shell/overview_layout.c',
  'shell/session_lock.c',
  'shell/workspace_protocol.c',
  'window/content.c',
  'window/history.c',
  'window/map.c',
  'window/model_check.c',
  'window/placement.c',
  'window/popup.c',
  'window/rule.c',
  'window/scratchpad.c',
  'window/toplevel.c',
  'window/tree.c',
  'window/tree_floating.c',
  'window/tree_layout.c',
  'window/tree_presel.c',
  'window/window_state.c',
  'window/xdg_toplevel.c',
  'window/xwayland.c',
) + [xdg_shell_protocol_h, xdg_shell_protocol_c] + pacing_generated + wlroots_generated

shale_deps = [
  scenefx,
  wlroots,
  wayland_server,
  xkbcommon,
  libinput,
  luajit,
  yyjson,
  pixman,
  egl,
  glesv2,
  xcb_dep,
]

shale_lib = static_library(
  'shale_lib',
  shale_lib_sources,
  dependencies: shale_deps,
  link_with: [shale_base, shale_core],
)

shale_lib_dep = declare_dependency(
  link_with: shale_lib,
  dependencies: shale_deps,
  include_directories: include_directories('.'),
  sources: wlroots_generated,
)

shale_exe = executable(
  'shale',
  files('main.c') + [xdg_shell_protocol_h, xdg_shell_protocol_c] + pacing_generated,
  dependencies: shale_lib_dep,
  install: true,
)
