# SPDX-License-Identifier: BSD-2-Clause
# A shale session exports SHALE_STREAM. A test must never reach that live compositor.
# Each test runs through isolate.sh, with its own X displays.
isolate = find_program('support/isolate.sh')
# LP_NUM_THREADS=0: llvmpipe draws in the thread of shale. A thread of its own can signal a fence that is already freed (Mesa 26.3.2),
# and by default each shale starts one for each core. The tests share their compiled shaders: Mesa finds them by the shader, its own
# build and the processor.
add_test_setup('default', exe_wrapper: isolate, is_default: true, env: {
  'SHALE_STREAM': '', 'LP_NUM_THREADS': '0', 'MESA_SHADER_CACHE_DIR': meson.project_build_root() / 'shader-cache'})
test('isolate', python3, args: [files('support/isolate_check.py'), isolate], suite: 'unit', timeout: 10)

subdir('unit/core')

xwayland_lifecycle_unit = executable('test_xwayland_lifecycle',
  files('unit/test_xwayland_lifecycle.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('xwayland_lifecycle', xwayland_lifecycle_unit, suite: 'unit')

input_unit = executable('test_input_config', files('unit/test_input_config.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('input_config', input_unit, suite: 'unit')

syncobj_unit = executable('test_syncobj', files('unit/test_syncobj.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('syncobj', syncobj_unit, suite: 'unit')

drm_lease_unit = executable('test_drm_lease', files('unit/test_drm_lease.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('drm_lease', drm_lease_unit, suite: 'unit')

output_modes_unit = executable('test_output_modes',
  files('unit/test_output_modes.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('output_modes', output_modes_unit, suite: 'unit')

test_parser_exe = executable(
  'test_parser',
  files('unit/test_parser.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser', test_parser_exe, suite: 'unit')

json_parse = files('support/json_parse.c', 'support/json_parse.h')
test_selector_exe = executable(
  'test_selector',
  files('unit/test_selector.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('selector', test_selector_exe, suite: 'unit')

json_parse_unit = executable('test_json_parse',
  files('unit/test_json_parse.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('json_parse', json_parse_unit, suite: 'unit')

parser_fuzz_unit = executable('test_parser_fuzz',
  files('unit/test_parser_fuzz.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('parser_fuzz', parser_fuzz_unit, suite: 'unit')

json_writer_unit = executable('test_json_writer',
  files('unit/test_json_writer.c') + json_parse + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('json_writer', json_writer_unit, suite: 'unit')

test_tree_exe = executable(
  'test_tree',
  files('unit/test_tree.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('tree', test_tree_exe, suite: 'unit')

test_events_exe = executable(
  'test_events',
  files('unit/test_events.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('events', test_events_exe, suite: 'unit')

test_animation_exe = executable(
  'test_animation',
  files('unit/test_animation.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('animation', test_animation_exe, suite: 'unit')

test_overview_layout_exe = executable(
  'test_overview_layout',
  files('unit/test_overview_layout.c'),
  dependencies: shale_lib_dep,
)
test('overview_layout', test_overview_layout_exe, suite: 'unit')

test_bindings_exe = executable(
  'test_bindings',
  files('unit/test_bindings.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('bindings', test_bindings_exe, suite: 'unit')

test_child_exe = executable(
  'test_child',
  files('unit/test_child.c'),
  link_with: shale_base,
  include_directories: include_directories('../src'),
)
test('child', test_child_exe, suite: 'unit')

test_lua_config_exe = executable(
  'test_lua_config',
  files('unit/test_lua_config.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep,
)
test('lua_config', test_lua_config_exe, suite: 'unit')

wayland_client = dependency('wayland-client', required: false)
xcb = dependency('xcb', required: false)

# Debian has no package of it, and an install does not need the tests.
wlr_protocols = dependency('wlr-protocols', required: false)
if not wlr_protocols.found()
  warning('without wlr-protocols the contract tests are left out (docs/building.md)')
endif

if wayland_client.found() and wlr_protocols.found()
  wlr_protocol_dir = wlr_protocols.get_variable('pkgdatadir') / 'unstable'
  # wire.py reads the XML itself.
  wire_xml = [
    dependency('wayland-scanner', native: true).get_variable('pkgdatadir') / 'wayland.xml',
    wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
    wlr_protocol_dir / 'wlr-gamma-control-unstable-v1.xml',
    wlr_protocol_dir / 'wlr-data-control-unstable-v1.xml',
    wl_protocol_dir / 'staging/linux-drm-syncobj/linux-drm-syncobj-v1.xml',
    wl_protocol_dir / 'stable/tablet/tablet-v2.xml',
    wl_protocol_dir / 'stable/viewporter/viewporter.xml',
    wl_protocol_dir / 'staging/fractional-scale/fractional-scale-v1.xml',
    wl_protocol_dir / 'staging/single-pixel-buffer/single-pixel-buffer-v1.xml',
    wl_protocol_dir / 'staging/alpha-modifier/alpha-modifier-v1.xml',
    wl_protocol_dir / 'stable/presentation-time/presentation-time.xml',
    meson.project_source_root() / 'protocol/server-decoration.xml',
    wl_protocol_dir / 'staging/cursor-shape/cursor-shape-v1.xml',
    wlr_protocol_dir / 'wlr-foreign-toplevel-management-unstable-v1.xml',
    wl_protocol_dir / 'staging/ext-transient-seat/ext-transient-seat-v1.xml',
    wl_protocol_dir / 'staging/ext-session-lock/ext-session-lock-v1.xml',
    wl_protocol_dir / 'staging/commit-timing/commit-timing-v1.xml',
    wl_protocol_dir / 'staging/ext-workspace/ext-workspace-v1.xml',
    wl_protocol_dir / 'staging/tearing-control/tearing-control-v1.xml',
    meson.project_source_root() / 'protocol/input-method-unstable-v2.xml',
    wl_protocol_dir / 'unstable/text-input/text-input-unstable-v3.xml',
    wl_protocol_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
    wl_protocol_dir / 'staging/color-management/color-management-v1.xml',
    wl_protocol_dir / 'staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml',
    wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
    wlr_protocol_dir / 'wlr-output-management-unstable-v1.xml',
    wl_protocol_dir / 'staging/ext-data-control/ext-data-control-v1.xml',
    wl_protocol_dir / 'unstable/primary-selection/primary-selection-unstable-v1.xml',
    meson.project_source_root() / 'protocol/wlr-output-power-management-unstable-v1.xml',
    wl_protocol_dir / 'unstable/xdg-foreign/xdg-foreign-unstable-v2.xml',
    wl_protocol_dir / 'staging/xdg-system-bell/xdg-system-bell-v1.xml',
    wl_protocol_dir / 'staging/ext-idle-notify/ext-idle-notify-v1.xml',
    wl_protocol_dir / 'staging/security-context/security-context-v1.xml',
  ]
  desktop_protocol_generated = []
  foreach name, xml : {  # the clients in C use these too
    'xdg-decoration-unstable-v1': wl_protocol_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
    # Copy: the packaged wlr-protocols (2022) has layer-shell v4; the client binds v5.
    # src/meson.build also reads this copy and the output-power-management one.
    'wlr-layer-shell-unstable-v1': meson.project_source_root() / 'protocol/wlr-layer-shell-unstable-v1.xml',
    'idle-inhibit-unstable-v1': wl_protocol_dir / 'unstable/idle-inhibit/idle-inhibit-unstable-v1.xml',
    'keyboard-shortcuts-inhibit-unstable-v1': wl_protocol_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml',
    'xdg-activation-v1': wl_protocol_dir / 'staging/xdg-activation/xdg-activation-v1.xml',
    'viewporter': wl_protocol_dir / 'stable/viewporter/viewporter.xml',
    'content-type-v1': wl_protocol_dir / 'staging/content-type/content-type-v1.xml',
    'xdg-dialog-v1': wl_protocol_dir / 'staging/xdg-dialog/xdg-dialog-v1.xml',
    'xdg-toplevel-drag-v1': wl_protocol_dir / 'staging/xdg-toplevel-drag/xdg-toplevel-drag-v1.xml',
    'linux-dmabuf-v1': wl_protocol_dir / 'stable/linux-dmabuf/linux-dmabuf-v1.xml',
    'fifo-v1': wl_protocol_dir / 'staging/fifo/fifo-v1.xml',
    'virtual-keyboard-unstable-v1': meson.project_source_root() / 'protocol/virtual-keyboard-unstable-v1.xml',
    'wlr-virtual-pointer-unstable-v1': wlr_protocol_dir / 'wlr-virtual-pointer-unstable-v1.xml',
  }
    wire_xml += xml
    desktop_protocol_generated += custom_target(
      name + '-client-protocol.h',
      input: xml, output: name + '-client-protocol.h',
      command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'],
    )
    desktop_protocol_generated += custom_target(
      name + '-protocol-client.c',
      input: xml, output: name + '-protocol-client.c',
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
  input_driver_exe = executable('wayland_input_driver',
    files('clients/wayland_input_driver.c') + desktop_protocol_generated + [xdg_shell_client_h, xdg_shell_client_c],
    dependencies: [wayland_client, xkbcommon])
  wlr_screencopy_xml = wlr_protocol_dir / 'wlr-screencopy-unstable-v1.xml'
  wire_xml += [wlr_screencopy_xml, wl_protocol_dir / 'staging/ext-image-capture-source/ext-image-capture-source-v1.xml',
               wl_protocol_dir / 'staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml']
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
    files('clients/screencopy_client.c') + [screencopy_client_h, screencopy_client_c] + desktop_protocol_generated +
      [xdg_shell_client_h, xdg_shell_client_c],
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
    files('clients/ext_image_copy_client.c') + ext_capture_client_generated,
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
  slow_listen = shared_library('slow_listen', 'support/slow_listen.c')
  fail_backend_start = shared_library('fail_backend_start', 'support/fail_backend_start.c')
  fake_edid = shared_library('fake_edid', 'support/fake_edid.c', dependencies: [wlroots])
  contract_bins = {
    'INPUT_DRIVER_BIN': input_driver_exe,
    'SCREENCOPY_CLIENT_BIN': screencopy_client_exe,
    'EXT_IMAGE_COPY_CLIENT_BIN': ext_image_copy_client_exe,
    'SLOW_LISTEN_SO': slow_listen,
    'FAIL_BACKEND_START_SO': fail_backend_start,
    'FAKE_EDID_SO': fake_edid,
    'HALF_POSITION_SO': shared_library('half_position', 'support/half_position.c', dependencies: [dependency('glesv2')]),
  }
  contract_tests = []
  if xcb.found()
    x11_client_exe = executable('x11_client', files('clients/x11_stack_client.c'), dependencies: [xcb])
    contract_bins += {'X11_CLIENT_BIN': x11_client_exe,
                      'QUEUE_X11_EVENTS_SO': shared_library('queue_x11_events', 'support/queue_x11_events.c', dependencies: xcb)}
  endif
  # The clients that the tests share.
  wayland_test_client = executable('wayland_test_client',
    files('clients/wayland_client.c', 'clients/wayland_gpu.c', 'clients/wayland_input.c', 'clients/client_loop.c') +
      ext_capture_client_generated + desktop_protocol_generated +
      [xdg_shell_client_h, xdg_shell_client_c, session_lock_client_h, session_lock_client_c,
       constraint_client_h, constraint_client_c, relative_client_h, relative_client_c, gesture_client_h, gesture_client_c],
    dependencies: [wayland_client, xkbcommon, dependency('wayland-egl'), dependency('egl'), dependency('glesv2')])
  shared_library('gpu_time', 'support/gpu_time.c', dependencies: [dependency('egl'), dependency('glesv2')]) # make bench ARGS=--effects
  if xcb.found()
    x11_test_client = executable('x11_test_client', files('clients/x11_client.c', 'clients/client_loop.c'),
      dependencies: [xcb, dependency('xcb-xinput')])
    contract_bins += {'WAYLAND_CLIENT_BIN': wayland_test_client, 'X11_TEST_CLIENT_BIN': x11_test_client}
    contract_tests += {'name': 'stream_changes', 'prog': 'contract/stream_changes.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'other_monitors', 'prog': 'contract/other_monitors.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'preview', 'prog': 'contract/preview.py',
                       'bins': ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN']}
    contract_tests += {'name': 'opaque_alpha', 'prog': 'contract/opaque_alpha.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'small_damage', 'parts': 4, 'prog': 'contract/small_damage.py', 'bins': ['WAYLAND_CLIENT_BIN'],
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'stream_layout', 'prog': 'contract/stream_layout.py', 'bins': ['FAKE_EDID_SO']}
    if not bundled # a shim that calls wlroots cannot be linked there
      contract_bins += {'FAIL_COMMIT_SO': shared_library('fail_commit', 'support/fail_commit.c', dependencies: [wlroots, wayland_server]),
                        'FAKE_SYNC_SO': shared_library('fake_sync', 'support/fake_sync.c', dependencies: [wlroots, wayland_server]),
                        'FAKE_VRR_SO': shared_library('fake_vrr', 'support/fake_vrr.c', dependencies: [wlroots, wayland_server]),
                        'FAKE_HDR_SO': shared_library('fake_hdr', 'support/fake_hdr.c', dependencies: [wlroots, wayland_server, libdrm.partial_dependency(compile_args: true, includes: true)]),
                        'KERNEL_MODES_SO': shared_library('kernel_modes', 'support/kernel_modes.c', dependencies: [wlroots, wayland_server]),
                        'LINEAR_CURSOR_SO': shared_library('linear_cursor', 'support/linear_cursor.c', dependencies: [wlroots, wayland_server, libdrm, egl.partial_dependency(compile_args: true, includes: true)]),
                        'GPU_RESET_SO': shared_library('gpu_reset', 'support/gpu_reset.c', dependencies: [wlroots, wayland_server, dependency('egl'), dependency('glesv2')]),
                        'MONITOR_MEMORY_SO': shared_library('monitor_memory', 'support/monitor_memory.c', dependencies: [wlroots, wayland_server]),
                        'FAKE_INPUT_SO': shared_library('fake_input', 'support/fake_input.c', 'support/fake_libinput.c', dependencies: [wlroots, wayland_server, libudev.partial_dependency(compile_args: true, includes: true), libinput.partial_dependency(compile_args: true, includes: true)])}
      contract_tests += {'name': 'failed_commit', 'prog': 'contract/failed_commit.py',
                         'bins': ['WAYLAND_CLIENT_BIN', 'FAIL_COMMIT_SO']}
      contract_tests += {'name': 'cursor_plane', 'prog': 'contract/cursor_plane.py', 'bins': ['WAYLAND_CLIENT_BIN', 'LINEAR_CURSOR_SO', 'GPU_RESET_SO']}
      foreach part : ['windows', 'states', 'in_between', 'dark', 'plug', 'no_buffer', 'menus', 'hidden', 'lock']
        contract_tests += {'name': 'gpu_reset_' + part, 'prog': 'contract/gpu_reset.py', 'args': [part],
                           'bins': ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN', 'FAKE_EDID_SO', 'FAKE_INPUT_SO', 'FAIL_COMMIT_SO', 'MONITOR_MEMORY_SO', 'GPU_RESET_SO'],
                           'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
      endforeach
      contract_tests += {'name': 'larger_mode', 'prog': 'contract/larger_mode.py', 'bins': ['WAYLAND_CLIENT_BIN', 'KERNEL_MODES_SO'],
                         'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
      contract_tests += {'name': 'vrr', 'prog': 'contract/vrr.py', 'bins': ['WAYLAND_CLIENT_BIN', 'FAKE_VRR_SO'],
                         'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endif
    contract_tests += {'name': 'stream_commands', 'prog': 'contract/stream_commands.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'stream_example', 'prog': 'contract/stream_example.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'stream_session', 'prog': 'contract/stream_session.py', 'bins': ['WAYLAND_CLIENT_BIN', 'INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'stream_overview', 'prog': 'contract/stream_overview.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'timeout', 'prog': 'contract/timeout.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'lua_hooks', 'prog': 'contract/lua_hooks.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'lua_plugins', 'prog': 'contract/lua_plugins.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'site_snippets', 'prog': 'contract/site_snippets.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    foreach part : ['places', 'tabs', 'starts', 'files', 'ends', 'early']
      contract_tests += {'name': 'restore_plugin_' + part, 'prog': 'contract/restore_plugin.py', 'args': [part],
                         'bins': ['WAYLAND_CLIENT_BIN']}
    endforeach
    contract_tests += {'name': 'dark_monitors', 'prog': 'contract/dark_monitors.py',
                       'bins': ['WAYLAND_CLIENT_BIN', 'INPUT_DRIVER_BIN'], 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'lua_calls', 'prog': 'contract/lua_calls.py', 'bins': ['INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'first_config', 'prog': 'contract/first_config.py', 'bins': ['WAYLAND_CLIENT_BIN', 'INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'calm_reload', 'prog': 'contract/calm_reload.py', 'bins': ['INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'last_focused', 'prog': 'contract/last_focused.py', 'bins': []}
    foreach seed : range(1, 9)
      contract_tests += {'name': 'stream_clients_@0@'.format(seed), 'prog': 'contract/stream_clients.py',
                         'args': [seed.to_string()], 'bins': ['WAYLAND_CLIENT_BIN'],
                         'suite': seed == 1 ? 'contract' : 'stress', 'timeout': 300}
    endforeach
    devices = ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN'] + (bundled ? [] : ['FAKE_EDID_SO', 'FAKE_INPUT_SO', 'FAIL_COMMIT_SO'])
    if not bundled
      foreach part : ['keyboard', 'monitor', 'shape', 'part', 'use', 'laptop', 'boards', 'nowhere']
        contract_tests += {'name': 'devices_' + part, 'prog': 'contract/devices.py', 'args': [part], 'bins': devices}
      endforeach
    endif
    contract_tests += {'name': 'private_matrix', 'parts': 6, 'prog': 'contract/private.py', 'args': ['matrix'],
                       'bins': devices + ['SCREENCOPY_CLIENT_BIN'] + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    foreach part : ['rules hide', 'rules black', 'copies hide', 'copies black', 'appears hide',
                    'appears black', 'moves hide', 'moves black', 'changes hide', 'changes black', 'border hide', 'border black',
                    'ends hide', 'ends black', 'covered hide', 'covered black', 'recorded hide', 'recorded black']
      contract_tests += {'name': 'private_' + part.underscorify(), 'prog': 'contract/private.py', 'args': part.split(),
                         'bins': devices + ['SCREENCOPY_CLIENT_BIN'] + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    if not bundled
      foreach part : ['colors', 'picture', 'changes', 'window', 'inside', 'night', 'fresh']
        contract_tests += {'name': 'hdr_' + part, 'prog': 'contract/hdr.py', 'args': [part],
                           'bins': devices + ['SCREENCOPY_CLIENT_BIN', 'MONITOR_MEMORY_SO', 'FAKE_HDR_SO', 'GPU_RESET_SO'],
                           'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
      endforeach
      contract_tests += {'name': 'private_edge', 'prog': 'contract/private.py', 'args': ['edge'],
                         'bins': devices + ['SCREENCOPY_CLIENT_BIN', 'MONITOR_MEMORY_SO']}
    endif
    if not bundled
      foreach scales : ['0.75', '1', '1.1', '1.25', '1.333', '1.5', '1.75', '2']
        contract_tests += {'name': 'old_pixels_' + scales.underscorify(), 'parts': 4, 'prog': 'contract/old_pixels.py', 'args': [scales],
                           'timeout': 180, 'bins': devices + ['MONITOR_MEMORY_SO']}
      endforeach
    endif
    foreach part : ['swaps', 'cases', 'walk']
      contract_tests += {'name': 'x11_stack_' + part, 'prog': 'contract/x11_stack.py', 'args': [part], 'bins': devices}
    endforeach
    foreach part : ['ends', 'full', 'idle', 'late', 'asleep']
      contract_tests += {'name': 'x11_hang_' + part, 'prog': 'contract/x11_hang.py', 'args': [part], 'bins': devices}
    endforeach
    foreach file, parts : {'border_corner.py': 2, 'open_fade.py': 1, 'overview_cards.py': 1, 'x11_tool.py': 1}
      contract_tests += {'name': file.replace('.py', ''), 'parts': parts, 'prog': 'contract' / file, 'bins': devices + ['SCREENCOPY_CLIENT_BIN']}
    endforeach
    foreach part : bundled ? ['places'] : ['places', 'moves']
      contract_tests += {'name': 'zoom_' + part, 'prog': 'contract/zoom.py', 'args': [part], 'bins': devices + ['SCREENCOPY_CLIENT_BIN']}
    endforeach
    foreach part : bundled ? ['settings'] : ['corners', 'straight', 'pointers', 'edges', 'settings']
      contract_tests += {'name': 'tilt_' + part, 'prog': 'contract/tilt.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    contract_tests += {'name': 'swallow_plugin', 'parts': 4, 'prog': 'contract/swallow_plugin.py', 'bins': devices}
    foreach part : ['commands', 'pointer', 'errors', 'reload']
      contract_tests += {'name': 'lua_layouts_' + part, 'prog': 'contract/lua_layouts.py', 'args': [part], 'bins': devices}
    endforeach
    foreach part : ['commands', 'pointer', 'x11', 'side_by_side', 'overview', 'leaves', 'edge left', 'edge right'] + (bundled ? [] : ['private', 'swipe', 'menus'])
      contract_tests += {'name': 'scroll_layout_' + part.underscorify(), 'prog': 'contract/scroll_layout.py', 'args': part.split(),
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    foreach part : ['commands', 'pointer', 'overview', 'told', 'edge'] + (bundled ? [] : ['swipe', 'change', 'stream', 'scale', 'private'])
      contract_tests += {'name': 'scroll_span_' + part, 'prog': 'contract/scroll_span.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO']), 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endforeach
    foreach part : ['commands', 'pointer', 'overview', 'told', 'edge'] + (bundled ? [] : ['swipe', 'change', 'stream', 'private'])
      contract_tests += {'name': 'canvas_span_' + part, 'prog': 'contract/canvas_span.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO']), 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endforeach
    foreach part : ['commands', 'pointer', 'overview', 'x11', 'edges', 'leaves'] + (bundled ? [] : ['swipe'])
      contract_tests += {'name': 'canvas_' + part, 'prog': 'contract/canvas.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    foreach part : ['commands', 'hands', 'overview'] + (bundled ? [] : ['swipe'])
      contract_tests += {'name': 'maximize_' + part, 'prog': 'contract/maximize.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    foreach part : ['commands', 'places', 'row', 'hands', 'shell']
      contract_tests += {'name': 'tabs_' + part, 'prog': 'contract/tabs.py', 'args': [part],
                         'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    contract_tests += {'name': 'corner_position', 'prog': 'contract/corner_position.py', 'bins': ['WAYLAND_CLIENT_BIN', 'HALF_POSITION_SO']}
    contract_tests += {'name': 'window_traits', 'prog': 'contract/window_traits.py', 'bins': devices}
    if not bundled
      foreach part, parts : {'together': 8, 'limit': 4, 'drag': 1, 'ends': 4, 'fills': 4, 'again': 2}
        contract_tests += {'name': 'resize_frames_' + part, 'parts': parts, 'prog': 'contract/resize_frames.py', 'args': [part],
                           'bins': devices + ['MONITOR_MEMORY_SO']}
      endforeach
    endif
    contract_tests += {'name': 'slow_client', 'prog': 'contract/slow_client.py', 'bins': devices + ['INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'layer_effects', 'prog': 'contract/layer_effects.py', 'bins': devices, 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'dock_walk', 'prog': 'contract/dock_walk.py', 'bins': ['WAYLAND_CLIENT_BIN']}
    contract_tests += {'name': 'tiled_place', 'prog': 'contract/tiled_place.py', 'bins': ['WAYLAND_CLIENT_BIN', 'INPUT_DRIVER_BIN']}
    contract_tests += {'name': 'tile_edge', 'prog': 'contract/tile_edge.py', 'bins': devices}
    contract_tests += {'name': 'stream_connection', 'prog': 'contract/stream_connection.py',
                       'bins': ['WAYLAND_CLIENT_BIN', 'X11_CLIENT_BIN', 'SLOW_LISTEN_SO', 'FAIL_BACKEND_START_SO']}
    contract_tests += {'name': 'monitor_mirror', 'prog': 'contract/monitor_mirror.py',
                       'bins': devices + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    contract_tests += {'name': 'keyboard_move', 'prog': 'contract/keyboard_move.py', 'bins': devices}
    contract_tests += {'name': 'overview_activation', 'prog': 'contract/overview_activation.py', 'bins': devices}
    contract_tests += {'name': 'overview_workspaces', 'prog': 'contract/overview_workspaces.py', 'bins': devices}
    contract_tests += {'name': 'overview_switcher', 'prog': 'contract/overview_switcher.py', 'bins': devices}
    foreach direction : ['horizontal', 'vertical']
      foreach style : ['workspaces', 'windows']
        contract_tests += {'name': 'overview_table_@0@_@1@'.format(style, direction), 'prog': 'contract/overview_table.py',
                           'args': [direction, style], 'bins': devices}
      endforeach
    endforeach
    contract_tests += {'name': 'opacity_range', 'prog': 'contract/opacity_range.py', 'bins': devices}
    contract_tests += {'name': 'primary', 'prog': 'contract/primary.py', 'bins': devices}
    contract_tests += {'name': 'colors', 'prog': 'contract/colors.py', 'bins': devices}
    foreach part : ['gradient', 'states', 'fade', 'dim', 'turn'] + (bundled ? [] : ['battery', 'places', 'shown', 'unplugged', 'answers'])
      contract_tests += {'name': 'border_colors_' + part, 'prog': 'contract/border_colors.py', 'args': [part],
                         'bins': devices + ['SCREENCOPY_CLIENT_BIN'] + (bundled ? [] : ['MONITOR_MEMORY_SO'])}
    endforeach
    foreach part : ['ways', 'ends']
      contract_tests += {'name': 'urgent_' + part, 'prog': 'contract/urgent.py', 'args': [part], 'bins': devices, 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endforeach
    foreach part, parts : {'places': 1, 'looks': 3}
      contract_tests += {'name': 'rule_options_' + part, 'parts': parts, 'prog': 'contract/rule_options.py', 'args': [part], 'bins': devices}
    endforeach
    foreach part : ['life', 'wake', 'display']
      contract_tests += {'name': 'xwayland_' + part, 'prog': 'contract/xwayland.py', 'args': [part],
                         'bins': devices + ['X11_CLIENT_BIN', 'EXT_IMAGE_COPY_CLIENT_BIN', 'QUEUE_X11_EVENTS_SO'],
                         'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endforeach
    contract_tests += {'name': 'capture', 'prog': 'contract/capture.py', 'bins': devices + ['SCREENCOPY_CLIENT_BIN', 'EXT_IMAGE_COPY_CLIENT_BIN']}
    contract_tests += {'name': 'blur_cache', 'prog': 'contract/blur_cache.py', 'bins': devices + ['SCREENCOPY_CLIENT_BIN'],
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'capture_hidden', 'prog': 'contract/capture_hidden.py', 'bins': devices,
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'protocols', 'prog': 'contract/protocols.py', 'bins': devices,
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'refusals', 'prog': 'contract/refusals.py', 'bins': devices}
    contract_tests += {'name': 'commands', 'parts': 3, 'prog': 'contract/commands.py', 'bins': devices}
    contract_tests += {'name': 'monitors', 'parts': 2, 'prog': 'contract/monitors.py', 'bins': devices}
    contract_tests += {'name': 'places', 'parts': 2, 'prog': 'contract/places.py', 'bins': devices}
    foreach part : ['lines', 'files', 'random']
      contract_tests += {'name': 'config_' + part, 'prog': 'contract/config_file.py', 'args': [part], 'bins': devices}
    endforeach
    contract_tests += {'name': 'repeat', 'prog': 'contract/repeat.py', 'bins': devices,
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    contract_tests += {'name': 'lock', 'prog': 'contract/lock.py', 'bins': devices,
                       'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    if not bundled
      foreach part : ['edge', 'dims', 'fade', 'pen']
        contract_tests += {'name': 'lock_' + part, 'prog': 'contract/lock.py', 'args': [part],
                           'bins': devices + ['MONITOR_MEMORY_SO'], 'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
      endforeach
    endif
    input_tables = ['targets', 'moves', 'stays', 'changes', 'holds', 'covers', 'focus', 'fades', 'slides', 'undrawn', 'keyboard', 'dialogs', 'dialogs_modal', 'dialogs_x11', 'snap']
    if not bundled # they need named monitors. Without a seed it is the table, with one the random walk.
      foreach seed : ['', '1', '2']
        contract_tests += {'name': 'replug' + (seed == '' ? '' : '_walk_' + seed), 'parts': seed == '' ? 3 : 1, 'prog': 'contract/replug.py',
                           'args': seed == '' ? [] : [seed], 'bins': devices}
      endforeach
      contract_tests += {'name': 'explicit_sync', 'prog': 'contract/explicit_sync.py', 'bins': devices + ['FAKE_SYNC_SO'], 'suite': 'render',
                         'env': {'PROTOCOL_XML': ':'.join(wire_xml)}}
    endif
    if not bundled # these need a touch panel, a pen, a touchpad or a named monitor
      input_tables += ['touch', 'panels', 'games', 'travels', 'drags', 'settings', 'triggers', 'gestures', 'follow_1', 'follow_2', 'follow_3', 'follow_4', 'change_1', 'change_2', 'change_3']
    endif
    input_parts = {'snap': 2, 'follow_1': 2, 'follow_2': 2, 'follow_4': 2, 'change_1': 2, 'change_2': 2, 'change_3': 3}
    foreach table : input_tables
      contract_tests += {'name': 'input_' + table, 'parts': input_parts.get(table, 1), 'prog': 'contract/input.py', 'args': [table], 'bins': devices}
    endforeach
    # One test per seed, so they run at once. These six caught every bug that was planted to try the
    # walk. The others are in shale:stress: main runs them after each merge, and the nightly with sanitizers.
    contract_seeds = [1, 2, 3, 9, 11, 24]
    foreach seed : range(1, 47)
      contract_tests += {'name': 'random_session_@0@'.format(seed), 'prog': 'contract/random_session.py',
                         'args': [seed.to_string()], 'bins': ['WAYLAND_CLIENT_BIN', 'X11_TEST_CLIENT_BIN', 'FAKE_EDID_SO'] + (bundled ? [] : ['FAKE_INPUT_SO']),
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
    # A long table is cut in `parts` that run beside each other (share() of session.py).
    parts = t.get('parts', 1)
    foreach i : range(parts)
      test(t['name'] + (parts > 1 ? '_part_@0@'.format(i) : ''), prog, args: args, depends: deps, env: env + {'PART': '@0@/@1@'.format(i, parts)},
        timeout: t.get('timeout', 120), suite: t.get('suite', 'contract'))
    endforeach
  endforeach
endif

session_environment_probe = executable('session_environment_probe',
  files('clients/session_environment_probe.c'), link_with: shale_base,
  include_directories: include_directories('../src'))
test('session_packaging', find_program('tools/session_packaging.py'), suite: 'contract', timeout: 120,
  env: ['MESON_BUILD_ROOT=' + meson.project_build_root(),
        'SESSION_ENVIRONMENT_PROBE_BIN=' + session_environment_probe.full_path(),
        'BUNDLED=' + (bundled ? '1' : '')],
  depends: [shale_exe, shalec_exe, session_environment_probe])
test('shale_doctor', python3, args: [files('tools/shale_doctor.py', '../contrib/shale-doctor')], suite: 'unit', timeout: 30)
test('session_log_default', find_program('tools/session_log_default.sh'), suite: 'unit', timeout: 30,
  env: ['SHALE_SESSION_LAUNCHER=' + meson.project_source_root() / 'contrib/shale-session'])

test('run_session_nested', find_program('tools/run_session_nested.sh'), suite: 'contract', timeout: 120,
  env: ['MESON_BUILD_ROOT=' + meson.project_build_root(), 'SHALEC_BIN=' + shalec_exe.full_path()],
  depends: [shale_exe, shalec_exe])

blur_render_test = executable('test_blur_render', files('unit/test_blur_render.c'),
  dependencies: shale_lib_dep)
test('blur_render', blur_render_test, suite: 'render')
test('blur_render_large', blur_render_test, args: ['1920', '1080'], suite: 'render')
fx_test = executable('test_fx', files('unit/test_fx.c'), dependencies: shale_lib_dep)
test('fx', fx_test, suite: 'render')
effects_damage_test = executable('test_effects_damage', files('unit/test_effects_damage.c') + [xdg_shell_protocol_h],
  dependencies: shale_lib_dep)
test('effects_damage', effects_damage_test, suite: 'unit')
idle_unit = executable('test_idle', files('unit/test_idle.c') + [xdg_shell_protocol_h], dependencies: shale_lib_dep)
test('idle', idle_unit, suite: 'unit')

log_unit = executable('test_log', files('unit/test_log.c'), dependencies: shale_lib_dep)
test('log', log_unit, suite: 'unit')

test('cli', find_program('contract/cli.py'), suite: 'contract', timeout: 120,
  env: ['SHALE_BIN=' + shale_exe.full_path(), 'SHALEC_BIN=' + shalec_exe.full_path()],
  depends: [shale_exe, shalec_exe])

test('inventory', find_program('tools/inventory.sh'), suite: 'unit', timeout: 10)
test('doc_gates_check', find_program('tools/doc_gates_check.sh'), suite: 'unit', timeout: 120)
test('meson_path_check', find_program('tools/meson_path_check.sh'), suite: 'unit', timeout: 10)
test('make_secrets', find_program('tools/make_secrets.sh'), suite: 'unit', timeout: 10)
test('promote', find_program('tools/promote.sh'), args: [meson.project_build_root()], suite: 'unit', timeout: 120,
  depends: [shale_exe, shalec_exe])
test('release', find_program('tools/release.sh'), suite: 'unit')
test('patch_wlroots', find_program('tools/patch_wlroots.sh'), suite: 'unit', timeout: 10)
if not bundled # it checks the names in test/touches, and the release build lacks some contracts
  test('ci_gates', python3, args: [files('tools/ci_gates.py'), meson.project_build_root()], suite: 'unit')
endif
test('comment_blocks_check', python3, args: [files('tools/comment_blocks_check.py')], suite: 'unit', timeout: 10)
