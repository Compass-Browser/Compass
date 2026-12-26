# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import os
import shutil
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from compass_tool import android, cli, play  # noqa: E402
from compass_tool.cli import (args_gn, browser_test_args,  # noqa: E402
                              linux_strip_tool, parser,
                              require_buildable_layout, require_in_tree_init,
                              require_linux_cross_host, require_package_host,
                              run_out_dir, stable_python, sync_cc_wrapper)
from compass_tool.layout import (LINUX_TOOLCHAIN_DIR, Layout,  # noqa: E402
                                 detect, host_cpu, vs_toolchain_hash)
from compass_tool.process import CommandError  # noqa: E402

KEEP_GPU = '--disable-features=MacDisclaimGpuTccResponsibility'


class BuildableLayoutTest(unittest.TestCase):

  def layout(self, in_tree):
    return Layout(Path('/w/compass'), Path('/w/compass-chromium'), in_tree)

  def test_windows_rejects_linked_layout(self):
    with self.assertRaises(CommandError) as raised:
      require_buildable_layout(self.layout(False), 'win32')
    self.assertIn('in-tree', str(raised.exception))

  def test_windows_accepts_in_tree_layout(self):
    require_buildable_layout(self.layout(True), 'win32')

  def test_other_platforms_accept_linked_layout(self):
    require_buildable_layout(self.layout(False), 'darwin')
    require_buildable_layout(self.layout(False), 'linux')

  def test_windows_init_rejects_linked_layout(self):
    with self.assertRaises(CommandError) as raised:
      require_in_tree_init(self.layout(False), 'win32')
    self.assertIn('git clone', str(raised.exception))

  def test_windows_init_accepts_in_tree_layout(self):
    require_in_tree_init(self.layout(True), 'win32')

  def test_other_platforms_init_linked_layout(self):
    require_in_tree_init(self.layout(False), 'darwin')


class LinuxCrossHostTest(unittest.TestCase):

  def layout(self, tmp):
    return Layout(Path(tmp) / 'compass-chromium' / 'src' / 'compass',
                  Path(tmp) / 'compass-chromium', True)

  def test_needs_a_windows_host(self):
    with tempfile.TemporaryDirectory() as tmp:
      for platform in ('darwin', 'linux'):
        with self.assertRaises(CommandError) as raised:
          require_linux_cross_host(self.layout(tmp), platform)
        self.assertIn('Windows host', str(raised.exception))

  def test_needs_the_toolchain(self):
    with tempfile.TemporaryDirectory() as tmp:
      layout = self.layout(tmp)
      with self.assertRaises(CommandError) as raised:
        require_linux_cross_host(layout, 'win32')
      self.assertIn('no Linux toolchain', str(raised.exception))
      bin_dir = layout.src / LINUX_TOOLCHAIN_DIR / 'bin'
      bin_dir.mkdir(parents=True)
      (bin_dir / 'clang++.exe').write_bytes(b'')
      require_linux_cross_host(layout, 'win32')


class PackageHostTest(unittest.TestCase):

  layout = Layout(Path('/w/compass'), Path('/w/compass-chromium'), False)

  def test_each_host_has_its_cpu(self):
    for cpu, platform in (('x64', 'win32'), (None, 'win32'),
                          ('linux-x64', 'linux'), (None, 'linux'),
                          ('x64', 'darwin'), ('linux-x64', 'darwin')):
      with self.assertRaises(CommandError):
        require_package_host(self.layout, cpu, platform)

  def test_linux_needs_the_pinned_checkout(self):
    with mock.patch.object(cli.checkout, 'out_of_sync', return_value=[]):
      require_package_host(self.layout, 'x64', 'linux')
    with mock.patch.object(cli.checkout, 'out_of_sync',
                           return_value=['src/v8 isn\'t at 123']):
      with self.assertRaisesRegex(CommandError, 'src/v8'):
        require_package_host(self.layout, 'x64', 'linux')

  def test_strip_tool(self):
    for cpu, name in (('linux-x64', 'llvm-strip.exe'), ('x64', 'llvm-strip')):
      self.assertEqual(name, linux_strip_tool(self.layout, cpu).name)


