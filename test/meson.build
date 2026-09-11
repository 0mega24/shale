test_parser_exe = executable(
  'test_parser',
  files('test_parser.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser', test_parser_exe, suite: 'unit')

test_selector_exe = executable(
  'test_selector',
  files('test_selector.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('selector', test_selector_exe, suite: 'unit')

test_tree_exe = executable(
  'test_tree',
  files('test_tree.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('tree', test_tree_exe, suite: 'unit')

test_animation_exe = executable(
  'test_animation',
  files('test_animation.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('animation', test_animation_exe, suite: 'unit')

test_overview_layout_exe = executable(
  'test_overview_layout',
  files('test_overview_layout.c'),
  dependencies: shale_lib_dep,
)
test('overview_layout', test_overview_layout_exe, suite: 'unit')

test_bindings_exe = executable(
  'test_bindings',
  files('test_bindings.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('bindings', test_bindings_exe, suite: 'unit')

test_child_exe = executable(
  'test_child',
  files('test_child.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('child', test_child_exe, suite: 'unit')

test_lua_config_exe = executable(
  'test_lua_config',
  files('test_lua_config.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('lua_config', test_lua_config_exe, suite: 'unit')

wayland_client = dependency('wayland-client', required: false)
xcb = dependency('xcb', required: false)

if wayland_client.found()
  xdg_shell_client_h = custom_target(
    'xdg-shell-client-protocol.h',
    input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
    output: 'xdg-shell-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  xdg_shell_client_c = custom_target(
    'xdg-shell-protocol-client.c',
    input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
    output: 'xdg-shell-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  headless_client_exe = executable(
    'headless_client',
    files('headless_client.c') + [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client],
  )

  # Vendored copy of subprojects/wlroots/protocol/wlr-screencopy-unstable-v1.xml
  # (meson's sandbox forbids reaching into a nested subproject's files
  # directly from the parent project).
  wlr_screencopy_xml = 'protocol/wlr-screencopy-unstable-v1.xml'
  screencopy_client_h = custom_target(
    'wlr-screencopy-unstable-v1-client-protocol.h',
    input: wlr_screencopy_xml,
    output: 'wlr-screencopy-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  screencopy_client_c = custom_target(
    'wlr-screencopy-unstable-v1-protocol-client.c',
    input: wlr_screencopy_xml,
    output: 'wlr-screencopy-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  screencopy_client_exe = executable(
    'screencopy_client',
    files('screencopy_client.c') + [screencopy_client_h, screencopy_client_c],
    dependencies: [wayland_client],
    link_args: ['-lm'],
  )

  contract_test = find_program('contract_test.sh')
  contract_multimonitor_test = find_program('contract_multimonitor.sh')
  contract_three_monitor_test = find_program('contract_three_monitor.sh')
  contract_restart_cleanup_test = find_program('contract_restart_cleanup.sh')
  contract_floating_close_test = find_program('contract_floating_close.sh')

  test(
    'contract',
    contract_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_multimonitor',
    contract_multimonitor_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_three_monitor',
    contract_three_monitor_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_restart_cleanup',
    contract_restart_cleanup_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_floating_close',
    contract_floating_close_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  screencopy_smoke_test = find_program('screencopy_smoke.sh')
  test(
    'screencopy_smoke',
    screencopy_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'SCREENCOPY_CLIENT_BIN': screencopy_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
endif

if xcb.found()
  x11_client_exe = executable(
    'x11_client',
    files('x11_client.c'),
    dependencies: [xcb],
  )

  contract_xwayland_test = find_program('contract_xwayland.sh')
  test(
    'contract_xwayland',
    contract_xwayland_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'X11_CLIENT_BIN': x11_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
endif
