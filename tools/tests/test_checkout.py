# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from compass_tool import checkout  # noqa: E402
from compass_tool.layout import Layout  # noqa: E402

# Local repositories as submodules need file:// allowed.
GIT_ENV = {
    'GIT_CONFIG_COUNT': '1',
    'GIT_CONFIG_KEY_0': 'protocol.file.allow',
    'GIT_CONFIG_VALUE_0': 'always',
    'GIT_AUTHOR_NAME': 'Test',
    'GIT_AUTHOR_EMAIL': 'test@example.com',
    'GIT_COMMITTER_NAME': 'Test',
    'GIT_COMMITTER_EMAIL': 'test@example.com',
}


def git(cwd, *args):
  subprocess.run(['git', *args], cwd=cwd, check=True, capture_output=True)


class OutOfSyncTest(unittest.TestCase):
  """What a trial of an update leaves is noticed before a release build."""

  A, B = 'a' * 40, 'b' * 40

  def setUp(self):
    patcher = mock.patch.dict(os.environ, GIT_ENV)
    patcher.start()
    self.addCleanup(patcher.stop)
    tmp = tempfile.TemporaryDirectory()
    self.addCleanup(tmp.cleanup)
    root = Path(tmp.name)
    self.layout = Layout(root / 'compass', root / 'chromium', False)
    (self.layout.root / 'config').mkdir(parents=True)
    self.layout.version_file.write_text('1.2.3.4\n')
    self.layout.src.mkdir(parents=True)
    git(self.layout.src, 'init', '-q')
    (self.layout.src / 'DEPS').write_text('deps')
    git(self.layout.src, 'add', 'DEPS')
    git(self.layout.src, 'commit', '-qm', 'one')
    git(self.layout.src, 'tag', '1.2.3.4')

  def out_of_sync(self, v8=A):
    pinned = ['src: https://x/src.git', 'src/v8: https://x/v8.git@' + self.A,
              'src/gn: https://y/gn@version:1', 'src/data: gs://b/data']
    actual = ['src: https://x/src.git@' + self.B,
              'src/v8: https://x/v8.git@' + v8,
              'src/gn: https://y/p/gn/+/xyz', 'src/data: gs://b/data']

    def revinfo(cmd, cwd, **kwargs):
      lines = actual if '-a' in cmd else pinned
      return subprocess.CompletedProcess(cmd, 0, '\n'.join(lines) + '\n', '')

    with mock.patch.object(checkout, 'run', revinfo):
      return checkout.out_of_sync(self.layout)

  def test_in_sync(self):
    self.assertEqual([], self.out_of_sync())

  def test_nested_checkout_elsewhere(self):
    self.assertEqual(['src/v8 isn\'t at ' + self.A],
                     self.out_of_sync(v8=self.B))

  def test_changed_deps(self):
    (self.layout.src / 'DEPS').write_text('newer')
    self.assertEqual(['src/DEPS has changes'], self.out_of_sync())

  def test_src_on_another_version(self):
    git(self.layout.src, 'commit', '-qm', 'two', '--allow-empty')
    self.assertEqual(['src isn\'t on Chromium 1.2.3.4'], self.out_of_sync())
    self.layout.version_file.write_text('1.2.3.5\n')
    self.assertEqual(['src isn\'t on Chromium 1.2.3.5'], self.out_of_sync())


class EnsureSubmodulesTest(unittest.TestCase):

  def setUp(self):
    patcher = mock.patch.dict(os.environ, GIT_ENV)
    patcher.start()
    self.addCleanup(patcher.stop)
    self.dir = Path(tempfile.mkdtemp())
    self.addCleanup(shutil.rmtree, self.dir, ignore_errors=True)
    # A Compass UI repository, and a Compass that has it as a submodule.
    ui = self.dir / 'ui'
    (ui / 'tokens').mkdir(parents=True)
    (ui / 'tokens' / 'tokens.json').write_text('{}')
    git(ui, 'init', '-q', '-b', 'main')
    git(ui, 'add', '-A')
    git(ui, 'commit', '-q', '-m', 'tokens')
    self.ui = ui
    compass = self.dir / 'compass'
    compass.mkdir()
    git(compass, 'init', '-q', '-b', 'main')
    git(compass, 'submodule', 'add', '-q', str(ui), 'third_party/compass_ui')
    git(compass, 'commit', '-q', '-m', 'submodule')
    # A clone without its submodules, as CI's or a farm machine's.
    git(self.dir, 'clone', '-q', str(compass), 'clone')
    self.clone = self.dir / 'clone'
    self.marker = self.clone / 'third_party/compass_ui/tokens/tokens.json'

  def ensure(self):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
      checkout.ensure_submodules(self.clone)
    return out.getvalue()

  def test_checks_out_a_missing_submodule(self):
    self.assertFalse(self.marker.exists())
    self.ensure()
    self.assertTrue(self.marker.exists())

  def test_leaves_a_checked_out_one_alone(self):
    self.ensure()
    self.marker.write_text('{"edited": true}')
    self.assertEqual(self.ensure(), '')
    self.assertEqual(self.marker.read_text(), '{"edited": true}')

  def test_warns_when_not_at_the_pinned_commit(self):
    self.ensure()
    sub = self.clone / 'third_party/compass_ui'
    (sub / 'tokens' / 'tokens.json').write_text('{"radius": {}}')
    git(sub, 'commit', '-q', '-am', 'newer')
    self.assertIn("isn't at the commit Compass pins", self.ensure())


if __name__ == '__main__':
  unittest.main()