class StablePythonTest(unittest.TestCase):
  """cc_wrapper's path stays the same when depot_tools' Python changes."""

  def setUp(self):
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    base = Path(tmp.name).resolve()
    self.layout = Layout(base / 'compass', base / 'chromium', in_tree=False)
    self.exe = 'python3.exe' if sys.platform == 'win32' else 'python3'
    self.link = self.layout.chromium_dir / 'compass-python'
    self.args = base / 'args.gn'

  def install(self, version):
    folder = self.layout.depot_tools / ('bootstrap-%s_bin' % version)
    python = folder / 'python3' / 'bin' / self.exe
    python.parent.mkdir(parents=True)
    python.write_text(version)
    (self.layout.depot_tools / 'python3_bin_reldir.txt').write_text(
        'bootstrap-%s_bin/python3/bin' % version)
    return folder

  def test_the_path_survives_an_update(self):
    old = self.install('2')
    path = stable_python(self.layout)
    self.assertEqual((self.link / 'bin' / self.exe).as_posix(), path)
    self.assertEqual('2', Path(path).read_text())
    self.assertIn(path, args_gn(self.layout, 'release', None))
    self.args.write_text('cc_wrapper = "%s w.py"\n' % path)
    before = self.args.stat().st_mtime_ns

    self.install('3')
    shutil.rmtree(old)  # The link points nowhere now.
    sync_cc_wrapper(self.layout, self.args)
    self.assertEqual('3', Path(path).read_text())
    self.assertEqual(before, self.args.stat().st_mtime_ns)

  def test_a_link_windows_refuses_is_made_again(self):
    self.install('2')
    path = stable_python(self.layout)
    refused = OSError(22, 'untrusted mount point')
    real = os.path.samefile
    # Refused once, then followed: made again, the same path.
    with mock.patch('os.path.samefile', side_effect=[refused, True]):
      self.assertEqual(path, stable_python(self.layout))
    self.assertTrue(real(self.link / 'bin' / self.exe, path))
    # Refused still: it says so, before any compile fails on it.
    with mock.patch('os.path.samefile', side_effect=refused):
      with self.assertRaises(CommandError) as raised:
        stable_python(self.layout)
    self.assertIn('administrator', str(raised.exception))

  def test_a_versioned_path_stays_while_it_works(self):
    old = self.install('2')
    text = 'cc_wrapper = "%s w.py"\ntarget_cpu = "x64"\n' % (
        old / 'python3' / 'bin' / self.exe).as_posix()
    self.args.write_text(text)
    self.install('3')
    sync_cc_wrapper(self.layout, self.args)
    self.assertEqual(text, self.args.read_text())

    shutil.rmtree(old)
    sync_cc_wrapper(self.layout, self.args)
    self.assertEqual(
        'target_cpu = "x64"\ncc_wrapper = "%s w.py"\n' %
        (self.link / 'bin' / self.exe).as_posix(), self.args.read_text())

  def test_one_set_by_hand_stays(self):
    self.install('3')
    for text in ('cc_wrapper = "ccache"\n', 'cc_wrapper = "/gone/py w.py"\n',
                 'target_cpu = "x64"\n'):
      self.args.write_text(text)
      sync_cc_wrapper(self.layout, self.args)
      self.assertEqual(text, self.args.read_text())


class SafeBrowsingKeyTest(unittest.TestCase):

  def setUp(self):
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    base = Path(tmp.name)
    self.layout = Layout(base / 'compass', base, in_tree=False)
    self.file = base / cli.SAFE_BROWSING_KEY_FILE
    self.args = base / 'args.gn'
    self.args.write_text('target_cpu = "x64"\n')
    env = mock.patch.dict(os.environ)
    env.start()
    self.addCleanup(env.stop)
    os.environ.pop(cli.SAFE_BROWSING_KEY_ENV, None)

  def test_from_the_file_or_the_environment(self):
    self.file.write_text('from-file\n')
    self.assertEqual(cli.safe_browsing_key(self.layout), 'from-file')
    os.environ[cli.SAFE_BROWSING_KEY_ENV] = 'from_env'
    self.assertEqual(cli.safe_browsing_key(self.layout), 'from_env')

  def test_only_a_release_needs_one(self):
    self.assertEqual(cli.safe_browsing_key(self.layout), '')
    with self.assertRaises(CommandError):
      cli.safe_browsing_key(self.layout, required=True)
    os.environ[cli.SAFE_BROWSING_KEY_ENV] = 'none'
    self.assertEqual(cli.safe_browsing_key(self.layout, required=True), '')

  def test_a_wrong_key_isnt_shown(self):
    self.file.write_text('a"b')
    with self.assertRaises(CommandError) as raised:
      cli.safe_browsing_key(self.layout)
    self.assertNotIn('a"b', str(raised.exception))

  def test_goes_into_args_gn_but_not_on_android(self):
    before = self.args.read_text()
    cli.sync_safe_browsing_key(self.layout, self.args, None)
    self.assertEqual(self.args.read_text(), before)
    self.file.write_text('key')
    cli.sync_safe_browsing_key(self.layout, self.args, None)
    self.assertEqual(cli.gn_arg(self.args, cli.SAFE_BROWSING_KEY_ARG), 'key')
    cli.sync_safe_browsing_key(self.layout, self.args, 'android-arm64')
    self.assertEqual(cli.gn_arg(self.args, cli.SAFE_BROWSING_KEY_ARG), '')


