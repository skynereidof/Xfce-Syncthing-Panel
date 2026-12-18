project('xfce-syncthing-panel', 'c', version: '0.1.7', license: 'GPL-3.0-only',
  default_options: ['c_std=c11', 'warning_level=2', 'prefix=/usr'])

panel = dependency('libxfce4panel-2.0', version: '>=4.16')
gtk = dependency('gtk+-3.0', version: '>=3.22')
json_glib = dependency('json-glib-1.0', version: '>=1.6')
soup = dependency('libsoup-2.4')

conf = configuration_data()
conf.set_quoted('ICON_PATH', join_paths(get_option('prefix'), get_option('datadir'),
  'icons', 'hicolor', 'scalable', 'apps', 'xfce4-syncthing-panel.svg'))
configure_file(output: 'config.h', configuration: conf)

shared_module('xfce4-syncthing-panel', 'syncthing-panel.c',
  dependencies: [panel, gtk, json_glib, soup],
  install: true,
  install_dir: join_paths(get_option('libdir'), 'xfce4', 'panel', 'plugins'))

install_data('xfce4-syncthing-panel.desktop',
  install_dir: join_paths(get_option('datadir'), 'xfce4', 'panel', 'plugins'))

install_data('icons/xfce4-syncthing-panel.svg',
  install_dir: join_paths(get_option('datadir'), 'icons', 'hicolor', 'scalable', 'apps'))
