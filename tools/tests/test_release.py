# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import importlib.util
import json
import plistlib
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from compass_tool import release, sparkle  # noqa: E402
from compass_tool.cli import (gn_arg, parser, set_gn_arg,  # noqa: E402
                              sync_chrome_version, sync_mojom_salt,
                              upstream_chromium_version,
                              win_build, win_build_info)

SPARKLE = '{http://www.andymatuschak.org/xml-namespaces/sparkle}'


def _release(version, channel, deltas=(), win=False, build=0):
  r = {
      'version': version,
      'channel': channel,
      'commit': 'abc1234',
      'chromium': '156.0.8078.48',
      'date': '2026-11-03T01:15:00Z',
      'notes': '',
      'mac': {
          'file': 'mac/Compass-%s.dmg' % version,
          'size': 1000,
          'sha256': 'ff',
          'ed_signature': 'sig' + version,
          'minimum_system_version': '12.0',
          'deltas': [{
              'from': d,
              'file': 'mac/Compass-%s-%s.delta' % (d, version),
              'size': 10,
              'ed_signature': 'dsig',
          } for d in deltas],
      },
  }
  if win:
    r['win'] = {'file': 'win/CompassSetup-%s.exe' % version, 'size': 5,
                'sha256': 'ee', 'ed_signature': 'w', 'build': build}
  return r


MANIFEST = {
    'schema': 1,
    'releases': [
        _release('20261102.1000', 'stable'),
        _release('20261103.0215', 'beta', deltas=['20261102.1000']),
    ],
}