class DetectTest(unittest.TestCase):

  def test_in_tree_clone_before_init(self):
    layout = detect(Path('/w/compass-chromium/src/compass'), {})
    self.assertTrue(layout.in_tree)
    self.assertEqual(layout.chromium_dir, Path('/w/compass-chromium'))

  def test_plain_src_directory_is_linked(self):
    # ~/src/compass next to ~/src/compass-chromium is the linked layout.
    layout = detect(Path('/home/me/src/compass'), {})
    self.assertFalse(layout.in_tree)
    self.assertEqual(layout.chromium_dir, Path('/home/me/src/compass-chromium'))


class BrowserTestArgsTest(unittest.TestCase):

  def test_headless_by_default(self):
    self.assertEqual(browser_test_args(['--gtest_filter=A.*'], False, 'linux'),
                     ['--headless', '--gtest_filter=A.*'])
    self.assertEqual(browser_test_args([], True, 'linux'), [])

  def test_mac_gpu_process_keeps_the_terminals_access(self):
    self.assertEqual(browser_test_args(['--gtest_filter=A.*'], True, 'darwin'),
                     [KEEP_GPU, '--gtest_filter=A.*'])

  def test_mac_merges_disabled_features(self):
    self.assertEqual(
        browser_test_args(['--disable-features=Foo,Bar', '-x'], False,
                          'darwin'),
        ['--headless', KEEP_GPU + ',Foo,Bar', '-x'])


class IosParserTest(unittest.TestCase):

  def test_sim_arguments(self):
    args = parser().parse_args(
        ['ios', 'sim', '--device', 'iPhone X', '--screenshot', '/tmp/a.png',
         '--app-arg=-ResetState'])
    self.assertEqual(args.action, 'sim')
    self.assertEqual(args.device, 'iPhone X')
    self.assertEqual(args.screenshot, '/tmp/a.png')
    self.assertEqual(args.app_args, ['-ResetState'])

  def test_archive_arguments(self):
    args = parser().parse_args(
        ['ios', 'archive', '--upload', '--api-key', 'k.p8', '--api-key-id',
         'ABC', '--api-issuer', 'uuid'])
    self.assertEqual(args.action, 'archive')
    self.assertTrue(args.upload)
    self.assertEqual((args.api_key, args.api_key_id, args.api_issuer),
                     ('k.p8', 'ABC', 'uuid'))

  def test_rejects_unknown_action(self):
    with self.assertRaises(SystemExit):
      parser().parse_args(['ios', 'deploy'])


