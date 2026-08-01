test_parser_exe = executable(
  'test_parser',
  files('test_parser.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser', test_parser_exe)

test_selector_exe = executable(
  'test_selector',
  files('test_selector.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('selector', test_selector_exe)

test_tree_exe = executable(
  'test_tree',
  files('test_tree.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('tree', test_tree_exe)

test_animation_exe = executable(
  'test_animation',
  files('test_animation.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('animation', test_animation_exe)

test_bindings_exe = executable(
  'test_bindings',
  files('test_bindings.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('bindings', test_bindings_exe)

test_child_exe = executable(
  'test_child',
  files('test_child.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('child', test_child_exe)

test_lua_config_exe = executable(
  'test_lua_config',
  files('test_lua_config.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('lua_config', test_lua_config_exe)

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
  layer_shell_client_exe = executable(
    'layer_shell_client',
    files('layer_shell_client.c'),
    dependencies: [wayland_client],
  )

  # wlr-screencopy-unstable-v1's client bindings, for screencopy_client.c
  # (Phase 1 blur visual-evidence: see docs/phase-audit.md). The .xml ships
  # inside the wlroots subproject rather than wayland-protocols.
  wlr_screencopy_xml = meson.project_source_root() / 'subprojects/wlroots/protocol/wlr-screencopy-unstable-v1.xml'
  screencopy_client_h = custom_target(
    'wlr-screencopy-unstable-v1-client-protocol.h',
    output: 'wlr-screencopy-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', wlr_screencopy_xml, '@OUTPUT@'],
  )
  screencopy_client_c = custom_target(
    'wlr-screencopy-unstable-v1-protocol-client.c',
    output: 'wlr-screencopy-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', wlr_screencopy_xml, '@OUTPUT@'],
  )
  screencopy_client_exe = executable(
    'screencopy_client',
    files('screencopy_client.c') + [screencopy_client_h, screencopy_client_c],
    dependencies: [wayland_client],
  )

  # test/contract/*.sh are sourced at runtime by contract_test.sh; they
  # aren't build inputs, so meson has nothing to track them as, but keep
  # them in the source tree next to the entry point.
  contract_test = find_program('contract_test.sh')
  contract_multimonitor_test = find_program('contract_multimonitor.sh')
  contract_three_monitor_test = find_program('contract_three_monitor.sh')
  contract_restart_cleanup_test = find_program('contract_restart_cleanup.sh')
  layer_shell_smoke_test = find_program('layer_shell_smoke.sh')
  effects_gles_smoke_test = find_program('effects_gles_smoke.sh')
  effects_visual_xephyr_smoke_test = find_program('effects_visual_xephyr_smoke.sh')
  effects_visual_screencopy_smoke_test = find_program('effects_visual_screencopy_smoke.sh')
  state_transition_smoke_test = find_program('state_transition_smoke.sh')
  transient_resize_smoke_test = find_program('transient_resize_smoke.sh')
  floating_resync_smoke_test = find_program('floating_resync_smoke.sh')
  phase2_geometry_visual_smoke_test = find_program('phase2_geometry_visual_smoke.sh')
  animation_close_smoke_test = find_program('animation_close_smoke.sh')
  animation_geometry_smoke_test = find_program('animation_geometry_smoke.sh')
  animation_profile_smoke_test = find_program('animation_profile_smoke.sh')
  lua_config_smoke_test = find_program('lua_config_smoke.sh')
  lua_config_stage4b_smoke_test = find_program('lua_config_stage4b_smoke.sh')
  lua_config_stage4c_smoke_test = find_program('lua_config_stage4c_smoke.sh')
  scratchpad_toggle_race_smoke_test = find_program('scratchpad_toggle_race_smoke.sh')
  test(
    'contract',
    contract_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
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
  )
  test(
    'contract_restart_cleanup',
    contract_restart_cleanup_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'layer_shell_smoke',
    layer_shell_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'LAYER_SHELL_CLIENT_BIN': layer_shell_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'effects_gles_smoke',
    effects_gles_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'effects_visual_xephyr_smoke',
    effects_visual_xephyr_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'effects_visual_screencopy_smoke',
    effects_visual_screencopy_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'SCREENCOPY_CLIENT_BIN': screencopy_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'state_transition_smoke',
    state_transition_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'transient_resize_smoke',
    transient_resize_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'floating_resync_smoke',
    floating_resync_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'phase2_geometry_visual_smoke',
    phase2_geometry_visual_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'SCREENCOPY_CLIENT_BIN': screencopy_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'animation_close_smoke',
    animation_close_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'animation_geometry_smoke',
    animation_geometry_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'animation_profile_smoke',
    animation_profile_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )

  test(
    'lua_config_smoke',
    lua_config_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'lua_config_stage4b_smoke',
    lua_config_stage4b_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'lua_config_stage4c_smoke',
    lua_config_stage4c_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
  )
  test(
    'scratchpad_toggle_race_smoke',
    scratchpad_toggle_race_smoke_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
  )

  contract_floating_close_test = find_program('contract_floating_close.sh')
  test(
    'contract_floating_close',
    contract_floating_close_test,
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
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
  )
endif
