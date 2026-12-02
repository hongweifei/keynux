project(
  'keynux',
  'c',
  version: '0.4.0',
  license: 'MIT',
  meson_version: '>=1.1',
  default_options: [
    'c_std=c11',
    'warning_level=1',
    'werror=false',
    'b_ndebug=if-release',
  ],
)

cc = meson.get_compiler('c')

wlroots = dependency('wlroots-0.20', version: '>=0.20.0')
wayland_server = dependency('wayland-server', version: '>=1.24')
wayland_protocols = dependency('wayland-protocols', version: '>=1.47')
xkbcommon = dependency('xkbcommon', version: '>=1.5')
pixman = dependency('pixman-1')
drm = dependency('libdrm')
freetype = dependency('freetype2', version: '>=2.10')
math = cc.find_library('m', required: false)

# LVGL 统一渲染：源码内置，按 LVGL 官方源集合静态编译。
lvgl_root = meson.current_source_dir() / 'third_party/lvgl/src'
lvgl_dirs = [
  'core', 'display', 'draw', 'draw/sw', 'font', 'indev', 'layouts',
  'misc', 'osal', 'others', 'stdlib', 'themes', 'tick', 'widgets',
  'libs/freetype', 'libs/bin_decoder',
]
lvgl_sources = [lvgl_root / 'lv_init.c']
foreach dir : lvgl_dirs
  lvgl_sources += run_command(
    'find', lvgl_root / dir, '-name', '*.c', check: true,
  ).stdout().strip().split('\n')
endforeach

lvgl_inc = include_directories('third_party/lvgl', 'third_party/lvgl/src')
lvgl_conf_inc = include_directories('third_party')
lvgl_lib = static_library(
  'lvgl',
  lvgl_sources,
  include_directories: [lvgl_inc, lvgl_conf_inc],
  dependencies: [freetype, math],
  c_args: ['-DLV_CONF_INCLUDE_SIMPLE', '-w'],
)
lvgl_dep = declare_dependency(
  link_with: lvgl_lib,
  include_directories: [lvgl_inc, lvgl_conf_inc],
  dependencies: [freetype, math],
)

kx_deps = [wlroots, wayland_server, wayland_protocols, xkbcommon, pixman,
  drm, freetype, lvgl_dep, math]
kx_inc = include_directories('include')

kx_sources = files(
  'src/main.c',
  'src/core/app.c',
  'src/core/focus.c',
  'src/core/output.c',
  'src/core/config.c',
  'src/core/device.c',
  'src/core/power.c',
  'src/core/snapshot.c',
  'src/shell/view.c',
  'src/shell/xdg.c',
  'src/shell/layer.c',
  'src/shell/game.c',
  'src/shell/layout.c',
  'src/shell/scale.c',
  'src/input/input.c',
  'src/input/pad.c',
  'src/input/seat.c',
  'src/input/text_input.c',
  'src/game/library.c',
  'src/ipc/ipc.c',
  'src/ui/ui.c',
  'src/ui/ui_surface.c',
  'src/ui/ui_theme.c',
  'src/ui/ui_apps.c',
  'src/ui/ui_bar.c',
  'src/ui/ui_overlay.c',
  'src/ui/ui_power.c',
  'src/ui/ui_settings.c',
  'src/ui/ui_appmgr.c',
  'src/ui/appmgr_client.c',
  'src/ui/ui_services.c',
  'src/ui/services_client.c',
)

kx_link_args = []
cross_sysroot = meson.get_external_property('sys_root', '')
if cross_sysroot != ''
  kx_link_args += [ '--sysroot=' + cross_sysroot, '-B' + cross_sysroot + '/usr/lib', '-L' + cross_sysroot + '/usr/lib', '-Wl,-rpath-link=' + cross_sysroot + '/usr/lib']
endif

kx_cflags = [
  '-D_GNU_SOURCE',
  '-DWLR_USE_UNSTABLE',
  '-DKEYNUX_VERSION="' + meson.project_version() + '"',
  '-Wno-unused-parameter',
  '-Wno-missing-field-initializers',
]
if cross_sysroot != ''
  kx_cflags += ['-I' + cross_sysroot + '/usr/include']
endif

executable(
  'keynux-wm',
  kx_sources,
  include_directories: kx_inc,
  dependencies: kx_deps,
  c_args: kx_cflags,
  link_args: kx_link_args,
  install: true,
)

executable(
  'keynux-pkgd',
  files('src/pkg/pkgd.c', 'src/pkg/common.c'),
  include_directories: include_directories('src/pkg'),
  c_args: ['-D_GNU_SOURCE'],
  install: false,
)

executable(
  'keynux-pkg',
  files('src/pkg/ctl.c', 'src/pkg/common.c'),
  include_directories: include_directories('src/pkg'),
  c_args: ['-D_GNU_SOURCE'],
  install: false,
)

executable(
  'keynuxctl',
  files('src/ipc/ctl.c'),
  include_directories: kx_inc,
  c_args: kx_cflags,
  link_args: kx_link_args,
  install: true,
)
