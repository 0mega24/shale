# SPDX-License-Identifier: BSD-2-Clause
# The window model. Only src/window/placement.c talks to it.
libm = cc.find_library('m', required: false)
# The random tests run millions of steps in it. A debugger can still follow -Og.
core_speed = get_option('optimization') == '0' ? 'g' : get_option('optimization')
shale_core = static_library('shale_core',
  files('canvas.c', 'canvas_join.c', 'custom_layout.c', 'model.c', 'resolve.c', 'columns.c', 'workspace_lines.c', 'monitor.c', 'span.c', 'table.c', 'tabs.c', 'tree.c', 'window.c', 'workspace.c'),
  include_directories: include_directories('..'),
  dependencies: libm,
  link_with: shale_base,
  override_options: ['optimization=' + core_speed],
)
shale_core_dep = declare_dependency(
  link_with: shale_core,
  dependencies: libm,
  include_directories: include_directories('..'),
)
