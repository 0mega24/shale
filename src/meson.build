shale_sources = files(
  'main.c',
  'output.c',
  'surface.c',
  'input.c',
  'seat.c',
  'tree.c',
  'history.c',
  'scratchpad.c',
) + [xdg_shell_protocol_h]

shale_deps = [
  wlroots,
  wayland_server,
  xkbcommon,
  pixman,
]

executable(
  'shale',
  shale_sources,
  dependencies: shale_deps,
  install: true,
)
