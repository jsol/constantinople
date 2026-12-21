project('constantinople', 'c',
  version: '0.2.0',
  meson_version: '>= 0.60',
  default_options: ['warning_level=2', 'c_std=gnu11'])

add_project_arguments('-Wno-unused-parameter', language: 'c')
add_project_arguments('-DCP_VERSION="@0@"'.format(meson.project_version()), language: 'c')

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
  'web/constantinople.gresource.xml',
  source_dir: 'web',
  c_name: 'cp_web')

executable('constantinople-server',
  'src/server/main.c', web_res,
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, gio, soup, json],
  install: true)

executable('constantinople-bot',
  'src/bot/main.c',
  include_directories: inc,
  link_with: engine,
  dependencies: [glib, gio, soup, json],
  install: true)

gtk = dependency('gtk4', version: '>= 4.14', required: get_option('gtk'))
adw = dependency('libadwaita-1', version: '>= 1.6', required: get_option('gtk'))
if gtk.found() and adw.found()
  gtk_res = gnome.compile_resources('gtk-resources',
    'src/gtk/constantinople-gtk.gresource.xml',
    source_dir: ['src/gtk', 'art'],
    c_name: 'cp_gtk')
  executable('constantinople-gtk',
    'src/gtk/main.c', 'src/gtk/board.c', 'src/gtk/art.c', 'src/gtk/net.c', gtk_res,
    include_directories: inc,
    dependencies: [glib, gio, soup, json, gtk, adw],
    install: true)

  app_id = 'io.github.jsol.Constantinople'
  install_data('data' / app_id + '.desktop',
    install_dir: get_option('datadir') / 'applications')
  install_data('data' / app_id + '.metainfo.xml',
    install_dir: get_option('datadir') / 'metainfo')
  install_subdir('data/icons', install_dir: get_option('datadir'))

  desktop_validate = find_program('desktop-file-validate', required: false)
  if desktop_validate.found()
    test('desktop-file', desktop_validate, args: [files('data' / app_id + '.desktop')])
  endif
  appstreamcli = find_program('appstreamcli', required: false)
  if appstreamcli.found()
    test('metainfo', appstreamcli,
      args: ['validate', '--no-net', files('data' / app_id + '.metainfo.xml')])
  endif
endif

libm = meson.get_compiler('c').find_library('m', required: false)

executable('constantinople-lab',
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
