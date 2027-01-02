# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import sys
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from compass_tool import symbols  # noqa: E402
from compass_tool.cli import parser  # noqa: E402
from compass_tool.process import CommandError  # noqa: E402


def _release(version, channel):
  return {'version': version, 'channel': channel,
          'mac': {'file': 'Compass-%s.dmg' % version}}


class SelectTest(unittest.TestCase):

  def test_only_what_ships(self):
    names = ['Compass Framework.dSYM', 'Compass Helper (GPU).dSYM',
             'compass_unittests.dSYM', 'mksnapshot.dSYM',
             'libEGL.dylib.dSYM', 'Compass.app', 'args.gn']
    shipped = ['Compass Framework', 'Compass Helper (GPU)', 'libEGL.dylib',
               'Info.plist']
    self.assertEqual(symbols.select(names, '.dSYM', shipped),
                     ['Compass Framework.dSYM', 'Compass Helper (GPU).dSYM',
                      'libEGL.dylib.dSYM'])

  def test_windows_pdbs(self):
    names = ['chrome.dll.pdb', 'compass.exe.pdb', 'protoc.exe.pdb',
             'compass_unittests.exe.pdb', 'chrome.dll']
    self.assertEqual(symbols.select(names, '.pdb', symbols.WIN_SHIPPED),
                     ['chrome.dll.pdb', 'compass.exe.pdb'])


class ArchiveTest(unittest.TestCase):

  def test_packs_shipped_dsyms_per_cpu(self):
    with tempfile.TemporaryDirectory() as tmp:
      tmp = Path(tmp)
      out = tmp / 'out'
      app = out / 'Compass.app' / 'Contents' / 'Frameworks'
      app.mkdir(parents=True)
      (app / 'Compass Framework').write_text('binary')
      dwarf = symbols.dsym_dwarf(out / 'Compass Framework.dSYM')
      dwarf.parent.mkdir(parents=True)
      dwarf.write_text('dwarf')
      (out / 'mksnapshot.dSYM').mkdir()
      shipped = {'arm64': symbols.bundle_files(out / 'Compass.app')}
      made = symbols.archive('20261114.1035', {'arm64': out}, '.dSYM',
                             shipped, tmp / 'symbols')
      self.assertEqual(made,
                       [tmp / 'symbols' / '20261114.1035' / 'arm64.tar.gz'])
      with tarfile.open(made[0]) as tar:
        self.assertIn('Compass Framework.dSYM/Contents/Resources/DWARF/'
                      'Compass Framework', tar.getnames())
        self.assertFalse(any(n.startswith('mksnapshot') for n in
                             tar.getnames()))

  def test_ios_keeps_every_dsym_and_the_newest_builds(self):
    with tempfile.TemporaryDirectory() as tmp:
      root = Path(tmp) / 'symbols'
      dsyms = Path(tmp) / 'dSYMs'
      (dsyms / 'Compass.app.dSYM').mkdir(parents=True)
      (dsyms / 'Widgets.appex.dSYM').mkdir()
      for minute in range(symbols.IOS_KEEP + 1):
        (root / 'ios' / ('20261101.10%02d' % minute)).mkdir(parents=True)
      # dwarfdump is only on Macs.
      def dwarfdump(cmd, *args, **kwargs):
        return subprocess.CompletedProcess(
            cmd, 0, stdout='UUID: 0123 (arm64) %s/%s\n' % (
                cmd[-1].parent, cmd[-1].name))
      with mock.patch.object(symbols, 'run', dwarfdump):
        path = symbols.archive_ios('20261222.2245', dsyms, root)
      self.assertEqual(path,
                       root / 'ios' / '20261222.2245' / 'arm64.tar.gz')
      with tarfile.open(path) as tar:
        self.assertIn('Widgets.appex.dSYM', tar.getnames())
      self.assertEqual((path.parent / 'uuids.txt').read_text(),
                       'UUID: 0123 (arm64) Compass.app.dSYM\n'
                       'UUID: 0123 (arm64) Widgets.appex.dSYM\n')
      self.assertFalse((root / 'ios' / '20261101.1000').exists())
      self.assertEqual(len(list((root / 'ios').iterdir())), symbols.IOS_KEEP)

  def test_nothing_to_keep_is_an_error(self):
    with tempfile.TemporaryDirectory() as tmp:
      with self.assertRaises(CommandError):
        symbols.archive('20261114.1035', {'x64': Path(tmp)}, '.pdb',
                        {'x64': symbols.WIN_SHIPPED}, Path(tmp) / 'symbols')

  def test_rejects_a_path_for_a_version(self):
    with self.assertRaises(CommandError):
      symbols.version_dir('../site')


