# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from compass_tool import patch_tests  # noqa: E402

REPO = Path(__file__).resolve().parents[2]


class PatchTestsTest(unittest.TestCase):

  def setUp(self):
    self.tmp = tempfile.TemporaryDirectory()
    self.root = Path(self.tmp.name)
    self.write('patches/chrome-browser-BUILD.gn.patch', '')
    self.write('patches/chrome-browser-ui-browser.cc.patch', '')
    self.write('patches/v8/src-api-api.cc.patch', '')
    self.write('chromium_src/README.md', '')
    self.write('chromium_src/chrome/browser/foo.cc', '')
    self.write('browser/spaces/space_unittest.cc', '''
TEST(SpaceTest, Adds) {}
TEST_F(SpaceFixtureTest,
       WrapsLines) {}
''')
    self.write('browser/ui/spaces_browsertest.cc', '''
IN_PROC_BROWSER_TEST_F(SpacesBrowserTest, PRE_Persists) {}
IN_PROC_BROWSER_TEST_F(SpacesBrowserTest, Persists) {}
IN_PROC_BROWSER_TEST_F(SpacesBrowserTest, Switches) {}
''')
    self.write('ios/x_unittest.cc', 'TEST(IosTest, Ignored) {}\n')
    self.write('third_party/y_unittest.cc', 'TEST(ThirdTest, Ignored) {}\n')
    self.write('.claude/worktrees/a/z_unittest.cc', 'TEST(Wt, Ignored) {}\n')

  def tearDown(self):
    self.tmp.cleanup()

  def write(self, path, text):
    path = self.root / path
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)

  def write_map(self, entries):
    self.write('patches/tests.json', json.dumps(entries))

  def full_map(self, **changes):
    entries = {
        'patches/chrome-browser-BUILD.gn.patch': 'build',
        'patches/chrome-browser-ui-browser.cc.patch': {
            'tests': ['SpacesBrowserTest.*', 'SpaceTest.Adds']},
        'patches/v8/src-api-api.cc.patch': {'manual': 'Open a page.'},
        'chromium_src/chrome/browser/foo.cc': {'gap': 'Test foo.'},
    }
    entries.update(changes)
    return entries

  def test_targets_are_patches_and_overrides(self):
    self.assertEqual(patch_tests.targets(self.root), {
        'patches/chrome-browser-BUILD.gn.patch',
        'patches/chrome-browser-ui-browser.cc.patch',
        'patches/v8/src-api-api.cc.patch',
        'chromium_src/chrome/browser/foo.cc',
    })

  def test_index_finds_compass_tests_and_their_binary(self):
    self.assertEqual(patch_tests.test_index(self.root), {
        'SpaceTest.Adds': 'compass_unittests',
        'SpaceFixtureTest.WrapsLines': 'compass_unittests',
        'SpacesBrowserTest.Persists': 'compass_browsertests',
        'SpacesBrowserTest.Switches': 'compass_browsertests',
    })

  def test_complete_map_has_no_problems(self):
    self.write_map(self.full_map())
    self.assertEqual(patch_tests.problems(self.root), [])

  def test_missing_and_stale_entries(self):
    entries = self.full_map()
    del entries['patches/v8/src-api-api.cc.patch']
    entries['patches/gone.patch'] = 'build'
    self.write_map(entries)
    problems = '\n'.join(patch_tests.problems(self.root))
    self.assertIn('patches/v8/src-api-api.cc.patch: no entry', problems)
    self.assertIn('patches/gone.patch: in patches/tests.json, but there is '
                  'no such patch', problems)

  def test_bad_entries(self):
    for bad in ('tests', {'tests': []}, {'manual': ''},
                {'gap': 'x', 'manual': 'y'}, {'later': 'x'}, ['build']):
      self.write_map(self.full_map(
          **{'patches/chrome-browser-BUILD.gn.patch': bad}))
      self.assertEqual(len(patch_tests.problems(self.root)), 1, bad)

  def test_tests_must_exist(self):
    self.write_map(self.full_map(**{
        'patches/chrome-browser-BUILD.gn.patch': {
            'tests': ['SpaceTest.Removes', 'SpacesBrowserTest.PRE_Persists',
                      'compass_unittests:SpaceTest.Adds',
                      'unit_tests:UpstreamTest.*']}}))
    self.assertEqual(patch_tests.problems(self.root), [
        'patches/chrome-browser-BUILD.gn.patch: no test matches '
        'SpaceTest.Removes',
        'patches/chrome-browser-BUILD.gn.patch: no test matches '
        'SpacesBrowserTest.PRE_Persists',
        'patches/chrome-browser-BUILD.gn.patch: '
        'compass_unittests:SpaceTest.Adds needs no prefix',
    ])

  def test_filters_by_binary(self):
    self.write_map(self.full_map(**{
        'patches/chrome-browser-BUILD.gn.patch': {
            'tests': ['Space*', 'unit_tests:UpstreamTest.*']}}))
    self.assertEqual(patch_tests.filters(self.root), {
        'compass_browsertests': ['Space*', 'SpacesBrowserTest.*'],
        'compass_unittests': ['Space*', 'SpaceTest.Adds'],
        'unit_tests': ['UpstreamTest.*'],
    })

  def test_by_kind(self):
    self.write_map(self.full_map())
    self.assertEqual(patch_tests.by_kind(self.root, 'gap'),
                     {'chromium_src/chrome/browser/foo.cc': 'Test foo.'})
    self.assertEqual(patch_tests.by_kind(self.root, 'build'),
                     {'patches/chrome-browser-BUILD.gn.patch': ''})


class RepositoryMapTest(unittest.TestCase):
  """Every patch and override in the repository says what proves it."""

  def test_patches_tests_json_is_complete(self):
    problems = patch_tests.problems(REPO)
    self.assertEqual(problems, [], '\n'.join(
        problems + ['Add each patch or override to patches/tests.json; '
                    'see patches/README.md.']))


if __name__ == '__main__':
  unittest.main()
