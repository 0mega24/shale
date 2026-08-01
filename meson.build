project(
  'shale',
  'c',
  version: '0.1.0',
  license: 'BSD-2-Clause',
  default_options: [
    'c_std=gnu11',
    'warning_level=3',
    'werror=false',
  ],
)

cc = meson.get_compiler('c')

shale_warning_args = cc.get_supported_arguments(
  '-Wformat=2',
  '-Wformat-security',
  '-Wshadow',
)

# wlroots' public headers gate unstable (i.e. all currently-used) APIs
# behind this define; every wlroots-based compositor sets it project-wide.
add_project_arguments('-DWLR_USE_UNSTABLE', language: 'c')
add_project_arguments(shale_warning_args, language: 'c')

# --- external dependencies ---
# wlroots version is pinned per shale release; see docs/roadmap.md Phase 1.
wlroots_version = ['>=0.20.0', '<0.21.0']
wlroots        = dependency('wlroots-0.20', version: wlroots_version,
                  fallback: ['wlroots', 'wlroots'])
scenefx        = dependency('scenefx-0.5', version: ['>=0.5.0', '<0.6.0'],
                  fallback: ['scenefx', 'scenefx'])
wayland_server = dependency('wayland-server')
wayland_protos = dependency('wayland-protocols', version: '>=1.32')
wayland_scanner = find_program('wayland-scanner', native: true)
xkbcommon      = dependency('xkbcommon')
# LuaJIT (Phase 4 Stage 4a, docs/roadmap.md): no maintained meson wrap exists
# upstream (LuaJIT's own build is a hand-rolled Makefile), so this is a
# plain pkg-config dependency rather than a subprojects/ fallback like
# wlroots/scenefx -- see plan-lua-config-core.md's "Risks" section.
luajit         = dependency('luajit')
pixman         = dependency('pixman-1')
glesv2         = dependency('glesv2')
cairo          = dependency('cairo')
pango          = dependency('pango')
pangocairo     = dependency('pangocairo')
fontconfig     = dependency('fontconfig')
freetype2      = dependency('freetype2')

# --- generated protocol headers ---
wl_protocol_dir = wayland_protos.get_variable('pkgdatadir')

xdg_shell_protocol_h = custom_target(
  'xdg-shell-protocol.h',
  input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
  output: 'xdg-shell-protocol.h',
  command: [wayland_scanner, 'server-header', '@INPUT@', '@OUTPUT@'],
)

subdir('src')
subdir('shalec')
subdir('test')
