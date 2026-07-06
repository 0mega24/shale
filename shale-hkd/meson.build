hkd_expand_lib = static_library(
  'hkd_expand',
  files('expand.c'),
)

hkd_expand_dep = declare_dependency(
  link_with: hkd_expand_lib,
  include_directories: include_directories('.'),
)

shale_hkd_exe = executable(
  'shale-hkd',
  files('main.c'),
  dependencies: hkd_expand_dep,
  install: true,
)

test_expand_exe = executable(
  'test_expand',
  files('test_expand.c'),
  dependencies: hkd_expand_dep,
)
test('expand', test_expand_exe, suite: 'shale-hkd')