class OutDirTest(unittest.TestCase):

  def layout(self):
    return Layout(Path('/w/compass'), Path('/w/compass-chromium'), False)

  def test_host_cpu_uses_gn_names(self):
    self.assertEqual(host_cpu('x86_64'), 'x64')
    self.assertEqual(host_cpu('arm64'), 'arm64')
    self.assertEqual(host_cpu('AMD64'), 'x64')

  def test_cpu_arguments(self):
    for argv in (['gen', 'portable'], ['build', '-c', 'portable'],
                 ['run', '-c', 'portable'], ['sign'], ['release', 'publish']):
      args = parser().parse_args(argv + ['--cpu', 'x64'])
      self.assertEqual(args.cpu, 'x64')

  def test_out_dir_without_cpu_is_unchanged(self):
    self.assertEqual(self.layout().out_dir('release'),
                     Path('/w/compass-chromium/src/out/Release'))

  def test_out_dir_per_cpu(self):
    self.assertEqual(self.layout().out_dir('release', 'x64'),
                     Path('/w/compass-chromium/src/out/Release-x64'))

  def test_out_dir_for_windows_from_a_mac(self):
    self.assertEqual(self.layout().out_dir('release', 'win-x64'),
                     Path('/w/compass-chromium/src/out/Release-win-x64'))
    self.assertEqual('win-x64', parser().parse_args(
        ['release', 'build-win', '--cpu', 'win-x64']).cpu)

  def test_out_dir_for_android(self):
    self.assertEqual(self.layout().out_dir('portable', 'android-arm64'),
                     Path('/w/compass-chromium/src/out/Portable-android-arm64'))
    self.assertEqual('android-arm64', parser().parse_args(
        ['gen', 'portable', '--cpu', 'android-arm64']).cpu)
    self.assertTrue(parser().parse_args(
        ['gen', 'portable', '--cpu', 'android-arm64',
         '--skip-patches']).skip_patches)

  def test_out_dir_for_linux_from_windows(self):
    self.assertEqual(self.layout().out_dir('portable', 'linux-x64'),
                     Path('/w/compass-chromium/src/out/Portable-linux-x64'))
    for argv in (['gen', 'portable', '--cpu', 'linux-x64'],
                 ['build', '-c', 'portable', '--cpu', 'linux-x64']):
      self.assertEqual('linux-x64', parser().parse_args(argv).cpu)

  def test_build_commands_take_cpu(self):
    for argv in (['gen', 'release', '--cpu', 'x64'],
                 ['build', '-c', 'release', '--cpu', 'x64'],
                 ['run', '-c', 'release', '--cpu', 'x64'],
                 ['test', '--cpu', 'x64']):
      self.assertEqual(parser().parse_args(argv).cpu, 'x64', argv)

  def test_run_defaults_to_release(self):
    self.assertEqual(parser().parse_args(['run']).config, 'release')

  def test_run_opens_the_host_cpus_build_on_a_mac(self):
    with tempfile.TemporaryDirectory() as tmp:
      layout = Layout(Path(tmp) / 'compass', Path(tmp), False)
      out = Path(tmp) / 'src' / 'out'
      with mock.patch.object(cli, 'host_cpu', return_value='arm64'):
        # No per-CPU build: out/<Config>, as `compass gen debug` makes.
        self.assertEqual(run_out_dir(layout, 'debug', None, 'darwin'),
                         out / 'Debug')
        (out / 'Release-arm64').mkdir(parents=True)
        self.assertEqual(run_out_dir(layout, 'release', None, 'darwin'),
                         out / 'Release-arm64')
        self.assertEqual(run_out_dir(layout, 'release', 'x64', 'darwin'),
                         out / 'Release-x64')
        self.assertEqual(run_out_dir(layout, 'release', None, 'win32'),
                         out / 'Release')

  def test_rejects_unknown_cpu(self):
    with self.assertRaises(SystemExit):
      parser().parse_args(['gen', '--cpu', 'riscv'])

  def test_sign_and_release_take_universal(self):
    self.assertTrue(parser().parse_args(['sign', '--universal']).universal)
    self.assertTrue(parser().parse_args(['release', '--universal']).universal)
    self.assertFalse(parser().parse_args(['sign']).universal)

  def test_universal_defaults_to_release(self):
    args = parser().parse_args(['universal', '--build', '-j', '6'])
    self.assertEqual((args.config, args.build, args.jobs), ('release', True, 6))


class IosDeviceTest(unittest.TestCase):

  def test_device_arguments(self):
    args = parser().parse_args(
        ['ios', 'device', '--api-key', 'k.p8', '--api-key-id', 'ID',
         '--api-issuer', 'ISS'])
    self.assertEqual(args.action, 'device')
    self.assertEqual(args.api_key_id, 'ID')


class IosXcconfigTest(unittest.TestCase):

  def test_local_xcconfig_only_when_present(self):
    import tempfile
    from compass_tool.cli import ios_xcconfig_args
    with tempfile.TemporaryDirectory() as d:
      ios = Path(d)
      self.assertEqual([], ios_xcconfig_args(ios))
      (ios / 'Local.xcconfig').write_text('COMPASS_SYNC_SERVER =\n')
      self.assertEqual(['-xcconfig', str(ios / 'Local.xcconfig')],
                       ios_xcconfig_args(ios))