class ReleaseTest(unittest.TestCase):

  def test_new_version_is_date_dot_time(self):
    import time
    when = time.mktime((2026, 11, 3, 2, 15, 0, 0, 0, -1))
    self.assertEqual('20261103.0215', release.new_version(when))
    self.assertGreater(release.version_key('20261103.0215'),
                       release.version_key('20261102.2359'))

  def test_beta_users_get_stable_releases_too(self):
    self.assertEqual('20261102.1000',
                     release.latest(MANIFEST, 'stable', 'mac')['version'])
    self.assertEqual('20261103.0215',
                     release.latest(MANIFEST, 'beta', 'mac')['version'])
    newer_stable = {'releases': MANIFEST['releases'] +
                    [_release('20261104.0900', 'stable')]}
    self.assertEqual('20261104.0900',
                     release.latest(newer_stable, 'beta', 'mac')['version'])
    self.assertIsNone(release.latest(MANIFEST, 'beta', 'win'))

  def test_canary_users_get_beta_and_stable_releases_too(self):
    canary = {'releases': MANIFEST['releases'] +
              [_release('20261104.0900', 'canary')]}
    self.assertEqual('20261104.0900',
                     release.latest(canary, 'canary', 'mac')['version'])
    # Beta and stable never get it.
    self.assertEqual('20261103.0215',
                     release.latest(canary, 'beta', 'mac')['version'])
    self.assertEqual('20261102.1000',
                     release.latest(canary, 'stable', 'mac')['version'])
    # A newer beta or stable reaches canary users.
    newer = {'releases': canary['releases'] +
             [_release('20261105.0900', 'beta')]}
    self.assertEqual('20261105.0900',
                     release.latest(newer, 'canary', 'mac')['version'])

  def test_promotion_goes_one_channel_at_a_time(self):
    self.assertEqual('beta', release.promotion('canary'))
    self.assertEqual('stable', release.promotion('beta'))
    with self.assertRaises(release.ReleaseError):
      release.promotion('stable')
    self.assertTrue(release.gets('canary', 'stable'))
    self.assertFalse(release.gets('beta', 'canary'))

  def test_channel_manifest(self):
    stable = release.channel_manifest(MANIFEST, 'stable', 'https://u')
    self.assertEqual('stable', stable['channel'])
    self.assertEqual('https://u/mac/Compass-20261102.1000.dmg',
                     stable['mac']['url'])
    self.assertNotIn('win', stable)

  def test_appcast(self):
    feed = ET.fromstring(release.appcast(MANIFEST, 'https://u'))
    items = feed.findall('./channel/item')
    # Newest first.
    self.assertEqual(['20261103.0215', '20261102.1000'],
                     [i.find(SPARKLE + 'version').text for i in items])
    beta, stable = items
    self.assertEqual('beta', beta.find(SPARKLE + 'channel').text)
    self.assertIsNone(stable.find(SPARKLE + 'channel'))
    self.assertEqual('156.0.8078.48',
                     beta.find(SPARKLE + 'shortVersionString').text)
    enclosure = beta.find('enclosure')
    self.assertEqual('https://u/mac/Compass-20261103.0215.dmg',
                     enclosure.get('url'))
    self.assertEqual('sig20261103.0215',
                     enclosure.get(SPARKLE + 'edSignature'))
    delta = beta.find(SPARKLE + 'deltas').find('enclosure')
    self.assertEqual('20261102.1000', delta.get(SPARKLE + 'deltaFrom'))
    self.assertIsNone(stable.find(SPARKLE + 'deltas'))

  def test_appcast_tags_canary_releases(self):
    canary = {'releases': [_release('20261104.0900', 'canary')]}
    item = ET.fromstring(release.appcast(canary, 'https://u')).find(
        './channel/item')
    self.assertEqual('canary', item.find(SPARKLE + 'channel').text)

  def test_write_feeds(self):
    with tempfile.TemporaryDirectory() as tmp:
      site = Path(tmp)
      manifest = json.loads(json.dumps(MANIFEST))
      written = release.write_feeds(manifest, site)
      self.assertEqual(['releases.json', 'stable.json', 'beta.json',
                        'canary.json', 'appcast.xml'],
                       [p.name for p in written])
      # The feeds go up last, after the archives they name.
      self.assertEqual(written[-1], site / 'mac' / 'appcast.xml')
      self.assertEqual(manifest, release.load(site))

  def test_channel_manifest_has_windows_signature(self):
    manifest = {'releases': [_release('20261104.0900', 'stable', win=True)]}
    stable = release.channel_manifest(manifest, 'stable', 'https://u')
    self.assertEqual('https://u/win/CompassSetup-20261104.0900.exe',
                     stable['win']['url'])
    self.assertEqual('w', stable['win']['ed_signature'])

  def _add_android(self, manifest, version, tmp, channel='canary',
                   chromium='156.0.8078.48'):
    apk = Path(tmp) / ('Compass-%s-android-arm64.apk' % version)
    apk.write_bytes(b'PK apk')
    with mock.patch.object(release, 'ed_sign', return_value='edsig') as sign:
      added = release.add_android_release(
          manifest, apk, version, 1263070215, chromium, channel, 'def5678',
          Path('/tools'))
    sign.assert_called_once_with(Path('/tools/sign_update'), apk)
    return added

  def test_add_android_release_to_a_desktop_one(self):
    manifest = json.loads(json.dumps(MANIFEST))
    with tempfile.TemporaryDirectory() as tmp:
      added = self._add_android(manifest, '20261103.0215', tmp, 'stable')
      self.assertIs(added, release.find(manifest, '20261103.0215'))
      # The release keeps its channel and commit.
      self.assertEqual(('beta', 'abc1234'), (added['channel'], added['commit']))
      self.assertIn('mac', added)
      with self.assertRaises(release.ReleaseError):  # Twice.
        self._add_android(manifest, '20261103.0215', tmp)
    apk = added['android']
    self.assertEqual(6, apk['size'])
    self.assertEqual(release.github_url(
        '20261103.0215', 'Compass-20261103.0215-android-arm64.apk'),
                     apk['url'])
    beta = release.channel_manifest(manifest, 'beta')
    self.assertEqual({
        'version': '20261103.0215', 'version_code': 1263070215,
        'chromium': '156.0.8078.48', 'commit': 'abc1234',
        'date': '2026-11-03T01:15:00Z', 'url': apk['url'], 'size': 6,
        'sha256': apk['sha256'], 'ed_signature': 'edsig'}, beta['android'])
    self.assertNotIn('android', release.channel_manifest(manifest, 'stable'))

  def test_add_android_release_of_its_own(self):
    manifest = json.loads(json.dumps(MANIFEST))
    with tempfile.TemporaryDirectory() as tmp:
      added = self._add_android(manifest, '20261104.0900', tmp)
      with self.assertRaises(release.ReleaseError):
        self._add_android(manifest, 'dev', tmp)
      with self.assertRaises(release.ReleaseError):  # Another Chromium.
        self._add_android(manifest, '20261103.0215', tmp,
                          chromium='157.0.0.1')
    self.assertEqual(('canary', 'def5678'), (added['channel'], added['commit']))
    canary = release.channel_manifest(manifest, 'canary')
    self.assertEqual('20261104.0900', canary['android']['version'])
    # The desktop's newest releases stay the desktop's.
    self.assertEqual('20261103.0215', canary['mac']['version'])
    self.assertNotIn('20261104.0900', release.appcast(manifest))
    # Promoting moves the Android build with its release.
    release.find(manifest, '20261104.0900')['channel'] = 'stable'
    stable = release.channel_manifest(manifest, 'stable')
    self.assertEqual('20261104.0900', stable['android']['version'])
    self.assertEqual('20261102.1000', stable['mac']['version'])

  def test_add_win_release(self):
    signer = ROOT / 'third_party' / 'sparkle' / 'bin'
    key = release.KEY_FILE
    if not (signer / 'sign_update').is_file() or not key.is_file():
      self.skipTest('needs Sparkle and the release key')
    with tempfile.TemporaryDirectory() as tmp:
      site, installer = Path(tmp) / 'site', Path(tmp) / 'mini_installer.exe'
      installer.write_bytes(b'MZ installer')
      manifest = json.loads(json.dumps(MANIFEST))
      with self.assertRaises(release.ReleaseError):  # No build number.
        release.add_win_release(manifest, installer, '20261103.0215', '',
                                'beta', 'abc', signer, site)
      added = release.add_win_release(manifest, installer, '20261103.0215',
                                      '', 'beta', 'abc', signer, site,
                                      win_build=1)
      self.assertEqual(1, added['win']['build'])
      self.assertIs(added, release.find(manifest, '20261103.0215'))
      self.assertEqual('win/CompassSetup-20261103.0215.exe',
                       added['win']['file'])
      self.assertEqual(12, added['win']['size'])
      with self.assertRaises(release.ReleaseError):
        release.add_win_release(manifest, installer, '20261103.0215', '',
                                'beta', 'abc', signer, site, win_build=2)
      with self.assertRaises(release.ReleaseError):
        release.add_win_release(manifest, installer, '20261105.0100', '',
                                'beta', 'abc', signer, site, win_build=2)
      with self.assertRaises(release.ReleaseError):  # Not newer.
        release.add_win_release(manifest, installer, '20261102.1000', '',
                                'beta', 'abc', signer, site, win_build=1)

  def test_channel_manifest_offers_the_windowed_installer(self):
    r = _release('20261108.0900', 'beta', win=True, build=3)
    r['win']['installer'] = {
        'file': 'win/CompassInstaller-20261108.0900.exe',
        'url': release.github_url('20261108.0900',
                                  'CompassInstaller-20261108.0900.exe'),
        'size': 7, 'sha256': 'dd'}
    beta = release.channel_manifest({'releases': [r]}, 'beta', 'https://u')
    # The updater's file stays mini_installer.
    self.assertEqual('https://u/win/CompassSetup-20261108.0900.exe',
                     beta['win']['url'])
    self.assertEqual({
        'url': 'https://github.com/Compass-Browser/Compass/releases/download/'
               'v20261108.0900/CompassInstaller-20261108.0900.exe',
        'size': 7, 'sha256': 'dd'}, beta['win']['installer'])
    self.assertEqual(
        [release.SITE_DIR / 'win/CompassSetup-20261108.0900.exe',
         release.SITE_DIR / 'win/CompassInstaller-20261108.0900.exe'],
        release.win_release_files(r))
    # Releases without one are as before.
    old = _release('20261104.0900', 'stable', win=True)
    self.assertNotIn('installer', release.channel_manifest(
        {'releases': [old]}, 'stable', 'https://u')['win'])
    self.assertEqual([release.SITE_DIR / 'win/CompassSetup-20261104.0900.exe'],
                     release.win_release_files(old))

  def test_channel_manifest_offers_arm64(self):
    with_arm64 = _release('20261210.0900', 'canary', win=True, build=5)
    with_arm64['win']['arm64'] = {
        'file': 'win/CompassSetup-20261210.0900-arm64.exe',
        'url': release.github_url('20261210.0900',
                                  'CompassSetup-20261210.0900-arm64.exe'),
        'size': 6, 'sha256': 'aa', 'ed_signature': 'a'}
    # A newer release without arm64 (an x64-only build) doesn't take arm64
    # off the feed: arm64 Compass keeps the newest it has.
    x64_only = _release('20261211.0900', 'canary', win=True, build=6)
    canary = release.channel_manifest(
        {'releases': [with_arm64, x64_only]}, 'canary', 'https://u')
    self.assertEqual('20261211.0900', canary['win']['version'])
    self.assertEqual({
        'version': '20261210.0900', 'chromium': '156.0.8078.48',
        'commit': 'abc1234', 'date': '2026-11-03T01:15:00Z',
        'url': 'https://github.com/Compass-Browser/Compass/releases/download/'
               'v20261210.0900/CompassSetup-20261210.0900-arm64.exe',
        'size': 6, 'sha256': 'aa', 'ed_signature': 'a'}, canary['win-arm64'])
    self.assertEqual(
        [release.SITE_DIR / 'win/CompassSetup-20261210.0900.exe',
         release.SITE_DIR / 'win/CompassSetup-20261210.0900-arm64.exe'],
        release.win_release_files(with_arm64))
    # Channels get only the arm64 builds released to them.
    self.assertNotIn('win-arm64', release.channel_manifest(
        {'releases': [with_arm64]}, 'stable', 'https://u'))

  def test_add_win_release_with_arm64(self):
    with tempfile.TemporaryDirectory() as tmp, \
        mock.patch.object(release, 'ed_sign', return_value='sig'):
      site = Path(tmp) / 'site'
      installer = Path(tmp) / 'CompassSetup.exe'
      arm64 = Path(tmp) / 'CompassSetup-arm64.exe'
      installer.write_bytes(b'MZ x64')
      arm64.write_bytes(b'MZ arm64 build')
      manifest = json.loads(json.dumps(MANIFEST))
      added = release.add_win_release(manifest, installer, '20261210.0900',
                                      '156.0.8078.48', 'canary', 'abc',
                                      Path(tmp), site, win_build=1,
                                      arm64=arm64)
      self.assertEqual({
          'file': 'win/CompassSetup-20261210.0900-arm64.exe',
          'url': release.github_url('20261210.0900',
                                    'CompassSetup-20261210.0900-arm64.exe'),
          'size': 14, 'sha256': release.sha256(arm64),
          'ed_signature': 'sig'}, added['win']['arm64'])
      self.assertTrue((site / added['win']['arm64']['file']).is_file())

  def test_check_against_server(self):
    server = {'releases': [_release('20261102.1000', 'stable'),
                           _release('20261107.2010', 'beta', win=True,
                                    build=2)]}
    release.check_against_server(json.loads(json.dumps(server)), server)
    # A local copy with more (unpublished or newer) releases is fine.
    more = json.loads(json.dumps(server))
    more['releases'].append(_release('20261108.0016', 'beta'))
    release.check_against_server(more, server)
    # One that lacks a release, or a release's Windows installer, isn't.
    stale = {'releases': [_release('20261102.1000', 'stable'),
                          _release('20261107.2010', 'beta')]}
    with self.assertRaisesRegex(release.ReleaseError,
                                r'20261107\.2010 \(win\)'):
      release.check_against_server(stale, server)
    with self.assertRaisesRegex(release.ReleaseError, r'20261102\.1000'):
      release.check_against_server({'releases': []}, server)
    # Nor one that lacks its Android build.
    stale = json.loads(json.dumps(server))
    server['releases'][1]['android'] = {'file': 'android/x.apk'}
    with self.assertRaisesRegex(release.ReleaseError,
                                r'20261107\.2010 \(android\)'):
      release.check_against_server(stale, server)

  def test_win_installer_name(self):
    self.assertEqual('CompassInstaller-20261108.0900.exe',
                     release.win_installer_name('20261108.0900'))

  def test_next_win_build(self):
    self.assertEqual(1, release.next_win_build(MANIFEST))
    manifest = {'releases': [
        _release('20261104.0900', 'stable', win=True, build=4),
        _release('20261105.0900', 'beta', win=True, build=7),
        _release('20261106.0900', 'beta'),
    ]}
    self.assertEqual(8, release.next_win_build(manifest))
    # Installers published before the numbering count as 0.
    old = _release('20261103.0900', 'beta', win=True)
    del old['win']['build']
    self.assertEqual(1, release.next_win_build({'releases': [old]}))

  def test_parse_signature(self):
    sig, length = release.parse_signature(
        'sparkle:edSignature="abc+/=" length="1234"\n')
    self.assertEqual(('abc+/=', 1234), (sig, length))
    # What Sparkle 2.10's sign_update prints.
    sig, length = release.parse_signature(
        'sparkle:edSignature="MoU/zk==" sparkle:length="20"\n')
    self.assertEqual(('MoU/zk==', 20), (sig, length))
    with self.assertRaises(release.ReleaseError):
      release.parse_signature('nope')

  def test_find(self):
    self.assertEqual('beta', release.find(MANIFEST, '20261103.0215')['channel'])
    with self.assertRaises(release.ReleaseError):
      release.find(MANIFEST, '1')

  def test_release_files(self):
    files = release.release_files(MANIFEST['releases'][1])
    self.assertEqual(['Compass-20261103.0215.dmg',
                      'Compass-20261102.1000-20261103.0215.delta'],
                     [f.name for f in files])

  def test_parser(self):
    args = parser().parse_args(['release'])
    self.assertEqual(('publish', 'canary', 'release'),
                     (args.action, args.channel, args.config))
    args = parser().parse_args(['release', 'promote', '20261103.0215'])
    self.assertEqual(('promote', '20261103.0215', None),
                     (args.action, args.version, args.to))
    args = parser().parse_args(['release', '--channel', 'beta'])
    self.assertEqual('beta', args.channel)
    args = parser().parse_args(['release', 'promote', '1', '--to', 'stable'])
    self.assertEqual('stable', args.to)

  def test_set_gn_arg_replaces(self):
    with tempfile.TemporaryDirectory() as tmp:
      args = Path(tmp) / 'args.gn'
      args.write_text('import("//x.gn")\ncompass_version = "1"\n')
      set_gn_arg(args, 'compass_version', '20261103.0215')
      self.assertEqual('import("//x.gn")\ncompass_version = "20261103.0215"\n',
                       args.read_text())


