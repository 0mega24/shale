# src/render.c and src/shaders/ are dropped (docs/audit.md): scenefx owns
# damage tracking, blur, shadow, and per-window SDF corners now. output.c's
# frame path, and the render_corner_* counters in shale.h/surface.c/
# ipc/dispatch.c, are Phase 1 rewrite work (docs/roadmap.md) to wire fx_scene
# in — this tree intentionally does not link until that lands.
shale_lib_sources = files(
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
  'ipc/parse.c',
  'ipc/selector.c',
  'ipc/query.c',
  'ipc/subscribe.c',
  'ipc/dispatch.c',
  'ipc/server.c',
  'keybind.c',
) + [xdg_shell_protocol_h]

shale_deps = [
  scenefx,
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
