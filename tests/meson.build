# SPDX-License-Identifier: Zlib

zathura_program = find_program('zathura', required: false)
if not get_option('pdf').allowed() or not zathura_program.found()
  subdir_done()
endif

open_document = [
  files('open_document.sh'),
  zathura_program.full_path(),
  meson.project_build_root(),
  files('simple.pdf')
]

xvfb = find_program('xvfb-run', required: get_option('tests-x11'))
if xvfb.found()
  xvfb_args = ['-s', '-screen 0 1400x900x24 -ac +extension GLX +render -noreset']
  xvfb_h_output = run_command(xvfb, '-h', capture: true, check: false)
  if xvfb_h_output.stdout().contains('--auto-display')
    # because Arch and Fedora
    xvfb_args += ['-d']
  else
    xvfb_args += ['-a']
  endif

  test('xvfb_open_document', xvfb,
    args: xvfb_args + open_document + [meson.current_build_dir() / 'xvfb'],
    env: [
      'NO_AT_BRIDGE=1',
      'GTK_A11Y=none',
      'MESA_LOG=null',
      'LIBGL_DEBUG=quiet',
      'EGL_LOG_LEVEL=fatal',
      'GDK_BACKEND=x11'
    ]
  )
endif

weston = find_program('weston', required: get_option('tests-wayland'))
if weston.found()
  weston_session = find_program(meson.current_source_dir() / 'weston_session.sh')

  test('weston_open_document', weston_session,
    args: open_document + [meson.current_build_dir() / 'weston'],
    env: [
      'NO_AT_BRIDGE=1',
      'GTK_A11Y=none',
      'WAYLAND_DISPLAY=zathura-test-weston',
      'GDK_BACKEND=wayland'
    ]
  )
endif
