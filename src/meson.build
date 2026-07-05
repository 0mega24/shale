shale_sources = files(
  'main.c',
)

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