class WinBuildTest(unittest.TestCase):

  VERSION = 'MAJOR=156\nMINOR=0\nBUILD=8078\nPATCH=48\n'

  def test_gn_arg_and_win_build(self):
    with tempfile.TemporaryDirectory() as tmp:
      args = Path(tmp) / 'args.gn'
      self.assertEqual(0, win_build(args))
      args.write_text('import("//x.gn")\n')
      self.assertEqual(0, win_build(args))
      set_gn_arg(args, 'compass_win_build', 5, raw=True)
      set_gn_arg(args, 'compass_enable_win_updater', 'true', raw=True)
      set_gn_arg(args, 'compass_version', '20261107.1200')
      self.assertEqual('import("//x.gn")\ncompass_win_build = 5\n'
                       'compass_enable_win_updater = true\n'
                       'compass_version = "20261107.1200"\n',
                       args.read_text())
      self.assertEqual(5, win_build(args))
      self.assertEqual('20261107.1200', gn_arg(args, 'compass_version'))
      self.assertIsNone(gn_arg(args, 'compass_win'))

  def test_sync_chrome_version(self):
    with tempfile.TemporaryDirectory() as tmp:
      src = Path(tmp)
      (src / 'chrome').mkdir()
      version = src / 'chrome' / 'VERSION'
      version.write_text(self.VERSION)
      self.assertFalse(sync_chrome_version(src, 0))
      self.assertTrue(sync_chrome_version(src, 3))
      self.assertEqual(self.VERSION.replace('MINOR=0', 'MINOR=3'),
                       version.read_text())
      self.assertEqual('156.0.8078.48', upstream_chromium_version(src))
      self.assertFalse(sync_chrome_version(src, 3))
      self.assertTrue(sync_chrome_version(src, 0))  # A dev build again.
      self.assertEqual(self.VERSION, version.read_text())

  def test_sync_mojom_salt(self):
    with tempfile.TemporaryDirectory() as tmp:
      src = Path(tmp)
      (src / 'chrome').mkdir()
      (src / 'chrome' / 'VERSION').write_text(self.VERSION)
      (src / 'compass' / 'build').mkdir(parents=True)
      out = src / 'out' / 'Release-win-x64'
      out.mkdir(parents=True)
      args = out / 'args.gn'
      args.write_text('import("//compass/config/args/release.gn")\n')
      sync_mojom_salt(src, out, 0)  # Dev builds keep upstream's salt.
      self.assertIsNone(gn_arg(args, 'mojom_message_id_salt_path'))
      sync_chrome_version(src, 3)
      sync_mojom_salt(src, out, 3)
      self.assertEqual('//compass/build/mojom_message_id_salt',
                       gn_arg(args, 'mojom_message_id_salt_path'))
      salt = src / 'compass' / 'build' / 'mojom_message_id_salt'
      self.assertEqual('chromium 156.0.8078.48\n', salt.read_text())
      # The next release changes neither, so nothing regenerates.
      before = (args.stat().st_mtime_ns, salt.stat().st_mtime_ns)
      sync_chrome_version(src, 4)
      sync_mojom_salt(src, out, 4)
      self.assertEqual(before,
                       (args.stat().st_mtime_ns, salt.stat().st_mtime_ns))

  def test_win_build_info(self):
    with tempfile.TemporaryDirectory() as tmp:
      setup = Path(tmp) / 'CompassSetup-20261107.1200.exe'
      self.assertEqual({}, win_build_info(setup))
      setup.with_suffix('.json').write_text(json.dumps({'win_build': 2}))
      self.assertEqual({'win_build': 2}, win_build_info(setup))

  def test_parser(self):
    args = parser().parse_args(['release', 'build-win', '--win-build', '3'])
    self.assertEqual(('build-win', 3), (args.action, args.win_build))


