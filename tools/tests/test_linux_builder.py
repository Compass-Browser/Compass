# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compass_tool import linux_builder  # noqa: E402
from compass_tool.cli import parser  # noqa: E402
from compass_tool.process import CommandError  # noqa: E402
from test_flatpak_remote import make_image  # noqa: E402

VERSION = '20261224.2000'
REF = 'app/io.github.Compass_Browser.Compass/x86_64/'


def make_packages(folder: Path, version=VERSION, channel='canary',
                  commit='abc1234', branch=None) -> None:
  """What `compass package --flatpak` leaves in the out dir, in small."""
  folder.mkdir(parents=True, exist_ok=True)
  base = 'Compass-%s-linux-x64' % version
  (folder / (base + '.tar.xz')).write_bytes(b'tarball')
  (folder / (base + '.flatpak')).write_bytes(b'bundle')
  image = make_image(folder, ref=REF + (branch or channel))
  image.rename(folder / (base + '.oci'))
  (folder / (base + '.json')).write_text(json.dumps({
      'version': version, 'channel': channel, 'commit': commit}))


class TempDirTest(unittest.TestCase):

  def setUp(self):
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    self.root = Path(tmp.name).resolve()


class ConfigTest(TempDirTest):

  def load(self, text):
    config = self.root / 'linux-builder.json'
    if text is not None:
      config.write_text(text)
    return linux_builder.load(config)

  def test_missing_or_bad(self):
    for text in (None, 'not json', '{}', '{"host": "h"}',
                 '{"host": "", "repository": "/r"}'):
      with self.assertRaises(CommandError):
        self.load(text)

  def test_shell(self):
    builder = self.load('{"host": "u@h", "repository": "/r"}')
    self.assertEqual(['u@h', 'bash'], linux_builder.ssh(builder)[-2:])
    builder['shell'] = 'docker exec -i c bash'
    self.assertEqual(['u@h', 'docker exec -i c bash'],
                     linux_builder.ssh(builder)[-2:])


class ScriptTest(unittest.TestCase):

  def script(self, **more):
    return linux_builder.start_script(
        dict({'host': 'h', 'repository': '/w/compass'}, **more), VERSION,
        'beta', 'main')

  def test_the_steps_of_a_linux_release(self):
    script = self.script(jobs=18)
    self.assertIn('git rev-parse --quiet --verify origin/main^{commit}',
                  script)
    self.assertIn('tools/compass gen portable --cpu x64\n', script)
    self.assertIn('tools/compass package -c portable --cpu x64 --build '
                  '--flatpak \\\n  --channel beta --version %s -j 18\n' %
                  VERSION, script)

  def test_lock_and_jobs_are_optional(self):
    self.assertNotIn('flock', self.script())
    self.assertNotIn(' -j ', self.script())
    self.assertIn('flock -n -o -E 75 "/w/lock" bash',
                  self.script(lock='/w/lock'))

  def test_what_it_runs_parses(self):
    args = parser().parse_args(
        ['package', '-c', 'portable', '--cpu', 'x64', '--build', '--flatpak',
         '--channel', 'beta', '--version', VERSION, '-j', '18'])
    self.assertEqual('x64', args.cpu)
    args = parser().parse_args(['release', 'build-linux', VERSION])
    self.assertEqual(('canary', 'main'), (args.channel, args.ref))


class CheckTest(TempDirTest):

  def check(self, channel='canary', **packages):
    make_packages(self.root, **packages)
    return linux_builder.check(self.root, VERSION, channel)

  def test_complete(self):
    self.assertEqual('Compass-%s-linux-x64.tar.xz' % VERSION,
                     self.check().name)

  def test_another_channel(self):
    with self.assertRaisesRegex(CommandError, 'canary'):
      self.check(channel='stable')

  def test_flatpak_for_another_branch(self):
    with self.assertRaisesRegex(CommandError, 'oci holds'):
      self.check(branch='stable')

  def test_uncommitted_changes(self):
    with self.assertRaisesRegex(CommandError, 'uncommitted'):
      self.check(commit='abc1234-dirty')

  def test_missing_file(self):
    make_packages(self.root)
    (self.root / ('Compass-%s-linux-x64.flatpak' % VERSION)).unlink()
    with self.assertRaisesRegex(CommandError, 'sent no'):
      linux_builder.check(self.root, VERSION, 'canary')

  def test_corrupt_layer(self):
    make_packages(self.root)
    for blob in self.root.glob('*.oci/blobs/sha256/*'):
      if blob.read_bytes() == b'layer bytes':
        blob.write_bytes(b'other bytes')
    with self.assertRaisesRegex(CommandError, 'digest'):
      linux_builder.check(self.root, VERSION, 'canary')


