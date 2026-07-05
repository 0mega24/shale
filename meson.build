project(
  'shale',
  'c',
  version: '0.1.0',
  license: 'BSD-2-Clause',
  default_options: [
    'c_std=c11',
    'warning_level=2',
    'werror=false',
  ],
)

cc = meson.get_compiler('c')

# --- external dependencies ---
# wlroots version is pinned per shale release; see docs/roadmap.md Phase 1.
wlroots_version = '>=0.18.0'
wlroots        = dependency('wlroots-0.18', version: wlroots_version, required: false)
wayland_server = dependency('wayland-server', required: false)
wayland_protos = dependency('wayland-protocols', version: '>=1.32', required: false)
xkbcommon      = dependency('xkbcommon', required: false)
pixman         = dependency('pixman-1', required: false)

if not wlroots.found()
  warning('wlroots not found; this is a scaffold-only checkout (see docs/roadmap.md Phase 1)')
endif

subdir('src')
