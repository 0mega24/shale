project(
  'shale',
  'c',
  version: '0.1.0',
  license: 'BSD-2-Clause',
  meson_version: '>=1.3',
  default_options: [
    'c_std=gnu11',
  ],
)

cc = meson.get_compiler('c')

# Keep warning_level/werror out of default_options: they leak into wrap subprojects.
# The strict flags below are project arguments, so they apply to shale's code only.
shale_strict_warning_args = cc.get_supported_arguments(
  '-Wall',
  '-Wextra',
  '-Werror',
  '-Wformat=2',
  '-Wformat-security',
  '-Wshadow',
)

# wlroots gates its compositor-facing APIs behind this project-wide define.
add_project_arguments('-DWLR_USE_UNSTABLE', language: 'c')
add_project_arguments('-DSHALE_VERSION="@0@"'.format(meson.project_version()),
                      language: 'c')
add_project_arguments(shale_strict_warning_args, language: 'c')

# --- external dependencies ---
# A build from the wraps links wlroots and SceneFX into the binary, so an install does not change when
# the system updates them. make build-release forces it with force_fallback_for. The features are
# named: with auto, a missing library drops the DRM backend without an error.
wlroots_version = ['>=0.20.0', '<0.21.0']
wlroots        = dependency('wlroots-0.20', version: wlroots_version,
                  fallback: ['wlroots', 'wlroots'],
                  default_options: ['default_library=static', 'werror=false', 'examples=false',
                                    'backends=drm,libinput,x11', 'renderers=gles2',
                                    'allocators=gbm,udmabuf', 'session=enabled', 'xwayland=enabled',
                                    'color-management=enabled', 'libliftoff=enabled'])
bundled = wlroots.type_name() == 'internal'
if bundled
  run_command('scripts/patch-wlroots.sh', check: true)
endif
# SceneFX snapshots share version 0.5.0. Probe the required upstream API
# before resolving a dependency: rejecting it afterwards would prevent the
# fallback subproject from registering its dependency override.
pkg_config = find_program('pkg-config')
scenefx_flags = run_command(pkg_config, '--cflags', '--libs', 'scenefx-0.5', check: false)
scenefx_current = false
# An installed SceneFX brings the installed wlroots, so it does not go with a bundled one.
if scenefx_flags.returncode() == 0 and not bundled
  scenefx_current = cc.has_function('wlr_scene_blur_set_ignore_alpha_threshold',
    prefix: '#include <scenefx/types/wlr_scene.h>',
    args: ['-DWLR_USE_UNSTABLE'] + scenefx_flags.stdout().strip().split())
endif
if scenefx_current
  scenefx = dependency('scenefx-0.5', version: '>=0.5.0', method: 'pkg-config')
else
  message('Using pinned, unpatched upstream SceneFX fallback')
  scenefx_proj = subproject('scenefx',
    default_options: ['default_library=' + (bundled ? 'static' : 'shared'), 'werror=false', 'examples=false'])
  scenefx = scenefx_proj.get_variable('scenefx')
  if bundled
    # A copy: the library target of SceneFX would bring the wlroots archive that it was built with.
    scenefx_archive = custom_target('scenefx-copy', output: 'libscenefx-copy.a',
      input: scenefx_proj.get_variable('lib_scenefx'), command: ['cp', '@INPUT@', '@OUTPUT@'])
    wlroots_archive = custom_target('wlroots-separate', output: 'libwlroots-separate.a',
      input: [scenefx_archive, subproject('wlroots').get_variable('lib_wlr')],
      command: [find_program('scripts/separate-wlroots.sh'), '@INPUT@', '@OUTPUT@'])
    # Everything of the two dependencies but their archives.
    flags_only = {'compile_args': true, 'includes': true, 'link_args': true, 'sources': true}
    wlroots = declare_dependency(link_with: wlroots_archive,
      dependencies: wlroots.partial_dependency(kwargs: flags_only))
    scenefx = declare_dependency(link_with: scenefx_archive,
      dependencies: scenefx.partial_dependency(kwargs: flags_only))
  endif
endif
# Upstream headers are not -Wpedantic clean; keep strict warnings for Shale only.
scenefx = scenefx.as_system('system')
wayland_server = dependency('wayland-server', version: '>=1.23')
wayland_protos = dependency('wayland-protocols', version: '>=1.49',
                  fallback: ['wayland-protocols', 'wayland_protocols'])
wayland_scanner = find_program('wayland-scanner', native: true)
xkbcommon      = dependency('xkbcommon')
libinput       = dependency('libinput')
# LuaJIT has no maintained Meson wrap upstream, so this stays a plain
# pkg-config dependency rather than a subprojects/ fallback.
luajit         = dependency('luajit')
yyjson         = dependency('yyjson', version: '>=0.12', fallback: ['yyjson', 'yyjson_dep'], include_type: 'system',
                  default_options: ['default_library=static'])
pixman         = dependency('pixman-1')
glesv2         = dependency('glesv2')
cairo          = dependency('cairo')
pango          = dependency('pango', include_type: 'system')
pangocairo     = dependency('pangocairo', include_type: 'system')
fontconfig     = dependency('fontconfig')
freetype2      = dependency('freetype2')
xcb_dep        = dependency('xcb')

# --- generated protocol headers ---
wl_protocol_dir = wayland_protos.get_variable('pkgdatadir')

xdg_shell_protocol_h = custom_target(
  'xdg-shell-protocol.h',
  input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
  output: 'xdg-shell-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
)

xdg_shell_protocol_c = custom_target('xdg-shell-server-protocol.c',
  input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
  output: 'xdg-shell-server-protocol.c',
  command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

python3 = find_program('python3')

subdir('src')
subdir('shalec')
subdir('test')

# IPC/config reference generated from the parser, compiled defaults and the
# wiki on every build: build/reference.html. `ninja reference` also refreshes
# contrib/reference-config.lua; `meson test reference_drift` fails on drift.
gen_reference = files('scripts/gen-reference.py')
custom_target('reference-html',
  output: 'reference.html',
  command: [python3, gen_reference, '--html', '@OUTPUT@'],
  build_always_stale: true,
  build_by_default: true)
run_target('reference',
  command: [python3, gen_reference, '--lua', '--nix', '--html',
            meson.current_build_dir() / 'reference.html'])
test('reference_drift', python3, args: [gen_reference, '--check'], suite: 'unit')

# Session integration is installed alongside the compositor, not left as examples.
session_conf = configuration_data()
session_conf.set('SHALE_SESSION_EXEC', join_paths(get_option('prefix'), get_option('bindir'), 'shale-session'))
install_data('contrib/shale-session', 'contrib/shale-doctor', install_dir: get_option('bindir'), install_mode: 'rwxr-xr-x')
configure_file(input: 'contrib/wayland-sessions/shale.desktop.in', output: 'shale.desktop',
  configuration: session_conf, install: true,
  install_dir: get_option('datadir') / 'wayland-sessions')
install_data('contrib/xdg-desktop-portal/shale-portals.conf',
  install_dir: get_option('datadir') / 'xdg-desktop-portal')
install_data('contrib/systemd/shale-session.target', install_dir: 'lib/systemd/user')
