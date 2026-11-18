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

# `warning_level`/`werror` are Meson "yielding" built-in options: setting
# them in this project()'s default_options doesn't just apply to shale's own
# targets, it becomes the value every wrap-fetched subproject at every
# nesting depth yields to (libdrm, v4l-utils, seatd, ... -- some of them
# nested two levels down, under wlroots, where shale has no dependency()/
# subproject() call of its own to override just that one). Concretely: this
# used to be `default_options: ['warning_level=3', 'werror=true']` and it
# broke the build over a vendored third-party warning that isn't shale's
# code and wasn't introduced by shale (libdrm's xf86drmMode.c format
# mismatch, then v4l-utils' get_media_devices.c qualifier discard) --
# confirmed as the actual cause of three separate build failures in a row,
# none of which ever reached shale's own src/. Scoping an equivalent
# `-Werror`+warnings bar to shale's own compiled objects via
# add_project_arguments() (below) gets the same strictness for shale's code
# without cascading it into vendored dependencies that were never held to
# it upstream.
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
# wlroots version is pinned per shale release.
wlroots_version = ['>=0.20.0', '<0.21.0']
wlroots        = dependency('wlroots-0.20', version: wlroots_version,
                  fallback: ['wlroots', 'wlroots'])
# SceneFX snapshots share version 0.5.0. Probe the required upstream API
# before resolving a dependency: rejecting it afterwards would prevent the
# fallback subproject from registering its dependency override.
pkg_config = find_program('pkg-config')
scenefx_flags = run_command(pkg_config, '--cflags', '--libs', 'scenefx-0.5', check: false)
scenefx_current = false
if scenefx_flags.returncode() == 0
  scenefx_current = cc.has_function('wlr_scene_blur_set_ignore_alpha_threshold',
    prefix: '#include <scenefx/types/wlr_scene.h>',
    args: ['-DWLR_USE_UNSTABLE'] + scenefx_flags.stdout().strip().split())
endif
if scenefx_current
  scenefx = dependency('scenefx-0.5', version: '>=0.5.0', method: 'pkg-config')
else
  message('Using pinned, unpatched upstream SceneFX fallback')
  scenefx = subproject('scenefx', default_options: ['examples=false']).get_variable('scenefx')
endif
# Upstream headers are not -Wpedantic clean; keep strict warnings for Shale only.
scenefx = scenefx.as_system('system')
wayland_server = dependency('wayland-server')
wayland_protos = dependency('wayland-protocols', version: '>=1.49',
                  fallback: ['wayland-protocols', 'wayland_protocols'])
wayland_scanner = find_program('wayland-scanner', native: true)
xkbcommon      = dependency('xkbcommon')
libinput       = dependency('libinput')
# LuaJIT has no maintained Meson wrap upstream, so this stays a plain
# pkg-config dependency rather than a subprojects/ fallback.
luajit         = dependency('luajit')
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
  command: [python3, gen_reference, '--lua', '--html',
            meson.current_build_dir() / 'reference.html'])
test('reference_drift', python3, args: [gen_reference, '--check'], suite: 'unit')

# Session integration is installed alongside the compositor, not left as examples.
session_conf = configuration_data()
session_conf.set('SHALE_SESSION_EXEC', join_paths(get_option('prefix'), get_option('bindir'), 'shale-session'))
session_conf.set('SHALE_XDG_CONFIG_DIR', join_paths(get_option('prefix'), get_option('sysconfdir'), 'xdg'))
session_conf.set('SHALE_DATA_DIR', join_paths(get_option('prefix'), get_option('datadir')))
configure_file(input: 'contrib/shale-session.in', output: 'shale-session', configuration: session_conf,
  install: true, install_dir: get_option('bindir'), install_mode: 'rwxr-xr-x')
configure_file(input: 'contrib/wayland-sessions/shale.desktop.in', output: 'shale.desktop',
  configuration: session_conf, install: true,
  install_dir: get_option('datadir') / 'wayland-sessions')
install_data('contrib/xdg-desktop-portal/shale-portals.conf',
  install_dir: get_option('datadir') / 'xdg-desktop-portal')
install_data('contrib/xdg-desktop-portal-wlr/config', rename: 'shale',
  install_dir: get_option('sysconfdir') / 'xdg/xdg-desktop-portal-wlr')
