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

test_hkd_load = find_program('test_hkd_load.sh')
test(
  'load',
  test_hkd_load,
  suite: 'shale-hkd',
  env: {
    'HKD_BIN': shale_hkd_exe.full_path(),
    'HKD_FIXTURE': meson.current_source_dir() / 'fixtures/phase4.sxhkdrc',
  },
)

test_real_sxhkdrc = find_program('test_real_sxhkdrc.sh')
test(
  'real_sxhkdrc',
  test_real_sxhkdrc,
  suite: 'shale-hkd',
  env: {
    'HKD_BIN': shale_hkd_exe.full_path(),
    'HKD_FIXTURE': meson.current_source_dir() / 'fixtures/real_sxhkdrc',
  },
)
