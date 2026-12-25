project(
  'mopacc',
  'c',
  version: '0.2.2',
  license: 'MIT',
  meson_version: '>=1.3.0',
  default_options: ['warning_level=2', 'c_std=c11'],
)

cc = meson.get_compiler('c')
python = find_program('python3')
pkgconfig = import('pkgconfig')
inc = include_directories('include')
math_dep = cc.find_library('m', required: false)

common_c_args = ['-DMOPACC_VERSION_STRING="' + meson.project_version() + '"']
if cc.get_id() != 'msvc'
  common_c_args += ['-Wall', '-Wextra', '-Wpedantic']
endif

fs = import('fs')
mopac_root = get_option('mopac_root')
if mopac_root == ''
  mopac_root = run_command(
    'sh',
    '-c',
    'printf %s "${MOPAC_ROOT:-${CONDA_PREFIX:-}}"',
    check: true,
  ).stdout().strip()
endif

has_mopac = get_option('with_mopac')
mopac_inc = []
mopac_lib = []
if has_mopac
  if mopac_root == ''
    error('with_mopac requires -Dmopac_root= or MOPAC_ROOT/CONDA_PREFIX')
  endif
  # Relative prefixes are taken from the source root. Collapse '..' so
  # fs.relative_to() and include_directories() see where the prefix
  # really is, not a path that merely starts inside the source tree.
  mopac_root = run_command(
    python,
    '-c',
    'import os, sys; sys.stdout.write(os.path.normpath(os.path.join(*sys.argv[1:])))',
    meson.current_source_dir(),
    mopac_root,
    check: true,
  ).stdout()
  summary('mopac_root', mopac_root, section: 'OpenMOPAC')
  mopac_inc_dir = mopac_root / 'include'
  if not fs.is_file(mopac_inc_dir / 'mopac.h')
    error('mopac.h not found under ' + mopac_inc_dir)
  endif
  # include_directories() rejects absolute paths inside the source tree,
  # which is where pixi puts $CONDA_PREFIX (.pixi/envs/mopac).
  mopac_inc_rel = fs.relative_to(mopac_inc_dir, meson.current_source_dir())
  mopac_inc_head = mopac_inc_rel.replace('\\', '/').split('/')[0]
  if fs.is_absolute(mopac_inc_rel) or mopac_inc_head == '..'
    mopac_inc = include_directories(mopac_inc_dir)
  else
    mopac_inc = include_directories(mopac_inc_rel)
  endif
  mopac_lib = cc.find_library(
    'mopac',
    dirs: [mopac_root / 'lib', mopac_root / 'lib64'],
    required: true,
  )
endif

if has_mopac
  lib_sources = ['src/mopacc.c']
  lib_inc = [inc, mopac_inc]
  lib_deps = [math_dep, mopac_lib]
else
  lib_sources = ['src/mopacc_stub.c']
  lib_inc = [inc]
  lib_deps = [math_dep]
endif

libmopacc = library(
  'mopacc',
  lib_sources,
  include_directories: lib_inc,
  dependencies: lib_deps,
  c_args: common_c_args,
  install: true,
  version: meson.project_version(),
  soversion: '2',
)

mopacc_dep = declare_dependency(
  link_with: libmopacc,
  include_directories: inc,
)

install_headers('include/mopacc.h', subdir: 'mopacc')
pkgconfig.generate(
  name: 'mopacc',
  filebase: 'mopacc',
  libraries: libmopacc,
  subdirs: 'mopacc',
  version: meson.project_version(),
  description: 'Stable C ABI for embedding OpenMOPAC',
)

if get_option('with_tests')
  test_stub = executable(
    'test_stub_abi',
    'tests/test_stub_abi.c',
    include_directories: inc,
    link_with: libmopacc,
    c_args: common_c_args,
  )
  test('stub_abi', test_stub)

  test_energy_gradient = executable(
    'test_mopacc_energy_gradient',
    'tests/test_mopacc_energy_gradient.c',
    include_directories: inc,
    link_with: libmopacc,
    dependencies: [math_dep],
    c_args: common_c_args,
  )
  test('energy_gradient', test_energy_gradient)

  test_session = executable(
    'test_mopacc_session',
    'tests/test_mopacc_session.c',
    include_directories: inc,
    link_with: libmopacc,
    dependencies: [math_dep],
    c_args: common_c_args,
  )
  test('session', test_session)

  test_spin = executable(
    'test_mopacc_spin',
    'tests/test_mopacc_spin.c',
    include_directories: inc,
    link_with: libmopacc,
    dependencies: [math_dep],
    c_args: common_c_args,
  )
  test('spin', test_spin)

  host_hcn = executable(
    'host_hcn_am1',
    'examples/host_hcn_am1.c',
    include_directories: inc,
    link_with: libmopacc,
    c_args: common_c_args,
  )

  test(
    'readme-abi-surface',
    python,
    args: [meson.current_source_dir() / 'tests/test_readme_abi_surface.py'],
    suite: ['docs', 'packaging'],
  )
  test(
    'meson-install-contract',
    python,
    args: [meson.current_source_dir() / 'tests/test_meson_install_contract.py'],
    suite: ['packaging'],
  )
  meson_prog = find_program('meson', required: false)
  pkg_config_prog = find_program('pkg-config', 'pkgconf', required: false)
  if meson_prog.found() and pkg_config_prog.found()
    test(
      'mopacc-installed-pkgconfig-consumer',
      python,
      args: [
        meson.current_source_dir() / 'tests/test_installed_pkgconfig_consumer.py',
        '--source-dir',
        meson.current_source_dir(),
        '--build-root',
        meson.current_build_dir() / 'installed-pkgconfig-consumer',
        '--install-prefix',
        meson.current_build_dir() / 'installed-pkgconfig-consumer-prefix',
        '--meson',
        meson_prog.full_path(),
        '--cc',
        cc.cmd_array().length() > 1 ? cc.cmd_array()[1] : cc.cmd_array()[0],
        '--pkg-config',
        pkg_config_prog.full_path(),
      ],
      is_parallel: false,
      timeout: 240,
      suite: ['packaging'],
    )
  endif
  if meson_prog.found()
    test(
      'mopac-root-relative-configure',
      python,
      args: [
        meson.current_source_dir() / 'tests/test_relative_mopac_root.py',
        '--source-dir',
        meson.current_source_dir(),
        '--meson',
        meson_prog.full_path(),
        '--cc',
        cc.cmd_array().length() > 1 ? cc.cmd_array()[1] : cc.cmd_array()[0],
      ],
      timeout: 120,
      suite: ['packaging'],
    )
  endif
endif
