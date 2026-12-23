# A shale session exports SHALE_SOCKET. A test must never reach that live compositor.
# Each test runs through isolate.sh, with its own X displays.
isolate = find_program('support/isolate.sh')
add_test_setup('default', env: {'SHALE_SOCKET': ''}, exe_wrapper: isolate, is_default: true)
test('isolate', python3, args: [files('support/isolate_check.py'), isolate], suite: 'unit', timeout: 10)

subdir('unit/core')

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

json_parse = files('json_parse.c', 'json_parse.h')
ipc_emit_unit = executable('test_ipc_emit',
  files('test_ipc_emit.c') + json_parse + [xdg_shell_protocol_h],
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
  files('test_json_parse.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('json_parse', json_parse_unit, suite: 'unit')

parser_fuzz_unit = executable('test_parser_fuzz',
  files('test_parser_fuzz.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser_fuzz', parser_fuzz_unit, suite: 'unit')

json_writer_unit = executable('test_json_writer',
  files('test_json_writer.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('json_writer', json_writer_unit, suite: 'unit')

test_tree_exe = executable(
  'test_tree',
  files('test_tree.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('tree', test_tree_exe, suite: 'unit')

test_group_transfer_exe = executable(
  'test_group_transfer',
  files('test_group_transfer.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('group_transfer', test_group_transfer_exe, suite: 'unit')

test_role_policy_exe = executable(
  'test_role_policy',
  files('test_role_policy.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('role_policy', test_role_policy_exe, suite: 'unit')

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
test('lua_config', test_lua_config_exe, suite: 'unit', timeout: 40,
  env: {'SHALE_CONFIG_DOC': meson.project_source_root() / 'docs/configuration-and-features.md'})

wayland_client = dependency('wayland-client', required: false)
xcb = dependency('xcb', required: false)

if wayland_client.found()
  wlr_protocol_dir = dependency('wlr-protocols').get_variable('pkgdatadir') / 'unstable'
  desktop_protocol_generated = []
  desktop_protocol_xmls = [
    ['wlr-gamma-control-unstable-v1', wlr_protocol_dir / 'wlr-gamma-control-unstable-v1.xml'],
    ['wlr-data-control-unstable-v1', wlr_protocol_dir / 'wlr-data-control-unstable-v1.xml'],
    ['viewporter', wl_protocol_dir / 'stable/viewporter/viewporter.xml'],
    ['fractional-scale-v1', wl_protocol_dir / 'staging/fractional-scale/fractional-scale-v1.xml'],
    ['single-pixel-buffer-v1', wl_protocol_dir / 'staging/single-pixel-buffer/single-pixel-buffer-v1.xml'],
    ['alpha-modifier-v1', wl_protocol_dir / 'staging/alpha-modifier/alpha-modifier-v1.xml'],
    ['presentation-time', wl_protocol_dir / 'stable/presentation-time/presentation-time.xml'],
    ['xdg-decoration-unstable-v1', wl_protocol_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml'],
    ['server-decoration', 'protocol/server-decoration.xml'],
    ['cursor-shape-v1', wl_protocol_dir / 'staging/cursor-shape/cursor-shape-v1.xml'],
    ['wlr-foreign-toplevel-management-unstable-v1', wlr_protocol_dir / 'wlr-foreign-toplevel-management-unstable-v1.xml'],
    # Copy: the packaged wlr-protocols (2022) has layer-shell v4; the client binds v5.
    # src/meson.build also reads this copy and the output-power-management one.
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
    ['wlr-export-dmabuf-unstable-v1', wlr_protocol_dir / 'wlr-export-dmabuf-unstable-v1.xml'],
    ['drm', 'protocol/drm.xml'],
    ['xdg-toplevel-icon-v1', wl_protocol_dir / 'staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml'],
    ['xdg-dialog-v1', wl_protocol_dir / 'staging/xdg-dialog/xdg-dialog-v1.xml'],
    ['keyboard-shortcuts-inhibit-unstable-v1', wl_protocol_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml'],
    ['virtual-keyboard-unstable-v1', 'protocol/virtual-keyboard-unstable-v1.xml'],
    ['wlr-virtual-pointer-unstable-v1', wlr_protocol_dir / 'wlr-virtual-pointer-unstable-v1.xml'],
    ['wlr-output-management-unstable-v1', wlr_protocol_dir / 'wlr-output-management-unstable-v1.xml'],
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
    if protocol[0] == 'fifo-v1'
      fifo_client = [desktop_protocol_generated[-2], desktop_protocol_generated[-1]]
    endif
    if protocol[0] == 'xdg-decoration-unstable-v1'
      decoration_client = [desktop_protocol_generated[-2], desktop_protocol_generated[-1]]
    endif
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
  constraint_client_h = custom_target('pointer-constraints-unstable-v1-client-protocol.h',
    input: wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
    output: 'pointer-constraints-unstable-v1-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  constraint_client_c = custom_target('pointer-constraints-unstable-v1-protocol-client.c',
    input: wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
    output: 'pointer-constraints-unstable-v1-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  tablet_client_h = custom_target('tablet-v2-client-protocol.h',
    input: wl_protocol_dir / 'stable/tablet/tablet-v2.xml',
    output: 'tablet-v2-client-protocol.h',
    command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  tablet_client_c = custom_target('tablet-v2-protocol-client.c',
    input: wl_protocol_dir / 'stable/tablet/tablet-v2.xml',
    output: 'tablet-v2-protocol-client.c',
    command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
  desktop_protocol_generated += [tablet_client_h, tablet_client_c]
  headless_client_exe = executable(
    'headless_client',
    files('headless_client.c', 'pointer_log.c') + decoration_client +
      [xdg_shell_client_h, xdg_shell_client_c, constraint_client_h, constraint_client_c],
    dependencies: [wayland_client],
  )
  layer_shell_client_exe = executable(
    'layer_shell_client',
    files('layer_shell_client.c', 'pointer_log.c') + [xdg_shell_client_h, xdg_shell_client_c],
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
  # Fork-a-client harness shared by the wire tests below.
  client_harness = files('client_harness.c', 'client_harness.h')
  constraint_unit = executable('test_pointer_constraints',
    files('test_pointer_constraints.c') + client_harness + [constraint_client_h, constraint_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client])
  test('pointer_constraints', constraint_unit, suite: 'unit', timeout: 15)

  gesture_unit = executable('test_pointer_gestures',
    files('test_pointer_gestures.c') + client_harness + [gesture_client_h, gesture_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client],
  )
  test('pointer_gestures', gesture_unit, suite: 'unit', timeout: 15)

  touch_unit = executable('test_touch',
    files('test_touch.c') + client_harness + [tablet_client_h, tablet_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client])
  test('touch', touch_unit, suite: 'unit', timeout: 15)

  relative_pointer_unit = executable('test_relative_pointer',
    files('test_relative_pointer.c') + client_harness + [relative_client_h, relative_client_c, xdg_shell_protocol_h],
    dependencies: [shale_lib_dep, wayland_client],
  )
  test('relative_pointer', relative_pointer_unit, suite: 'unit', timeout: 15)

  desktop_protocol_client_exe = executable(
    'desktop_protocol_client',
    files('desktop_protocol_client.c') + desktop_protocol_generated +
      [xdg_shell_client_h, xdg_shell_client_c, constraint_client_h, constraint_client_c],
    dependencies: [wayland_client, xkbcommon],
    link_args: ['-lm'],
  )
  input_driver_exe = executable('wayland_input_driver',
    files('wayland_input_driver.c') + desktop_protocol_generated + [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client, xkbcommon])
  if xcb.found()
    pattern_client_exe = executable('x11_pattern_client', files('x11_pattern_client.c'), dependencies: xcb)
    overlay_client_exe = executable('x11_overlay_client', files('x11_overlay_client.c'), dependencies: xcb)
  endif
  desktop_protocol_cases = ['shell-map', 'xdg-shell', 'clipboard', 'primary', 'idle', 'power', 'foreign', 'bell', 'registry', 'content-type', 'dmabuf', 'output-scale', 'virtual-pointer', 'virtual-keyboard', 'shortcuts', 'dialog', 'icon', 'legacy-drm', 'export-dmabuf', 'color-management', 'text-input', 'input-method', 'tearing', 'workspace', 'pacing', 'drag-drop', 'drag-invalid', 'toplevel-drag', 'transient-seat', 'activation', 'window-state', 'popup', 'menu-grab', 'under-fullscreen', 'fullscreen-output', 'initial-fullscreen', 'initial-maximized', 'initial-maximized-floating', 'layer-focus', 'foreign-controls', 'cursor-shape', 'subsurface', 'kde-decoration', 'viewport', 'fractional-scale', 'single-pixel', 'alpha', 'presentation', 'decoration', 'wlr-clipboard', 'gamma', 'foreign-parent', 'foreign-idle', 'dialog-default', 'urgency']
  desktop_protocol_cases += ['transient-animated', 'transient-cursor', 'layer-animated', 'layer-moved', 'workspace-focus', 'content-crop', 'underscan', 'pointer-constraint', 'parked-focus']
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

  wlr_screencopy_xml = wlr_protocol_dir / 'wlr-screencopy-unstable-v1.xml'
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
    # wayland-protocols path: staging/<name without -v1>/<name>.xml
    protocol_xml = wl_protocol_dir / 'staging' / protocol.substring(0, -3) / (protocol + '.xml')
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

  security_context_xml = wl_protocol_dir / 'staging/security-context/security-context-v1.xml'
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
  # A contract_* family shares one compositor, so it names every fragment it needs.
  slow_listen = shared_library('slow_listen', 'slow_listen.c')
  fail_backend_start = shared_library('fail_backend_start', 'fail_backend_start.c')
  fake_edid = shared_library('fake_edid', 'fake_edid.c', dependencies: [wlroots])
  contract_bins = {
    'HEADLESS_CLIENT_BIN': headless_client_exe,
    'INPUT_DRIVER_BIN': input_driver_exe,
    'DESKTOP_PROTOCOL_CLIENT_BIN': desktop_protocol_client_exe,
    'LAYER_SHELL_CLIENT_BIN': layer_shell_client_exe,
    'LOCK_CLIENT_BIN': session_lock_client_exe,
    'SCREENCOPY_CLIENT_BIN': screencopy_client_exe,
    'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe,
    'SECURITY_CONTEXT_CLIENT_BIN': security_context_client_exe,
    'SLOW_LISTEN_SO': slow_listen,
    'FAIL_BACKEND_START_SO': fail_backend_start,
    'FAKE_EDID_SO': fake_edid,
  }
  headless = ['HEADLESS_CLIENT_BIN']
  contract_families = {
    'contract_tree': ['overview', 'query', 'desktop', 'config', 'wm', 'rule', 'scratchpad', 'node', 'transient'],
    'contract_events': ['subscribe', 'reload', 'queue'],
    'contract_monitor': ['desktop', 'monitor', 'monitor_hotplug', 'hotplug_park', 'hotplug_collapse'],
    'contract_ipc': ['framing', 'client_kill', 'unknown', 'waybar'],
    'contract_groups': ['daily_bugs', 'group'],
    'contract_restart': ['wm_restart_hard'],
    'focus_close_history': ['focus_close_history'],
    'focus_background_close': ['focus_background_close'],
    'focus_monitor_switch': ['focus_monitor_switch'],
    'desktop_leaves': ['desktop_leaves'],
    'reload_keeps_collapse': ['reload_keeps_collapse'],
    'reload_desktops': ['reload_desktops'],
    'hotplug_names': ['hotplug_names'],
    'hotplug_merge': ['hotplug_merge'],
    'hotplug_restore': ['hotplug_restore'],
    'hotplug_chain': ['hotplug_chain'],
    'chained_undock': ['chained_undock'],
    'last_output': ['last_output'],
    'undock_lid_closed': ['undock_lid_closed'],
    'group_reclaim_parked': ['group_reclaim_parked'],
    'collapse_merge': ['collapse_merge'],
    'group_activate_focus': ['group_activate_focus'],
    'monitor_order': ['monitor_order'],
    'monitor_geometry': ['monitor_geometry'],
    'mapped_client': ['mapped_client'],
    'cursor_settings': ['cursor'],
  }
  contract_tests = []
  foreach name, fragments : contract_families
    contract_tests += {'name': name, 'prog': 'contract_test.sh', 'args': fragments, 'bins': headless + ['INPUT_DRIVER_BIN']}
  endforeach
  contract_tests += [
    {'name': 'session_lock_contract', 'prog': 'session_lock_contract.py',
     'bins': headless + ['LOCK_CLIENT_BIN', 'SCREENCOPY_CLIENT_BIN', 'EXT_IMAGE_COPY_CLIENT_BIN']},
    {'name': 'exit_check_contract', 'prog': 'exit_check_contract.sh', 'bins': []},
    {'name': 'contract_multimonitor', 'prog': 'contract_multimonitor.sh', 'bins': headless + ['FAKE_EDID_SO']},
    {'name': 'contract_three_monitor', 'prog': 'contract_three_monitor.sh', 'bins': headless},
    {'name': 'contract_restart_cleanup', 'prog': 'contract_restart_cleanup.sh', 'bins': []},
    {'name': 'contract_startup_config_error', 'prog': 'contract_startup_config_error.sh', 'bins': []},
    {'name': 'contract_check_config', 'prog': 'contract_check_config.sh', 'bins': []},
    {'name': 'reference_config_contract', 'prog': 'reference_config_contract.py', 'bins': []},
    {'name': 'border_corner_contract', 'prog': 'border_corner_contract.py', 'bins': headless},
    {'name': 'dock_walk_contract', 'prog': 'dock_walk_contract.py', 'timeout': 120, 'bins': headless},
    {'name': 'open_fade_contract', 'prog': 'open_fade_contract.py', 'bins': headless},
    {'name': 'overview_live_contract', 'prog': 'overview_live_contract.py', 'bins': headless},
    {'name': 'layer_scale_contract', 'prog': 'layer_scale_contract.py', 'bins': ['LAYER_SHELL_CLIENT_BIN']},
    {'name': 'monitor_mirror_contract', 'prog': 'monitor_mirror_contract.py', 'bins': headless + ['LOCK_CLIENT_BIN']},
    {'name': 'window_traits', 'prog': 'contract/window_traits.py', 'bins': headless + ['EXT_IMAGE_COPY_CLIENT_BIN']},
    {'name': 'tiled_place_contract', 'prog': 'tiled_place_contract.py', 'bins': headless + ['INPUT_DRIVER_BIN']},
    {'name': 'keyboard_move_contract', 'prog': 'keyboard_move_contract.py', 'bins': headless + ['INPUT_DRIVER_BIN']},
    {'name': 'overview_activation_contract', 'prog': 'overview_activation_contract.py',
     'bins': headless + ['INPUT_DRIVER_BIN']},
    {'name': 'pointer_focus_contract', 'prog': 'pointer_focus_contract.py',
     'bins': headless + ['INPUT_DRIVER_BIN', 'LAYER_SHELL_CLIENT_BIN', 'LOCK_CLIENT_BIN',
                         'DESKTOP_PROTOCOL_CLIENT_BIN']},
    {'name': 'pointer_hold_contract', 'prog': 'pointer_hold_contract.py',
     'bins': headless + ['INPUT_DRIVER_BIN', 'LAYER_SHELL_CLIENT_BIN', 'LOCK_CLIENT_BIN']},
    {'name': 'slow_client_contract', 'prog': 'slow_client_contract.py', 'bins': headless + ['INPUT_DRIVER_BIN', 'DESKTOP_PROTOCOL_CLIENT_BIN']},
    {'name': 'contract_floating_close', 'prog': 'contract_floating_close.sh', 'bins': headless},
    {'name': 'contract_repeat', 'prog': 'contract_test.sh', 'args': ['repeat'],
     'bins': headless + ['INPUT_DRIVER_BIN', 'LOCK_CLIENT_BIN']},
    {'name': 'contract_xwayland_toggle', 'prog': 'contract_xwayland_toggle.sh', 'bins': []},
    {'name': 'ipc_second_instance', 'prog': 'contract_ipc_second_instance.sh',
     'bins': ['SLOW_LISTEN_SO', 'FAIL_BACKEND_START_SO']},
    {'name': 'layer_shell_smoke', 'prog': 'layer_shell_smoke.sh', 'bins': ['LAYER_SHELL_CLIENT_BIN'] + headless},
    {'name': 'blur_cache_commits', 'prog': 'blur_cache_commits.sh', 'bins': ['LAYER_SHELL_CLIENT_BIN'] + headless},
    {'name': 'capture_smoke', 'prog': 'capture_smoke.sh',
     'bins': headless + ['SCREENCOPY_CLIENT_BIN', 'EXT_IMAGE_COPY_CLIENT_BIN']},
    {'name': 'capture_hidden', 'prog': 'capture_hidden.sh',
     'bins': headless + ['EXT_IMAGE_COPY_CLIENT_BIN', 'DESKTOP_PROTOCOL_CLIENT_BIN']},
    {'name': 'security_context_smoke', 'prog': 'security_context_smoke.sh', 'bins': ['SECURITY_CONTEXT_CLIENT_BIN']},
  ]
  foreach part : ['changes', 'under_the_pointer', 'clicks']
    contract_tests += {'name': 'pointer_geometry_' + part, 'prog': 'pointer_geometry_contract.py', 'args': [part],
                       'bins': headless + ['INPUT_DRIVER_BIN']}
  endforeach
  if xcb.found()
    x11_client_exe = executable('x11_client', files('x11_client.c'), dependencies: [xcb])
    contract_bins += {'PATTERN_CLIENT_BIN': pattern_client_exe, 'OVERLAY_CLIENT_BIN': overlay_client_exe,
                      'X11_CLIENT_BIN': x11_client_exe,
                      'QUEUE_X11_EVENTS_SO': shared_library('queue_x11_events', 'queue_x11_events.c', dependencies: xcb)}
    overlay = ['INPUT_DRIVER_BIN', 'OVERLAY_CLIENT_BIN']
    xwayland = ['X11_CLIENT_BIN', 'EXT_IMAGE_COPY_CLIENT_BIN', 'DESKTOP_PROTOCOL_CLIENT_BIN']
    contract_tests += [
      {'name': 'screenshot_workflow', 'prog': 'screenshot_workflow.py', 'timeout': 30,
       'bins': ['INPUT_DRIVER_BIN', 'PATTERN_CLIENT_BIN']},
      {'name': 'desktop_session_cleanup', 'prog': 'desktop_session_cleanup.py', 'timeout': 30, 'bins': []},
      {'name': 'x11_overlay_input_render', 'prog': 'x11_overlay_contract.py', 'timeout': 30,
       'bins': overlay},
      {'name': 'x11_popup_lifecycle', 'prog': 'x11_overlay_contract.py', 'timeout': 30, 'bins': overlay,
       'env': {'SHALE_OVERLAY_MENU': '1'}},
      {'name': 'x11_tool_input_render', 'prog': 'x11_tool_contract.py', 'timeout': 30,
       'bins': ['INPUT_DRIVER_BIN', 'X11_CLIENT_BIN']},
      {'name': 'stream_contract', 'prog': 'stream_contract.py', 'bins': ['X11_CLIENT_BIN', 'HEADLESS_CLIENT_BIN']},
      {'name': 'contract_xwayland_startup', 'prog': 'contract_xwayland.sh', 'bins': xwayland,
       'env': {'SHALE_XWAYLAND_USE_STARTUP': '1'}},
      {'name': 'contract_xwayland', 'prog': 'contract_xwayland.sh', 'bins': xwayland},
      {'name': 'contract_xwayland_wake', 'prog': 'contract_xwayland_wake.sh',
       'bins': ['X11_CLIENT_BIN', 'QUEUE_X11_EVENTS_SO']},
    ]
    foreach part : ['swaps', 'cases', 'walk']
      contract_tests += {'name': 'x11_stack_' + part, 'prog': 'x11_stack_contract.py', 'args': [part],
                         'bins': ['INPUT_DRIVER_BIN', 'X11_CLIENT_BIN', 'HEADLESS_CLIENT_BIN', 'LAYER_SHELL_CLIENT_BIN']}
    endforeach
  endif
  # The clients that the new tests share (shale-b8fe.4).
  wayland_test_client = executable('wayland_test_client',
    files('clients/wayland_client.c', 'clients/client_loop.c') + ext_capture_client_generated + fifo_client +
      [xdg_shell_client_h, xdg_shell_client_c, session_lock_client_h, session_lock_client_c],
    dependencies: wayland_client)
  if xcb.found()
    x11_test_client = executable('x11_test_client', files('clients/x11_client.c', 'clients/client_loop.c'),
      dependencies: xcb)
    contract_bins += {'WAYLAND_CLIENT_BIN': wayland_test_client, 'X11_TEST_CLIENT_BIN': x11_test_client}
    contract_tests += {'name': 'stream_changes', 'prog': 'contract/stream.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'other_screens', 'prog': 'contract/other_screens.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'preview', 'prog': 'contract/preview.py',
                       'bins': ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN']}
    contract_tests += {'name': 'stream_layout', 'prog': 'contract/stream_layout.py', 'bins': ['FAKE_EDID_SO']}
    if not bundled # a shim that calls wlroots cannot be linked there
      contract_bins += {'FAIL_COMMIT_SO': shared_library('fail_commit', 'fail_commit.c', dependencies: [wlroots, wayland_server])}
      contract_tests += {'name': 'failed_commit', 'prog': 'contract/failed_commit.py',
                         'bins': ['WAYLAND_CLIENT_BIN', 'FAIL_COMMIT_SO']}
    endif
    contract_tests += {'name': 'stream_commands', 'prog': 'contract/stream_commands.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'stream_example', 'prog': 'contract/stream_example.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'stream_session', 'prog': 'contract/stream_session.py', 'bins': ['WAYLAND_CLIENT_BIN', 'INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'lua_hooks', 'prog': 'contract/lua_hooks.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'layer_effects', 'prog': 'contract/layer_effects.py', 'bins': ['LAYER_SHELL_CLIENT_BIN']}
    contract_tests += {'name': 'dark_screens', 'prog': 'contract/dark_screens.py',
                       'bins': ['WAYLAND_CLIENT_BIN', 'DESKTOP_PROTOCOL_CLIENT_BIN', 'SCREENCOPY_CLIENT_BIN']}
    contract_tests += {'name': 'lua_calls', 'prog': 'contract/lua_calls.py', 'bins': ['INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'calm_reload', 'prog': 'contract/calm_reload.py', 'bins': ['INPUT_DRIVER_BIN']}
    foreach seed : range(1, 9)
      contract_tests += {'name': 'stream_clients_@0@'.format(seed), 'prog': 'contract/stream_clients.py',
                         'args': [seed.to_string()], 'bins': ['WAYLAND_CLIENT_BIN'],
                         'suite': seed == 1 ? 'contract' : 'stress', 'timeout': 300}
    endforeach
    # One test per seed, so they run at once. These six caught every bug that was planted to try the
    # walk. The others are in shale:stress, which make check-full runs on the sanitizer build.
    contract_seeds = [9, 15, 21, 22, 26, 28]
    foreach seed : range(1, 47)
      contract_tests += {'name': 'random_session_@0@'.format(seed), 'prog': 'contract/random_session.py',
                         'args': [seed.to_string()], 'bins': ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN', 'FAKE_EDID_SO', 'INPUT_DRIVER_BIN'],
                         'suite': contract_seeds.contains(seed) ? 'contract' : 'stress', 'timeout': 300}
    endforeach
  endif
  foreach t : contract_tests
    # BUNDLED: wlroots is in the binary, so an LD_PRELOAD shim cannot replace its functions.
    env = {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
           'BUNDLED': bundled ? '1' : ''}
    deps = [shale_exe, shalec_exe]
    foreach key : t['bins']
      env += {key: contract_bins[key].full_path()}
      deps += contract_bins[key]
    endforeach
    env += t.get('env', {})
    prog = find_program(t['prog'])
    args = t.get('args', [])
    timeout = t.get('timeout', 60)
    test(t['name'], prog, args: args, depends: deps, env: env, timeout: timeout,
      suite: t.get('suite', 'contract'))
  endforeach
  # Not in shale:contract: make check-full runs it on the sanitizer build (shale-84p).
  test('hotplug_stress', find_program('hotplug_stress.py'), suite: 'stress', timeout: 600,
    depends: [shale_exe, shalec_exe, headless_client_exe],
    env: {'SHALE_BIN': shale_exe.full_path(), 'SHALEC_BIN': shalec_exe.full_path(),
          'HEADLESS_CLIENT_BIN': headless_client_exe.full_path()})
endif

session_environment_probe = executable('session_environment_probe',
  files('session_environment_probe.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('session_packaging', find_program('session_packaging.py'), suite: 'contract', timeout: 60,
  env: ['MESON_BUILD_ROOT=' + meson.project_build_root(),
        'SESSION_ENVIRONMENT_PROBE_BIN=' + session_environment_probe.full_path(),
        'BUNDLED=' + (bundled ? '1' : '')],
  depends: [shale_exe, shalec_exe, session_environment_probe])
test('shale_doctor', python3, args: [files('shale_doctor.py', '../contrib/shale-doctor')], suite: 'unit', timeout: 30)
test('session_log_default', find_program('session_log_default.sh'), suite: 'unit', timeout: 30,
  env: ['SHALE_SESSION_LAUNCHER=' + meson.project_source_root() / 'contrib/shale-session'])

test('run_session_nested', find_program('run_session_nested.sh'), suite: 'contract', timeout: 30,
  env: ['MESON_BUILD_ROOT=' + meson.project_build_root(), 'SHALEC_BIN=' + shalec_exe.full_path()],
  depends: [shale_exe, shalec_exe])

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

fail_read = shared_library('fail_read', 'fail_read.c')
test('cli_contract', find_program('cli_contract.sh'), suite: 'contract', timeout: 30,
  env: ['SHALE_BIN=' + shale_exe.full_path(), 'SHALEC_BIN=' + shalec_exe.full_path(),
        'FAIL_READ_SO=' + fail_read.full_path()],
  depends: [shale_exe, shalec_exe, fail_read])

test('inventory', find_program('inventory.sh'), suite: 'unit', timeout: 10)
test('doc_gates_check', find_program('doc_gates_check.sh'), suite: 'unit', timeout: 60)
test('meson_path_check', find_program('meson_path_check.sh'), suite: 'unit', timeout: 10)
test('make_secrets', find_program('make_secrets.sh'), suite: 'unit', timeout: 10)
test('promote', find_program('promote.sh'), args: [meson.project_build_root()], suite: 'unit', timeout: 60,
  depends: [shale_exe, shalec_exe])
test('comment_blocks_check', python3, args: [files('comment_blocks_check.py')], suite: 'unit', timeout: 10)
if bundled
  # After the build of all tests: it reads each test binary of this folder.
  test('bundled_symbols', find_program('bundled_symbols.sh'), suite: 'unit', timeout: 60,
    args: [scenefx_archive, wlroots_archive, meson.project_build_root()], depends: shale_exe)
endif
