# src/render.c and src/shaders/ are dropped (.wiki/archive/docs/audit.md): scenefx owns
# damage tracking, blur, and per-window SDF corners now.
shale_lib_sources = files(
  'animation.c',
  'animation_profile.c',
  'overview_layout.c',
	'overview.c',
  'easymotion.c',
  'fx.c',
  'output.c',
  'output_management.c',
  'surface.c',
  'input.c',
  'seat.c',
  'touch.c',
  'tablet.c',
  'monitor.c',
  'monitor_profile.c',
  'workspace_group.c',
  'tree.c',
  'history.c',
  'scratchpad.c',
  'layer.c',
  'log.c',
  'session_lock.c',
  'config.c',
  'config_lua.c',
  'idle.c',
  'protocols.c',
  'gestures.c',
  'constraints.c',
  'text_input.c',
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
  'ipc/json_parse.c',
  'ipc/state.c',
  'keybind.c',
) + [xdg_shell_protocol_h]

shale_deps = [
  scenefx,
  wlroots,
  wayland_server,
  xkbcommon,
  luajit,
  pixman,
  glesv2,
  cairo,
  pango,
  pangocairo,
  fontconfig,
  freetype2,
]

wlroots_protocol_build_dir = meson.project_build_root() / 'subprojects/wlroots/protocol'

shale_lib = static_library(
  'shale_lib',
  shale_lib_sources,
  dependencies: shale_deps,
  c_args: ['-I' + wlroots_protocol_build_dir],
)

shale_lib_dep = declare_dependency(
  link_with: shale_lib,
  dependencies: shale_deps,
  include_directories: include_directories('.'),
  compile_args: ['-I' + wlroots_protocol_build_dir],
)

shale_exe = executable(
  'shale',
  files('main.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
  install: true,
)