class IosTestCleanTest(unittest.TestCase):

  def test_build_dropped_only_when_sync_proto_changes(self):
    from compass_tool.cli import clean_if_sync_proto_changed
    with tempfile.TemporaryDirectory() as d:
      kit = Path(d)
      proto = kit / 'Sources' / 'SyncProto'
      proto.mkdir(parents=True)
      (proto / 'a.pb.swift').write_text('struct A { var x = 1 }\n')
      products = kit / '.build' / 'out' / 'Products'

      def build():
        products.mkdir(parents=True, exist_ok=True)
        clean_if_sync_proto_changed(kit)

      # No stamp yet (a tree built before the check): from scratch once.
      build()
      self.assertFalse(products.exists())
      build()
      self.assertTrue(products.exists())
      (kit / 'Sources' / 'Other.swift').write_text('// not SyncProto\n')
      build()
      self.assertTrue(products.exists())
      (proto / 'a.pb.swift').write_text('struct A { var x = 1; var y = 2 }\n')
      build()
      self.assertFalse(products.exists())
      build()
      self.assertTrue(products.exists())


if __name__ == '__main__':
  unittest.main()


class PublishAndroidTest(unittest.TestCase):
  """`release publish-android`: the APK on GitHub first, then the feeds."""

  VERSION = '20261225.0100'

  def setUp(self):
    self.tmp = Path(tempfile.mkdtemp())
    self.addCleanup(shutil.rmtree, self.tmp)
    self.layout = Layout(self.tmp / 'compass', self.tmp / 'chromium', False)
    self.apk = self.tmp / 'built.apk'
    self.key = self.tmp / 'key'
    self.key.write_text('x')
    self.calls = []

  def build(self, *names):
    with zipfile.ZipFile(self.apk, 'w') as z:
      for name in ('AndroidManifest.xml',) + names:
        z.writestr(name, 'x')

  def publish(self, *flags, certificate='aa', code=None):
    args = parser().parse_args(['release', 'publish-android', self.VERSION,
                                '--apk', str(self.apk)] + list(flags))

    def sign(src, built, signed, *key):
      signed.parent.mkdir(parents=True, exist_ok=True)
      shutil.copyfile(built, signed)

    def log(name):
      return lambda *a, **k: self.calls.append(name)

    code = code or play.version_code(self.VERSION)
    manifest = {'releases': []}
    patches = [
        mock.patch.object(cli, 'ANDROID_RELEASE_KEYSTORE', self.key),
        mock.patch.object(cli, 'ANDROID_RELEASE_PASSWORD', self.key),
        mock.patch.object(cli, 'git_commit', return_value='abc'),
        mock.patch.object(cli.sparkle, 'ensure', return_value=self.tmp),
        mock.patch.object(Layout, 'chromium_version', return_value='159.0.0.1'),
        mock.patch.multiple(
            cli.android, apk_version_code=lambda *a: code, sign_apk=sign,
            keystore_sha256=lambda *a: 'aa', apk_signer_sha256=lambda *a: 'aa',
            updater_certificate=lambda root: certificate),
        mock.patch.multiple(
            cli.release, load=lambda: manifest,
            fetch_manifest=lambda: {'releases': []},
            ed_sign=lambda *a: 'sig', publish_assets=log('assets'),
            write_feeds=log('write'), upload=log('upload')),
    ]
    for p in patches:
      p.start()
      self.addCleanup(p.stop)
    cli.publish_android(self.layout, args)
    return manifest

  def test_the_apk_goes_up_before_the_feeds(self):
    self.build()
    manifest = self.publish('--channel', 'beta')
    self.assertEqual(['assets', 'write', 'upload'], self.calls)
    added, = manifest['releases']
    self.assertEqual((self.VERSION, 'beta', '159.0.0.1'),
                     (added['version'], added['channel'], added['chromium']))
    self.assertEqual(1263590100, added['android']['version_code'])

  def test_no_upload_leaves_the_feeds_alone(self):
    self.build()
    self.assertEqual([], self.publish('--no-upload')['releases'])
    self.assertEqual([], self.calls)

  def test_refuses_a_build_for_a_test_server(self):
    self.build(android.TEST_UPDATER_MARK)
    with self.assertRaisesRegex(CommandError, 'test server'):
      self.publish()
    self.assertEqual([], self.calls)

  def test_refuses_what_could_not_update(self):
    self.build()
    with self.assertRaisesRegex(CommandError, 'versionCode'):
      self.publish(code=5)
    with self.assertRaisesRegex(CommandError, 'updates.gni'):
      self.publish(certificate='bb')
    self.assertEqual([], self.calls)

  def test_the_build_files_agree(self):
    # The mark's name in the build, the certificate, and the permission the
    # app bundle must not have (docs/design/updates.md, "Android").
    root = Path(__file__).resolve().parents[2]
    build = (root / 'android' / 'BUILD.gn').read_text()
    self.assertIn('"%s"' % android.TEST_UPDATER_MARK.partition('/')[2], build)
    self.assertRegex(android.updater_certificate(root), '^[0-9a-f]{64}$')
    self.assertIn('compass_android_update_test_server = ""\n',
                  (root / 'android' / 'updates.gni').read_text())
    bundle = build[build.index('("compass_bundle__base_bundle_module")'):
                   build.index('robolectric_binary(')]
    self.assertIn('"//compass/android/AndroidManifest.xml"', bundle)
    for name in ('AndroidManifestApk', 'updater'):
      self.assertNotIn(name, bundle)
    # The APK and the unit tests.
    self.assertEqual(2, build.count('":updater_java",'))
    shared = (root / 'android' / 'AndroidManifest.xml').read_text()
    self.assertNotIn('UPDATE_PACKAGES_WITHOUT_USER_ACTION', shared)
    self.assertNotIn('compass.updates', shared)