class SparkleTest(unittest.TestCase):

  def test_prune_keeps_the_code(self):
    with tempfile.TemporaryDirectory() as tmp:
      fw = Path(tmp) / 'Sparkle.framework'
      b = fw / 'Versions' / 'B'
      for d in ('Headers', 'XPCServices/Installer.xpc', 'Updater.app',
                'Resources'):
        (b / d).mkdir(parents=True)
      (b / 'Autoupdate').write_text('x')
      (fw / 'Versions' / 'Current').symlink_to('B')
      (fw / 'Headers').symlink_to('Versions/Current/Headers')
      (fw / 'XPCServices').symlink_to('Versions/Current/XPCServices')
      (fw / 'Autoupdate').symlink_to('Versions/Current/Autoupdate')
      sparkle.prune(fw)
      self.assertEqual(['Autoupdate', 'Resources', 'Updater.app'],
                       sorted(p.name for p in b.iterdir()))
      self.assertEqual(['Autoupdate', 'Versions'],
                       sorted(p.name for p in fw.iterdir()))


def _load_stamp():
  path = ROOT / 'browser' / 'updates' / 'stamp_app_plist.py'
  spec = importlib.util.spec_from_file_location('stamp_app_plist', path)
  module = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(module)
  return module


class StampAppPlistTest(unittest.TestCase):

  def test_dev_build_keeps_upstream_version(self):
    stamp = _load_stamp()
    plist = stamp.stamp({'CFBundleVersion': '8078.48'}, '', '', '')
    self.assertEqual({'CFBundleVersion': '8078.48'}, plist)

  def test_release_build(self):
    stamp = _load_stamp()
    plist = stamp.stamp({'CFBundleVersion': '8078.48',
                         'CFBundleShortVersionString': '156.0.8078.48'},
                        '20261103.0215', 'https://u/mac/appcast.xml', 'KEY')
    self.assertEqual('20261103.0215', plist['CFBundleVersion'])
    self.assertEqual('20261103.0215', plist['CompassVersion'])
    self.assertEqual('156.0.8078.48', plist['CFBundleShortVersionString'])
    self.assertEqual('https://u/mac/appcast.xml', plist['SUFeedURL'])
    self.assertEqual('KEY', plist['SUPublicEDKey'])
    self.assertTrue(plist['SUAutomaticallyUpdate'])
    self.assertFalse(plist['SUEnableSystemProfiling'])

  def test_rejects_bad_input(self):
    stamp = _load_stamp()
    with self.assertRaises(ValueError):
      stamp.stamp({}, '2026-11-03', '', '')
    with self.assertRaises(ValueError):
      stamp.stamp({}, '', 'https://u', '')

  def test_main_round_trip(self):
    stamp = _load_stamp()
    with tempfile.TemporaryDirectory() as tmp:
      src, out = Path(tmp) / 'in.plist', Path(tmp) / 'out.plist'
      src.write_bytes(plistlib.dumps({'CFBundleVersion': '1.2'}))
      self.assertEqual(0, stamp.main(['--input', str(src), '--output',
                                      str(out), '--version=3.4']))
      self.assertEqual('3.4', plistlib.loads(out.read_bytes())
                       ['CFBundleVersion'])