class DestinationTest(TempDirTest):

  def test_promoted_build_keeps_the_first(self):
    first = self.root / ('linux-' + VERSION)
    self.assertEqual(first, linux_builder.destination(VERSION, 'beta',
                                                      self.root))
    make_packages(first, channel='beta')
    self.assertEqual(first, linux_builder.destination(VERSION, 'beta',
                                                      self.root))
    self.assertEqual(
        self.root / ('linux-%s-stable' % VERSION),
        linux_builder.destination(VERSION, 'stable', self.root))


@unittest.skipUnless(sys.platform.startswith('linux') and
                     shutil.which('setsid') and shutil.which('flock'),
                     'runs the builder\'s script, which is for Linux')
class BuildTest(TempDirTest):
  """The whole way, with this machine as the builder and a stand-in for
  tools/compass."""

  COMPASS = '''\
#!/bin/sh
case $1 in
  info) echo "chromium dir:     %(chromium)s" ;;
  gen) mkdir -p "%(out)s" ;;
  package) echo building; %(package)s ;;
esac
'''

  def setUp(self):
    super().setUp()
    self.chromium = self.root / 'chromium'
    self.out = self.chromium / 'src' / 'out' / 'Portable-x64'
    self.origin = self.root / 'origin'
    (self.origin / 'tools').mkdir(parents=True)
    self.made = self.root / 'made'
    make_packages(self.made)
    self.set_compass('cp -r "%s"/. "%s"' % (self.made, self.out))
    self.git(self.root, 'clone', '-q', str(self.origin), 'compass')
    self.config = self.root / 'linux-builder.json'
    self.config.write_text(json.dumps({
        'host': 'here', 'repository': str(self.root / 'compass'),
        'lock': str(self.root / 'lock')}))
    # The shell, without the ssh.
    patcher = mock.patch.object(linux_builder, 'ssh', lambda _: ['bash'])
    patcher.start()
    self.addCleanup(patcher.stop)

  def git(self, cwd, *args):
    subprocess.run(['git', '-c', 'user.name=T', '-c', 'user.email=t@example.com',
                    *args], cwd=cwd, check=True, capture_output=True)

  def set_compass(self, package):
    if not (self.origin / '.git').exists():
      self.git(self.origin, 'init', '-q', '-b', 'main')
    compass = self.origin / 'tools' / 'compass'
    compass.write_text(self.COMPASS % {
        'chromium': self.chromium, 'out': self.out, 'package': package})
    compass.chmod(0o755)
    self.git(self.origin, 'add', '-A')
    self.git(self.origin, 'commit', '-qm', package[:20])

  def build(self):
    with redirect_stdout(StringIO()):
      return linux_builder.build(VERSION, 'canary', 'main', self.config,
                                 self.root / 'builds')

  def test_builds_and_brings_the_packages(self):
    tarball = self.build()
    self.assertEqual(self.root / 'builds' / ('linux-' + VERSION),
                     tarball.parent)
    self.assertEqual(b'tarball', tarball.read_bytes())
    self.assertEqual([tarball.parent.name],
                     os.listdir(self.root / 'builds'))
    # Again, for instance after a lost connection.
    self.assertEqual(tarball, self.build())

  def test_failure(self):
    self.set_compass('exit 3')
    with self.assertRaisesRegex(CommandError, r'failed \(3\)'):
      self.build()
    self.assertFalse((self.root / 'builds').exists())

  def test_uncommitted_changes_on_the_builder(self):
    self.build()
    (self.root / 'compass' / 'new').write_text('')
    with self.assertRaisesRegex(CommandError, 'failed'):
      self.build()

  def test_checkout_in_use(self):
    import fcntl
    with open(self.root / 'lock', 'w') as lock:
      fcntl.flock(lock, fcntl.LOCK_EX)
      with self.assertRaisesRegex(CommandError, 'something else'):
        self.build()


if __name__ == '__main__':
  unittest.main()