class WinCrossTest(unittest.TestCase):

  def make(self, tmp):
    chromium = Path(tmp) / 'compass-chromium'
    (chromium / 'src' / 'build').mkdir(parents=True)
    (chromium / 'src' / 'build' / 'vs_toolchain.py').write_text(
        "SDK = 1\nTOOLCHAIN_HASH = '3bfcb536c8'\nSDK_VERSION = '10.0.28000.0'\n")
    return Layout(Path(tmp) / 'compass', chromium, False)

  def test_toolchain_env(self):
    with tempfile.TemporaryDirectory() as tmp:
      layout = self.make(tmp)
      self.assertEqual('3bfcb536c8', vs_toolchain_hash(layout.src))
      self.assertEqual({}, layout.win_toolchain_env())
      layout.win_toolchain_dir.mkdir()
      (layout.win_toolchain_dir / '6f8bd28bfd.zip').write_bytes(b'')
      self.assertEqual({
          'DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL': str(layout.win_toolchain_dir),
          'GYP_MSVS_HASH_3bfcb536c8': '6f8bd28bfd',
      }, layout.win_toolchain_env())
      if sys.platform != 'win32':
        self.assertEqual('6f8bd28bfd',
                         layout.env()['GYP_MSVS_HASH_3bfcb536c8'])

  def test_args_gn(self):
    with tempfile.TemporaryDirectory() as tmp:
      text = args_gn(self.make(tmp), 'release', 'win-x64')
      self.assertIn('target_os = "win"\n', text)
      self.assertIn('target_cpu = "x64"\n', text)
      self.assertIn('import("//compass/config/args/release.gn")', text)
      self.assertNotIn('target_os', args_gn(self.make(tmp + '/b'), 'release',
                                             'x64'))

  def test_args_gn_for_linux_from_windows(self):
    with tempfile.TemporaryDirectory() as tmp:
      text = args_gn(self.make(tmp), 'portable', 'linux-x64')
      self.assertIn('target_os = "linux"\n', text)
      self.assertIn('target_cpu = "x64"\n', text)
      self.assertIn('import("//compass/config/args/portable.gn")', text)
      self.assertTrue(text.rstrip().endswith(
          'import("//compass/config/args/linux.gn")'))

  def test_linux_args_name_the_toolchain_dir(self):
    linux_gn = (Path(__file__).resolve().parents[2] / 'config' / 'args' /
                'linux.gn').read_text()
    self.assertIn('clang_base_path = "//%s"' % LINUX_TOOLCHAIN_DIR, linux_gn)

  def test_args_gn_for_android(self):
    with tempfile.TemporaryDirectory() as tmp:
      text = args_gn(self.make(tmp), 'portable', 'android-arm64')
      self.assertIn('target_os = "android"\n', text)
      self.assertIn('target_cpu = "arm64"\n', text)
      self.assertIn('import("//compass/config/args/portable.gn")', text)
      lines = text.rstrip().splitlines()
      if sys.platform.startswith('linux'):
        # The Mac host's V8 arg, back to V8's default after android.gn.
        self.assertEqual(lines.pop(), 'v8_use_host_cpu_arm_features = true')
      self.assertEqual(lines[-1], 'import("//compass/config/args/android.gn")')