def _on_github(r):
  """|r| as published since archives moved to GitHub releases."""
  r = json.loads(json.dumps(r))
  for archive in [r['mac'], *r['mac']['deltas'], r.get('win')]:
    if archive:
      archive['url'] = release.github_url(r['version'], archive['file'])
  return r


class GitHubReleaseTest(unittest.TestCase):

  MIXED = {'releases': [
      _release('20261102.1000', 'stable', win=True),
      _on_github(_release('20261103.0215', 'beta', deltas=['20261102.1000'],
                          win=True)),
  ]}
  DOWNLOADS = 'https://github.com/Compass-Browser/Compass/releases/download/'

  def test_github_url(self):
    self.assertEqual(self.DOWNLOADS + 'v20261103.0215/Compass-20261103.0215.dmg',
                     release.github_url('20261103.0215',
                                        'mac/Compass-20261103.0215.dmg'))

  def test_feeds_mix_server_and_github_archives(self):
    stable = release.channel_manifest(self.MIXED, 'stable', 'https://u')
    beta = release.channel_manifest(self.MIXED, 'beta', 'https://u')
    # Released before the move: still on the update server.
    self.assertEqual('https://u/win/CompassSetup-20261102.1000.exe',
                     stable['win']['url'])
    self.assertEqual(
        self.DOWNLOADS + 'v20261103.0215/CompassSetup-20261103.0215.exe',
        beta['win']['url'])
    feed = ET.fromstring(release.appcast(self.MIXED, 'https://u'))
    new, old = feed.findall('./channel/item')
    self.assertEqual(self.DOWNLOADS + 'v20261103.0215/Compass-20261103.0215.dmg',
                     new.find('enclosure').get('url'))
    self.assertEqual(
        self.DOWNLOADS + 'v20261103.0215/Compass-20261102.1000-20261103.0215.delta',
        new.find(SPARKLE + 'deltas').find('enclosure').get('url'))
    self.assertEqual('https://u/mac/Compass-20261102.1000.dmg',
                     old.find('enclosure').get('url'))

  def test_release_args(self):
    beta = dict(_release('20261103.0215', 'beta'), notes='Faster tabs.')
    args = release.github_release_args(beta, 'f' * 40)
    self.assertEqual(['release', 'create', 'v20261103.0215', '--title',
                      'Compass 20261103.0215'], args[:5])
    self.assertIn('Faster tabs.', args[args.index('--notes') + 1])
    self.assertIn('--prerelease', args)
    self.assertEqual('f' * 40, args[args.index('--target') + 1])
    stable = release.github_release_args(_release('20261102.1000', 'stable'),
                                         None)
    self.assertIn('--latest', stable)
    self.assertNotIn('--prerelease', stable)
    self.assertNotIn('--target', stable)
    canary = release.github_release_args(_release('20261104.0900', 'canary'),
                                         None)
    self.assertIn('--prerelease', canary)
    self.assertNotIn('--latest', canary)

  def _gh_calls(self, fn, existing_release=False, has_commit=True):
    calls = []

    def fake_run(cmd, **kwargs):
      calls.append(cmd)
      code = 0
      if cmd[:3] == ['gh', 'release', 'view']:
        code = 0 if existing_release else 1
      stdout = ''
      if cmd[:2] == ['gh', 'api']:
        code = 0 if has_commit else 1
        # GitHub answers with the full hash, also for a short one.
        stdout = 'c' * 40 + '\n' if has_commit else ''
      return mock.Mock(returncode=code, stdout=stdout)

    with mock.patch.object(release.subprocess, 'run', side_effect=fake_run):
      fn()
    return calls

  def test_publish_creates_the_release_then_uploads(self):
    r = self.MIXED['releases'][1]
    calls = self._gh_calls(
        lambda: release.publish_assets(r, [Path('/s/a.dmg')], 'c' * 40))
    self.assertEqual(['view', 'api', 'create', 'upload'],
                     [c[1] if c[1] != 'release' else c[2] for c in calls])
    self.assertIn('c' * 40, calls[2])
    self.assertEqual(['gh', 'release', 'upload', 'v20261103.0215', '--clobber',
                      str(Path('/s/a.dmg')), '--repo',
                      'Compass-Browser/Compass'], calls[3])

  def test_a_short_commit_targets_its_full_hash(self):
    r = self.MIXED['releases'][1]
    calls = self._gh_calls(
        lambda: release.publish_assets(r, [Path('/s/a.dmg')], 'ccccccc'))
    create = calls[2]
    self.assertEqual(create[create.index('--target') + 1], 'c' * 40)

  def test_publish_to_an_existing_release_only_uploads(self):
    r = self.MIXED['releases'][1]
    calls = self._gh_calls(
        lambda: release.publish_assets(r, [Path('/s/x.exe')], 'c' * 40),
        existing_release=True)
    self.assertEqual(['view', 'upload'], [c[2] for c in calls])

  def test_commit_not_on_github_tags_the_default_branch(self):
    r = self.MIXED['releases'][1]
    calls = self._gh_calls(
        lambda: release.publish_assets(r, [Path('/s/a.dmg')], 'c' * 40),
        has_commit=False)
    create = [c for c in calls if c[1:3] == ['release', 'create']][0]
    self.assertNotIn('--target', create)

  def test_promote(self):
    promoted = dict(self.MIXED['releases'][1], channel='stable')
    calls = self._gh_calls(lambda: release.promote_on_github(promoted))
    self.assertEqual(['gh', 'release', 'edit', 'v20261103.0215',
                      '--prerelease=false', '--latest', '--repo',
                      'Compass-Browser/Compass'], calls[0])
    android = {'version': '20261104.0900', 'channel': 'stable',
               'android': {'url': 'https://github.com/x.apk'}}
    self.assertEqual('v20261104.0900', self._gh_calls(
        lambda: release.promote_on_github(android))[0][3])
    # Released before the move: nothing on GitHub to promote.
    self.assertEqual([], self._gh_calls(
        lambda: release.promote_on_github(self.MIXED['releases'][0])))
    # Canary to beta: still a prerelease, nothing to change.
    to_beta = dict(self.MIXED['releases'][1], channel='beta')
    self.assertEqual([], self._gh_calls(
        lambda: release.promote_on_github(to_beta)))