class PruneTest(unittest.TestCase):

  MANIFEST = {'releases': [
      _release('20261101.0100', 'canary'),
      _release('20261102.0100', 'stable'),
      _release('20261103.0100', 'canary'),
      _release('20261104.0100', 'beta'),
      _release('20261105.0100', 'canary'),
      _release('20261106.0100', 'canary'),
  ]}

  def test_keeps_what_the_channels_offer(self):
    versions = ['2026110%d.0100' % n for n in range(1, 7)]
    self.assertEqual(
        symbols.to_prune(versions, self.MANIFEST),
        ['20261101.0100', '20261103.0100', '20261105.0100'])

  def test_one_version_on_every_channel(self):
    manifest = {'releases': [_release('20261101.0100', 'canary'),
                             _release('20261102.0100', 'stable')]}
    self.assertEqual(
        symbols.to_prune(['20261101.0100', '20261102.0100'], manifest),
        ['20261101.0100'])

  def test_keeps_each_platforms_newest(self):
    # Windows' canary isn't out yet: its users still get the earlier one.
    manifest = {'releases': [
        {'version': '20261101.0100', 'channel': 'canary', 'win': {}},
        {'version': '20261102.0100', 'channel': 'canary',
         'win': {'file': 'a.exe', 'arm64': {'file': 'b.exe'}}},
        {'version': '20261103.0100', 'channel': 'canary',
         'win': {'file': 'a.exe'}},
        _release('20261104.0100', 'canary'),
    ]}
    versions = ['2026110%d.0100' % n for n in range(1, 5)]
    self.assertEqual(symbols.to_prune(versions, manifest), ['20261101.0100'])

  def test_keeps_what_was_not_released(self):
    # Older or newer: a build not published yet, such as an urgent fix.
    versions = ['20261101.0100', '20261103.1200', '20261107.0100']
    self.assertEqual(symbols.to_prune(versions, self.MANIFEST),
                     ['20261101.0100'])

  def test_another_manifest_removes_nothing(self):
    # As a test's would against the real folder.
    for releases in ([], [_release('20270113.1700', 'stable')]):
      self.assertEqual(
          symbols.to_prune(['20261101.0100', '20261106.0100'],
                           {'releases': releases}), [])

  def test_prune_removes_folders(self):
    with tempfile.TemporaryDirectory() as tmp:
      root = Path(tmp)
      for v in ('20261101.0100', '20261102.0100', '20261106.0100'):
        (root / v).mkdir()
      (root / 'ios' / '20261101.0100').mkdir(parents=True)
      before = sorted(root.iterdir())
      self.assertEqual(symbols.prune(self.MANIFEST, root=root, dry_run=True),
                       ['20261101.0100'])
      self.assertEqual(sorted(root.iterdir()), before)
      self.assertEqual(symbols.prune(self.MANIFEST, root=root),
                       ['20261101.0100'])
      self.assertEqual(sorted(p.name for p in root.iterdir()),
                       ['20261102.0100', '20261106.0100', 'ios'])
      self.assertTrue((root / 'ios' / '20261101.0100').is_dir())


class SymbolicateTest(unittest.TestCase):

  def test_offsets(self):
    self.assertEqual(symbols.parse_offset('0x65a6ca8'), 0x65a6ca8)
    self.assertEqual(symbols.parse_offset('100'), 100)
    with self.assertRaises(CommandError):
      symbols.parse_offset('frame')

  def test_atos_command(self):
    dwarf = symbols.dsym_dwarf(Path('/s/Compass Framework.dSYM'))
    self.assertEqual(dwarf, Path('/s/Compass Framework.dSYM/Contents/'
                                 'Resources/DWARF/Compass Framework'))
    self.assertEqual(
        symbols.atos_command(dwarf, 'arm64', [0x10, 0x65a6ca8], load=0x1000),
        ['atos', '-arch', 'arm64', '-o', str(dwarf), '-l', '0x1000', '-i',
         '0x1010', '0x65a7ca8'])

  def test_missing_version(self):
    with tempfile.TemporaryDirectory() as tmp:
      with self.assertRaises(CommandError):
        symbols.symbolicate('20261114.1035', ['0x10'], root=Path(tmp))

  def test_command_line(self):
    args = parser().parse_args(['release', 'symbolicate', '20261114.1035',
                                '0x65a6ca8', '0x65a7878', '--cpu', 'x64'])
    self.assertEqual(args.action, 'symbolicate')
    self.assertEqual(args.version, '20261114.1035')
    self.assertEqual(args.offsets, ['0x65a6ca8', '0x65a7878'])
    self.assertEqual(args.cpu, 'x64')
    self.assertEqual(args.binary, 'Compass Framework')


if __name__ == '__main__':
  unittest.main()
