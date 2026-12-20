project('constantinopel', 'c',
  version: '0.1.0',
  meson_version: '>= 0.60',
  default_options: ['warning_level=2', 'c_std=gnu11'])

add_project_arguments('-Wno-unused-parameter', language: 'c')

glib = dependency('glib-2.0', version: '>= 2.74')
gio = dependency('gio-2.0')
soup = dependency('libsoup-3.0')
json = dependency('json-glib-1.0')

gnome = import('gnome')

inc = include_directories('src')

engine = static_library('cpengine',
  'src/engine/game.c',
  'src/engine/actions.c',
  'src/engine/cards.c',
  'src/engine/state.c',
  'src/engine/sim.c',
  'src/engine/planner.c',
  'src/bot/strategy.c',
  'src/bot/wheelbarrow.c',
  include_directories: inc,
  dependencies: [glib, json])

web_res = gnome.compile_resources('web-resources',
  'web/constantinopel.gresource.xml',
  source_dir: 'web',
  c_name: 'cp_web')

executable('constantinopel-server',
  'src/server/main.c', web_res,
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, gio, soup, json],
  install: true)

executable('constantinopel-bot',
  'src/bot/main.c',
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, gio, soup, json],
  install: true)

gtk = dependency('gtk4', version: '>= 4.14', required: get_option('gtk'))
adw = dependency('libadwaita-1', version: '>= 1.6', required: get_option('gtk'))
if gtk.found() and adw.found()
  gtk_res = gnome.compile_resources('gtk-resources',
    'src/gtk/constantinopel-gtk.gresource.xml',
    source_dir: ['src/gtk', 'art'],
    c_name: 'cp_gtk')
  executable('constantinopel-gtk',
    'src/gtk/main.c', 'src/gtk/board.c', 'src/gtk/art.c', 'src/gtk/net.c', gtk_res,
    include_directories: inc,
    dependencies: [glib, gio, soup, json, gtk, adw],
    install: true)
endif

libm = meson.get_compiler('c').find_library('m', required: false)

executable('constantinopel-lab',
  'src/lab/main.c', 'src/lab/stats.c',
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, json, libm],
  install: true)

test_engine = executable('test-engine',
  'tests/test-engine.c',
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, json])
test('engine', test_engine, timeout: 300,
  env: ['G_TEST_SRCDIR=' + (meson.current_source_dir() / 'tests')])