class UploadTargetTest(unittest.TestCase):

  def _target(self, text):
    with tempfile.TemporaryDirectory() as d:
      config = Path(d) / 'upload.json'
      if text is not None:
        config.write_text(text)
      return release.upload_target(config)

  def test_host_port_and_key(self):
    host, ssh = self._target(
        '{"host": "u@example.org", "port": 2222, "key": "/k/deploy"}')
    self.assertEqual('u@example.org', host)
    self.assertEqual('ssh -p 2222 -i %s -o IdentityAgent=none '
                     '-o IdentitiesOnly=yes' % Path('/k/deploy'), ssh)

  def test_defaults(self):
    self.assertEqual(('u@example.org', 'ssh -p 22'),
                     self._target('{"host": "u@example.org"}'))

  def test_missing_or_bad_config(self):
    for text in (None, 'not json', '{}', '{"host": ""}'):
      with self.assertRaises(release.ReleaseError):
        self._target(text)


class MacJoinsReleaseTest(unittest.TestCase):
  """A Mac build published after Windows/Linux made the release joins it."""

  def add(self, manifest, chromium='157.0.8103.51'):
    from unittest import mock
    info = {'CompassVersion': '20261121.1035', 'SUFeedURL': 'x',
            'CFBundleShortVersionString': chromium,
            'LSMinimumSystemVersion': '12.0'}
    with tempfile.TemporaryDirectory() as d:
      dmg = Path(d) / 'Compass.dmg'
      dmg.write_bytes(b'dmg')
      with mock.patch.object(release, 'MountedApp') as mounted, \
          mock.patch.object(release, 'app_info', return_value=info), \
          mock.patch.object(release, 'ed_sign', return_value='sig'), \
          mock.patch.object(release, 'make_deltas', return_value=[]):
        mounted.return_value.__enter__.return_value = Path(d)
        return release.add_mac_release(manifest, dmg, 'canary', 'abc',
                                       Path(d), site=Path(d) / 'site')

  def windows_first(self):
    return {'releases': [{'version': '20261121.1035', 'channel': 'canary',
                          'commit': 'abc', 'chromium': '157.0.8103.51',
                          'date': 'd', 'notes': '',
                          'win': {'file': 'win/CompassSetup-20261121.1035.exe'}}]}

  def test_joins_the_windows_release(self):
    manifest = self.windows_first()
    added = self.add(manifest)
    self.assertEqual(len(manifest['releases']), 1)
    self.assertIs(added, manifest['releases'][0])
    self.assertIn('win', added)
    self.assertEqual(added['mac']['file'], 'mac/Compass-20261121.1035.dmg')
    self.assertEqual([p.name for p in release.mac_release_files(added)],
                     ['Compass-20261121.1035.dmg'])

  def test_refuses_a_second_mac_build(self):
    manifest = self.windows_first()
    self.add(manifest)
    with self.assertRaisesRegex(release.ReleaseError, 'Mac build already'):
      self.add(manifest)

  def test_refuses_another_chromium(self):
    with self.assertRaisesRegex(release.ReleaseError, 'is Chromium'):
      self.add(self.windows_first(), chromium='158.0.1.0')


if __name__ == '__main__':
  unittest.main()
