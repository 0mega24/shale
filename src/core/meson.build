# The window model. Nothing in the compositor uses it before stage 6 (docs/roadmap.md).
libm = cc.find_library('m', required: false)
shale_core = static_library('shale_core',
  files('model.c', 'resolve.c', 'rules.c', 'screen.c', 'table.c', 'tree.c', 'window.c', 'workspace.c'),
  include_directories: include_directories('..'),
  dependencies: libm,
  link_with: shale_base,
)
shale_core_dep = declare_dependency(
  link_with: shale_core,
  dependencies: libm,
  include_directories: include_directories('..'),
)
