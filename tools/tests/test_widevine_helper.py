# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import json
import re
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import widevine_helper as helper


class WidevineHelperTest(unittest.TestCase):

  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.dir = Path(folder.name)

  def test_package(self):
    ecs = self.dir / 'ecs.zip'
    with zipfile.ZipFile(ecs, 'w') as archive:
      archive.writestr('electron.exe', b'program')
      archive.writestr('resources/default_app.asar', b'')
      archive.writestr('locales/en-US.pak', b'')
      archive.writestr('locales/it.pak', b'')
    run = mock.Mock()
    out = self.dir / 'out'
    program = helper.package(out, 'c.ico', ecs, 'rcedit.exe', run=run)
    self.assertEqual(program.read_bytes(), b'program')
    self.assertFalse((out / 'electron.exe').exists())
    self.assertEqual(
        sorted(p.name for p in (out / 'resources/app').iterdir()),
        sorted(helper.APP_FILES))
    self.assertEqual([p.name for p in (out / 'locales').iterdir()],
                     ['en-US.pak'])
    command = run.call_args.args[0]
    self.assertEqual(command[:4],
                     ['rcedit.exe', str(program), '--set-icon', 'c.ico'])
    at = command.index('FileDescription')
    self.assertEqual(command[at - 1:at + 2],
                     ['--set-version-string', 'FileDescription', 'Compass'])
    with self.assertRaises(SystemExit):
      helper.package(out, 'c.ico', ecs, 'rcedit.exe', run=run)

  def test_pack(self):
    folder = self.dir / 'folder'
    (folder / 'resources').mkdir(parents=True)
    (folder / 'resources/a').write_bytes(b'a')
    (folder / helper.PROGRAM).write_bytes(b'program')
    pin = self.dir / 'pin.json'
    pin.write_text('{"version": "3", "min_version": "2"}')
    with self.assertRaises(SystemExit):
      helper.pack(folder, self.dir / 'unsigned.zip', pin)
    (folder / (helper.PROGRAM + '.sig')).write_bytes(b'signature')
    helper.pack(folder, self.dir / '1.zip', pin)
    values = json.loads(pin.read_text())
    self.assertEqual(values['version'], '3')
    self.assertEqual(values['min_version'], '2')
    self.assertTrue(values['url'].endswith('/3-win-x64.zip'))
    self.assertEqual(values['sha256'], helper.sha256(self.dir / '1.zip'))
    with zipfile.ZipFile(self.dir / '1.zip') as archive:
      self.assertIn('resources/a', archive.namelist())
      self.assertEqual(archive.read(helper.PROGRAM), b'program')
    helper.pack(folder, self.dir / '2.zip', pin)
    self.assertEqual(json.loads(pin.read_text()), values)

  def test_sign(self):
    folder = self.dir / 'folder'
    folder.mkdir()
    signed = []
    environ = {'COMPASS_WIN_SIGN_DLIB': 'd', 'COMPASS_WIN_SIGN_METADATA': 'm'}
    run = lambda *args: signed.append(args)
    with self.assertRaises(SystemExit):
      helper.sign(folder, {}, run)
    helper.sign(folder, environ, run)
    self.assertEqual(signed, [(str(folder), 'd', 'm')])
    # The Windows signature would break the VMP one.
    (folder / (helper.PROGRAM + '.sig')).write_bytes(b'signature')
    with self.assertRaises(SystemExit):
      helper.sign(folder, environ, run)
    self.assertEqual(len(signed), 1)

  def test_refuses_another_file(self):
    url = 'https://example.com/tool.exe'
    digest = '0' * 64
    path = self.dir / f'{digest[:16]}-tool.exe'
    path.write_bytes(b'something else')
    with self.assertRaises(SystemExit):
      helper.fetch(url, digest, self.dir)
    self.assertFalse(path.exists())

  def test_every_file_the_app_uses_is_packaged(self):
    main = (helper.APP / 'main.js').read_text(encoding='utf-8')
    served = re.findall(r"^  '/([\w.]+)': '", main, re.M)
    self.assertEqual(len(served), 2)
    start = json.loads((helper.APP / 'package.json').read_text())['main']
    for name in [*served, 'preload.js', start]:
      self.assertIn(name, helper.APP_FILES)


if __name__ == '__main__':
  unittest.main()
