shale_lib_sources = files(
  'render.c',
  'output.c',
  'output_management.c',
  'surface.c',
  'input.c',
  'seat.c',
  'monitor.c',
  'tree.c',
  'history.c',
  'scratchpad.c',
  'config.c',
  'child.c',
  'rule.c',
  'xwayland.c',
  'ipc_parse.c',
  'ipc_selector.c',
  'ipc_json.c',
  'ipc_events.c',
  'ipc_exec.c',
  'ipc_server.c',
  'bindings.c',
) + [xdg_shell_protocol_h]

shale_deps = [
  wlroots,
  wayland_server,
  xkbcommon,
  pixman,
  glesv2,
]

shale_lib = static_library(
  'shale_lib',
  shale_lib_sources,
  dependencies: shale_deps,
)

shale_lib_dep = declare_dependency(
  link_with: shale_lib,
  dependencies: shale_deps,
  include_directories: include_directories('.'),
)

shale_exe = executable(
  'shale',
  files('main.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
  install: true,
)
