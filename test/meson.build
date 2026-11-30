# A shale session exports SHALE_SOCKET. A test must never reach that live compositor.
add_test_setup('default', env: {'SHALE_SOCKET': ''}, is_default: true)

xwayland_lifecycle_unit = executable('test_xwayland_lifecycle',
  files('test_xwayland_lifecycle.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('xwayland_lifecycle', xwayland_lifecycle_unit, suite: 'unit')

tablet_unit = executable('test_tablet', files('test_tablet.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('tablet', tablet_unit, suite: 'unit')

input_unit = executable('test_input_config', files('test_input_config.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('input_config', input_unit, suite: 'unit')

syncobj_unit = executable('test_syncobj', files('test_syncobj.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('syncobj', syncobj_unit, suite: 'unit')

drm_lease_unit = executable('test_drm_lease', files('test_drm_lease.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('drm_lease', drm_lease_unit, suite: 'unit')

output_modes_unit = executable('test_output_modes',
  files('test_output_modes.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('output_modes', output_modes_unit, suite: 'unit')

test_parser_exe = executable(
  'test_parser',
  files('test_parser.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser', test_parser_exe, suite: 'unit')

ipc_emit_unit = executable('test_ipc_emit',
  files('test_ipc_emit.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
  link_args: ['-Wl,--wrap=shale_xmalloc'])
test('ipc_emit', ipc_emit_unit, suite: 'unit')

test_selector_exe = executable(
  'test_selector',
  files('test_selector.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('selector', test_selector_exe, suite: 'unit')

json_parse_unit = executable('test_json_parse',
  files('test_json_parse.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('json_parse', json_parse_unit, suite: 'unit')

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

test_overview_button_exe = executable(
  'test_overview_button',
  files('test_overview_button.c'),
  dependencies: shale_lib_dep,
)
test('overview_button', test_overview_button_exe, suite: 'unit')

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
test('lua_config', test_lua_config_exe, suite: 'unit',
  env: {'SHALE_CONFIG_DOC': meson.project_source_root() / 'docs/configuration-and-features.md'})

wayland_client = dependency('wayland-client', required: false)
xcb = dependency('xcb', required: false)

if wayland_client.found()
  desktop_protocol_generated = []
  desktop_protocol_xmls = [
    ['wlr-gamma-control-unstable-v1', 'protocol/wlr-gamma-control-unstable-v1.xml'],
    ['wlr-data-control-unstable-v1', 'protocol/wlr-data-control-unstable-v1.xml'],
    ['viewporter', wl_protocol_dir / 'stable/viewporter/viewporter.xml'],
    ['fractional-scale-v1', wl_protocol_dir / 'staging/fractional-scale/fractional-scale-v1.xml'],
    ['single-pixel-buffer-v1', wl_protocol_dir / 'staging/single-pixel-buffer/single-pixel-buffer-v1.xml'],
    ['alpha-modifier-v1', wl_protocol_dir / 'staging/alpha-modifier/alpha-modifier-v1.xml'],
    ['presentation-time', wl_protocol_dir / 'stable/presentation-time/presentation-time.xml'],
    ['xdg-decoration-unstable-v1', wl_protocol_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml'],
    ['server-decoration', 'protocol/server-decoration.xml'],
    ['cursor-shape-v1', wl_protocol_dir / 'staging/cursor-shape/cursor-shape-v1.xml'],
    ['tablet-v2', wl_protocol_dir / 'stable/tablet/tablet-v2.xml'],
    ['wlr-foreign-toplevel-management-unstable-v1', 'protocol/wlr-foreign-toplevel-management-unstable-v1.xml'],
    ['wlr-layer-shell-unstable-v1', 'protocol/wlr-layer-shell-unstable-v1.xml'],
    ['xdg-activation-v1', wl_protocol_dir / 'staging/xdg-activation/xdg-activation-v1.xml'],
    ['ext-transient-seat-v1', wl_protocol_dir / 'staging/ext-transient-seat/ext-transient-seat-v1.xml'],
    ['xdg-toplevel-drag-v1', wl_protocol_dir / 'staging/xdg-toplevel-drag/xdg-toplevel-drag-v1.xml'],
    ['fifo-v1', wl_protocol_dir / 'staging/fifo/fifo-v1.xml'],
    ['commit-timing-v1', wl_protocol_dir / 'staging/commit-timing/commit-timing-v1.xml'],
    ['ext-workspace-v1', wl_protocol_dir / 'staging/ext-workspace/ext-workspace-v1.xml'],
    ['tearing-control-v1', wl_protocol_dir / 'staging/tearing-control/tearing-control-v1.xml'],
    ['input-method-unstable-v2', 'protocol/input-method-unstable-v2.xml'],
    ['text-input-unstable-v3', wl_protocol_dir / 'unstable/text-input/text-input-unstable-v3.xml'],
    ['color-management-v1', wl_protocol_dir / 'staging/color-management/color-management-v1.xml'],
    ['wlr-export-dmabuf-unstable-v1', 'protocol/wlr-export-dmabuf-unstable-v1.xml'],
    ['drm', 'protocol/drm.xml'],
    ['xdg-toplevel-icon-v1', wl_protocol_dir / 'staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml'],
    ['xdg-dialog-v1', wl_protocol_dir / 'staging/xdg-dialog/xdg-dialog-v1.xml'],
    ['keyboard-shortcuts-inhibit-unstable-v1', wl_protocol_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml'],
    ['virtual-keyboard-unstable-v1', 'protocol/virtual-keyboard-unstable-v1.xml'],
    ['wlr-virtual-pointer-unstable-v1', 'protocol/wlr-virtual-pointer-unstable-v1.xml'],
    ['wlr-output-management-unstable-v1', 'protocol/wlr-output-management-unstable-v1.xml'],
    ['content-type-v1', wl_protocol_dir / 'staging/content-type/content-type-v1.xml'],
    ['ext-data-control-v1', wl_protocol_dir / 'staging/ext-data-control/ext-data-control-v1.xml'],
    ['primary-selection-unstable-v1', wl_protocol_dir / 'unstable/primary-selection/primary-selection-unstable-v1.xml'],
    ['idle-inhibit-unstable-v1', wl_protocol_dir / 'unstable/idle-inhibit/idle-inhibit-unstable-v1.xml'],
    ['wlr-output-power-management-unstable-v1', 'protocol/wlr-output-power-management-unstable-v1.xml'],
    ['xdg-foreign-unstable-v2', wl_protocol_dir / 'unstable/xdg-foreign/xdg-foreign-unstable-v2.xml'],
    ['xdg-system-bell-v1', wl_protocol_dir / 'staging/xdg-system-bell/xdg-system-bell-v1.xml'],
    ['ext-idle-notify-v1', wl_protocol_dir / 'staging/ext-idle-notify/ext-idle-notify-v1.xml'],
  ]
  foreach protocol : desktop_protocol_xmls
    desktop_protocol_generated += custom_target(
      protocol[0] + '-client-protocol.h',
      input: protocol[1], output: protocol[0] + '-client-protocol.h',
      command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
    )
    desktop_protocol_generated += custom_target(
      protocol[0] + '-protocol-client.c',
      input: protocol[1], output: protocol[0] + '-protocol-client.c',
      command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
    )
  endforeach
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
    files('layer_shell_client.c') + [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client],
  )
  relative_client_h = custom_target(
    'relative-pointer-unstable-v1-client-protocol.h',
    input: wl_protocol_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
    output: 'relative-pointer-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  relative_client_c = custom_target(
    'relative-pointer-unstable-v1-protocol-client.c',
    input: wl_protocol_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
    output: 'relative-pointer-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  gesture_client_h = custom_target(
    'pointer-gestures-unstable-v1-client-protocol.h',
    input: wl_protocol_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml',
    output: 'pointer-gestures-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  gesture_client_c = custom_target(
    'pointer-gestures-unstable-v1-protocol-client.c',
    input: wl_protocol_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml',
    output: 'pointer-gestures-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  constraint_client_h = custom_target('pointer-constraints-unstable-v1-client-protocol.h',
    input: wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
    output: 'pointer-constraints-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  constraint_client_c = custom_target('pointer-constraints-unstable-v1-protocol-client.c',
    input: wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
    output: 'pointer-constraints-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  constraint_unit = executable('test_pointer_constraints',
    files('test_pointer_constraints.c') + [constraint_client_h, constraint_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client])
  test('pointer_constraints', constraint_unit, suite: 'unit', timeout: 15)

  gesture_unit = executable('test_pointer_gestures',
    files('test_pointer_gestures.c') + [gesture_client_h, gesture_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client],
  )
  test('pointer_gestures', gesture_unit, suite: 'unit', timeout: 15)

  relative_pointer_unit = executable('test_relative_pointer',
    files('test_relative_pointer.c') + [relative_client_h, relative_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client],
  )
  test('relative_pointer', relative_pointer_unit, suite: 'unit', timeout: 15)

  desktop_protocol_client_exe = executable(
    'desktop_protocol_client',
    files('desktop_protocol_client.c') + desktop_protocol_generated +
      [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client, xkbcommon],
    link_args: ['-lm'],
  )
  input_driver_exe = executable('wayland_input_driver',
    files('wayland_input_driver.c') + desktop_protocol_generated + [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client, xkbcommon])
  if xcb.found()
    pattern_client_exe = executable('x11_pattern_client', files('x11_pattern_client.c'), dependencies: xcb)
    overlay_client_exe = executable('x11_overlay_client', files('x11_overlay_client.c'), dependencies: xcb)
    test('screenshot_workflow', find_program('screenshot_workflow.py'),
      suite: 'contract', timeout: 30,
      depends: [shale_exe, shalec_exe, input_driver_exe, pattern_client_exe],
      env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
            'INPUT_DRIVER_BIN': input_driver_exe.full_path(), 'PATTERN_CLIENT_BIN': pattern_client_exe.full_path()})
    test('desktop_session_cleanup', find_program('desktop_session_cleanup.py'),
      suite: 'contract', timeout: 30, depends: [shale_exe, shalec_exe],
      env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path()})
    test('x11_overlay_input_render', find_program('x11_overlay_contract.py'),
      suite: 'contract', timeout: 30,
      depends: [shale_exe, shalec_exe, input_driver_exe, overlay_client_exe],
      env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
            'INPUT_DRIVER_BIN': input_driver_exe.full_path(), 'OVERLAY_CLIENT_BIN': overlay_client_exe.full_path()})
    test('x11_popup_lifecycle', find_program('x11_overlay_contract.py'),
      suite: 'contract', timeout: 30,
      depends: [shale_exe, shalec_exe, input_driver_exe, overlay_client_exe],
      env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
            'INPUT_DRIVER_BIN': input_driver_exe.full_path(), 'OVERLAY_CLIENT_BIN': overlay_client_exe.full_path(), 'SHALE_OVERLAY_MENU': '1'})
  endif
  desktop_protocol_cases = ['shell-map', 'xdg-shell', 'clipboard', 'primary', 'idle', 'power', 'foreign', 'bell', 'registry', 'content-type', 'dmabuf', 'output-scale', 'virtual-pointer', 'virtual-keyboard', 'shortcuts', 'dialog', 'icon', 'legacy-drm', 'export-dmabuf', 'color-management', 'text-input', 'input-method', 'tearing', 'workspace', 'pacing', 'drag-drop', 'drag-invalid', 'toplevel-drag', 'transient-seat', 'activation', 'window-state', 'popup', 'fullscreen-output', 'initial-fullscreen', 'layer-focus', 'foreign-controls', 'cursor-shape', 'subsurface', 'kde-decoration', 'viewport', 'fractional-scale', 'single-pixel', 'alpha', 'presentation', 'decoration', 'wlr-clipboard', 'gamma', 'foreign-parent', 'foreign-idle', 'dialog-default', 'urgency']
  desktop_protocol_cases += ['workspace-focus', 'content-crop', 'underscan']
  foreach protocol_case : desktop_protocol_cases
    test('wayland_' + protocol_case, find_program('desktop_protocol_contract.py'),
      args: [protocol_case],
      depends: [shale_exe, shalec_exe, desktop_protocol_client_exe, headless_client_exe, input_driver_exe],
      env: {
        'SHALE_BIN': shale_exe.full_path(),
        'SHALEC_BIN': shalec_exe.full_path(),
        'DESKTOP_PROTOCOL_CLIENT_BIN': desktop_protocol_client_exe.full_path(),
        'INPUT_DRIVER_BIN': input_driver_exe.full_path(),
        'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      },
      timeout: 30, suite: 'contract',
    )
  endforeach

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

  ext_capture_protocols = [
    'ext-foreign-toplevel-list-v1',
    'ext-image-capture-source-v1',
    'ext-image-copy-capture-v1',
  ]
  ext_capture_client_generated = []
  foreach protocol : ext_capture_protocols
    protocol_xml = 'protocol/' + protocol + '.xml'
    ext_capture_client_generated += custom_target(
      protocol + '-client-protocol.h',
      input: protocol_xml,
      output: protocol + '-client-protocol.h',
      command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
    )
    ext_capture_client_generated += custom_target(
      protocol + '-protocol-client.c',
      input: protocol_xml,
      output: protocol + '-protocol-client.c',
      command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
    )
  endforeach
  ext_image_copy_client_exe = executable(
    'ext_image_copy_client',
    files('ext_image_copy_client.c') + ext_capture_client_generated,
    dependencies: [wayland_client],
  )

  security_context_xml = 'protocol/security-context-v1.xml'
  security_context_client_h = custom_target(
    'security-context-v1-client-protocol.h',
    input: security_context_xml,
    output: 'security-context-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  security_context_client_c = custom_target(
    'security-context-v1-protocol-client.c',
    input: security_context_xml,
    output: 'security-context-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  security_context_client_exe = executable(
    'security_context_client',
    files('security_context_client.c') + [
      security_context_client_h,
      security_context_client_c,
    ],
    dependencies: [wayland_client],
  )

  session_lock_xml = wl_protocol_dir / 'staging/ext-session-lock/ext-session-lock-v1.xml'
  session_lock_client_h = custom_target(
    'ext-session-lock-v1-client-protocol.h',
    input: session_lock_xml,
    output: 'ext-session-lock-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
  )
  session_lock_client_c = custom_target(
    'ext-session-lock-v1-protocol-client.c',
    input: session_lock_xml,
    output: 'ext-session-lock-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'],
  )
  session_lock_unit_exe = executable(
    'test_session_lock',
    files('test_session_lock.c') + [session_lock_client_h, session_lock_client_c, xdg_shell_protocol_h],
    dependencies: shale_lib_dep,
  )
  test('session_lock', session_lock_unit_exe, suite: 'unit')
  session_lock_client_exe = executable(
    'session_lock_client',
    files('session_lock_client.c') + [session_lock_client_h, session_lock_client_c],
    dependencies: [wayland_client],
  )
  session_lock_test = find_program('session_lock_contract.py')
  test(
    'session_lock_contract',
    session_lock_test,
    depends: [shale_exe, shalec_exe, headless_client_exe, session_lock_client_exe,
      screencopy_client_exe, ext_image_copy_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'LOCK_CLIENT_BIN': session_lock_client_exe.full_path(),
      'SCREENCOPY_CLIENT_BIN': screencopy_client_exe.full_path(),
      'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  contract_test = find_program('contract_test.sh')
  contract_multimonitor_test = find_program('contract_multimonitor.sh')
  contract_three_monitor_test = find_program('contract_three_monitor.sh')
  contract_restart_cleanup_test = find_program('contract_restart_cleanup.sh')
  contract_floating_close_test = find_program('contract_floating_close.sh')

  test(
    'contract',
    contract_test,
    depends: [shale_exe, shalec_exe, headless_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'exit_check_contract',
    find_program('exit_check_contract.sh'),
    depends: [shale_exe, shalec_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_multimonitor',
    contract_multimonitor_test,
    depends: [shale_exe, shalec_exe, headless_client_exe],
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
    depends: [shale_exe, shalec_exe, headless_client_exe],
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
    depends: [shale_exe, shalec_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'reference_config_contract',
    find_program('reference_config_contract.py'),
    depends: [shale_exe, shalec_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'monitor_mirror_contract',
    find_program('monitor_mirror_contract.py'),
    depends: [shale_exe, shalec_exe, headless_client_exe, session_lock_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'LOCK_CLIENT_BIN': session_lock_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'keyboard_move_contract',
    find_program('keyboard_move_contract.py'),
    depends: [shale_exe, shalec_exe, headless_client_exe, input_driver_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'INPUT_DRIVER_BIN': input_driver_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
  test(
    'contract_floating_close',
    contract_floating_close_test,
    depends: [shale_exe, shalec_exe, headless_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  slow_listen = shared_library('slow_listen', 'slow_listen.c')
  test(
    'ipc_second_instance',
    find_program('contract_ipc_second_instance.sh'),
    depends: [shale_exe, shalec_exe, slow_listen],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'SLOW_LISTEN_SO': slow_listen.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  layer_popup_parent_test = find_program('layer_popup_parent.sh')
  test(
    'layer_popup_parent',
    layer_popup_parent_test,
    depends: [shale_exe, shalec_exe, layer_shell_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'LAYER_SHELL_CLIENT_BIN': layer_shell_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  test('layer_shell_smoke', find_program('layer_shell_smoke.sh'),
    depends: [shale_exe, shalec_exe, layer_shell_client_exe, headless_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'LAYER_SHELL_CLIENT_BIN': layer_shell_client_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
    },
    timeout: 60, suite: 'contract')

  screencopy_smoke_test = find_program('screencopy_smoke.sh')
  test(
    'screencopy_smoke',
    screencopy_smoke_test,
    depends: [shale_exe, shalec_exe, screencopy_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'SCREENCOPY_CLIENT_BIN': screencopy_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  ext_image_copy_smoke_test = find_program('ext_image_copy_smoke.sh')
  test(
    'ext_image_copy_smoke',
    ext_image_copy_smoke_test,
    depends: [shale_exe, shalec_exe, headless_client_exe, ext_image_copy_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
      'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )

  test('ext_output_image_copy_smoke', ext_image_copy_smoke_test,
    suite: 'contract', timeout: 30,
    depends: [shale_exe, shalec_exe, headless_client_exe, ext_image_copy_client_exe],
    env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
          'HEADLESS_CLIENT_BIN': headless_client_exe.full_path(),
          'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe.full_path(),
          'SHALE_CAPTURE_OUTPUT': '1'})

  security_context_smoke_test = find_program('security_context_smoke.sh')
  test(
    'security_context_smoke',
    security_context_smoke_test,
    depends: [shale_exe, shalec_exe, security_context_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'SECURITY_CONTEXT_CLIENT_BIN': security_context_client_exe.full_path(),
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

  test('x11_tool_input_render', find_program('x11_tool_contract.py'),
    suite: 'contract', timeout: 30,
    depends: [shale_exe, shalec_exe, input_driver_exe, x11_client_exe],
    env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
          'INPUT_DRIVER_BIN': input_driver_exe.full_path(), 'X11_CLIENT_BIN': x11_client_exe.full_path()})
  contract_xwayland_test = find_program('contract_xwayland.sh')
  test(
    'contract_xwayland_startup',
    contract_xwayland_test,
    depends: [shale_exe, shalec_exe, x11_client_exe, ext_image_copy_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'X11_CLIENT_BIN': x11_client_exe.full_path(),
      'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe.full_path(),
      'SHALE_XWAYLAND_USE_STARTUP': '1',
    },
    timeout: 60, suite: 'contract',
  )
  test(
    'contract_xwayland',
    contract_xwayland_test,
    depends: [shale_exe, shalec_exe, x11_client_exe, ext_image_copy_client_exe],
    env: {
      'SHALE_BIN': shale_exe.full_path(),
      'SHALEC_BIN': shalec_exe.full_path(),
      'X11_CLIENT_BIN': x11_client_exe.full_path(),
      'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe.full_path(),
    },
    timeout: 60,
    suite: 'contract',
  )
endif

session_environment_probe = executable('session_environment_probe',
  files('session_environment_probe.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('session_packaging', find_program('session_packaging.py'), suite: 'contract', timeout: 30,
  env: ['MESON_BUILD_ROOT=' + meson.project_build_root(),
        'SESSION_ENVIRONMENT_PROBE_BIN=' + session_environment_probe.full_path()],
  depends: [shale_exe, shalec_exe, session_environment_probe])

blur_render_test = executable('test_blur_render', files('test_blur_render.c'),
  dependencies: shale_lib_dep)
test('blur_render', blur_render_test, suite: 'render')
test('blur_render_large', blur_render_test, args: ['1920', '1080'], suite: 'render')
effects_damage_test = executable('test_effects_damage', files('test_effects_damage.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep)
test('effects_damage', effects_damage_test, suite: 'unit')
idle_unit = executable('test_idle', files('test_idle.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('idle', idle_unit, suite: 'unit')

log_unit = executable('test_log', files('test_log.c'), dependencies: shale_lib_dep)
test('log', log_unit, suite: 'unit')

test('cli_contract', find_program('cli_contract.sh'), suite: 'contract', timeout: 30,
  env: ['SHALE_BIN=' + shale_exe.full_path(), 'SHALEC_BIN=' + shalec_exe.full_path()],
  depends: [shale_exe, shalec_exe])

test('inventory', find_program('inventory.sh'), suite: 'unit', timeout: 10)
test('comment_blocks_check', python3, args: [files('comment_blocks_check.py')], suite: 'unit', timeout: 10)
