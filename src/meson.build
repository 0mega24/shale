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
  ['wlr-layer-shell-unstable-v1', meson.project_source_root() / 'test/protocol/wlr-layer-shell-unstable-v1.xml'],
  ['wlr-output-power-management-unstable-v1', meson.project_source_root() / 'test/protocol/wlr-output-power-management-unstable-v1.xml'],
  ['pointer-gestures-unstable-v1', wl_protocol_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml'],
]
  wlroots_generated += custom_target(protocol[0] + '-protocol.h',
    input: protocol[1], output: protocol[0] + '-protocol.h',
    command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'])
endforeach

# No wlroots, SceneFX, wayland or Lua here: these two libraries get no dependencies.
shale_base = static_library('shale_base', files('log.c'))
subdir('core')

shale_lib_sources = files(
  'animation.c',
  'animation_profile.c',
  'overview_layout.c',
	'overview.c',
  'move_chord.c',
  'mirror.c',
  'private.c',
  'fx.c',
  'output.c',
  'context.c',
  'output_management.c',
  'surface.c',
  'scene_effects.c',
  'input.c',
  'input_devices.c',
  'seat.c',
  'touch.c',
  'triggers.c',
  'tablet.c',
  'monitor.c',
  'monitor_profile.c',
  'placement.c',
  'workspace_group.c',
  'tree.c',
  'model_check.c',
  'events/compare.c',
  'events/listen.c',
  'events/messages.c',
  'events/records.c',
  'events/session.c',
  'events/stream.c',
  'tree_presel.c',
  'tree_floating.c',
  'tree_effects.c',
  'tree_layout.c',
  'history.c',
  'scratchpad.c',
  'layer.c',
  'session_lock.c',
  'config.c',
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
  'idle.c',
  'protocols.c',
  'gestures.c',
  'constraints.c',
  'text_input.c',
  'window_state.c',
  'session_environment.c',
  'transient_seat.c',
  'toplevel_drag.c',
  'dnd.c',
  'pacing.c',
  'syncobj.c',
  'workspace_protocol.c',
  'input_method.c',
  'drm_lease.c',
  'child.c',
  'rule.c',
  'xwayland.c',
  'ipc/parse.c',
  'ipc/selector.c',
  'ipc/query.c',
  'ipc/subscribe.c',
  'ipc/dispatch.c',
  'ipc/server.c',
  'ipc/names.c',
  'ipc/state.c',
  'ipc/strbuf.c',
  'keybind.c',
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
