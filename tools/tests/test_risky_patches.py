# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Tests for tools/risky_patches.py, with made-up changes."""

import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import risky_patches

# A patch as `compass patches export` writes it.
PATCH = '''diff --git a/{0} b/{0}
index 1111111111..2222222222 100644
--- a/{0}
+++ b/{0}
@@ -10,3 +10,4 @@ void F() {{
   {1}
+  {2}
   After();
'''


def categorize(files):
  return risky_patches.categorize(files, target_of=lambda path: 'x.cc')


class CategorizeTest(unittest.TestCase):

  def patch(self, target, context='Before();', added='Compass();'):
    text = PATCH.format(target, context, added)
    return {'patches/%s.patch' % target.replace('/', '-'): text.split('\n')}

  def test_by_the_patched_file(self):
    for target, category in (
        ('sandbox/policy/mac/renderer.sb', 'Sandbox'),
        ('content/common/frame.mojom', 'IPC (mojom)'),
        ('chrome/browser/chrome_browser_interface_binders.cc', 'IPC (mojom)'),
        ('components/permissions/permission_manager.cc', 'Permissions'),
        ('services/network/public/cpp/content_security_policy/csp_source.cc',
         'CSP'),
        ('content/browser/renderer_host/navigation_request.cc', 'Navigation'),
        ('net/cert/cert_verify_proc.cc', 'Network and certificates'),
        ('chrome/common/extensions/api/_permission_features.json',
         'Extension privileges')):
      with self.subTest(target=target):
        self.assertIn(category, categorize(self.patch(target)))

  def test_by_the_changed_line(self):
    found = categorize(self.patch(
        'third_party/blink/a.cc', added='x("script-src \'unsafe-eval\'");'))
    self.assertEqual(found, {'CSP': ['patches/third_party-blink-a.cc.patch']})

  def test_the_context_of_a_patch_does_not_count(self):
    self.assertEqual(categorize(self.patch(
        'chrome/browser/a.cc',
        context='ContentSettingsType::GEOLOCATION')), {})

  def test_a_patch_that_only_moved(self):
    self.assertEqual(categorize({
        'patches/sandbox-policy-a.cc.patch': [
            'index 1..2 100644', 'index 1..3 100644',
            '@@ -10,3 +10,4 @@', '@@ -11,3 +11,4 @@',
            '   Upstream();', '   UpstreamRenamed();']}), {})

  def test_a_removed_line_counts(self):
    lines = ['-  NavigationThrottle::Add();']
    self.assertEqual(
        categorize({'patches/a.cc.patch': ['+' + lines[0]]}),
        {'Navigation': ['patches/a.cc.patch']})

  def test_our_own_files(self):
    self.assertEqual(
        categorize({'ios/App/Compass.entitlements': ['<key>x</key>'],
                    'browser/a.cc': ['  bad_message::ReceivedBadMessage(1);'],
                    'browser/b.cc': ['  int x;']}),
        {'Permissions': ['ios/App/Compass.entitlements'],
         'IPC (mojom)': ['browser/a.cc']})

  def test_comments_tests_docs_and_third_party_are_left_out(self):
    line = ['  NavigationThrottle x;']
    self.assertEqual(categorize({
        'browser/a.cc': ['  // Not a NavigationThrottle.'],
        'browser/a_unittest.cc': line, 'browser/a_browsertest.cc': line,
        'docs/design/a.md': line, 'tools/tests/test_a.py': line,
        'third_party/bergamot/a.cc': line}), {})

  def test_no_category_is_unreachable(self):
    self.assertEqual(len({c for c, _, _ in risky_patches.RULES}), 7)


class PublicOutputTest(unittest.TestCase):

  def test_says_the_file_and_not_the_change(self):
    text = risky_patches.summary(categorize(
        {'browser/a.cc': ['  kNoSandbox;  // SECRET']}))
    self.assertIn('| Sandbox | `browser/a.cc` |', text)
    self.assertNotIn('SECRET', text)
    self.assertNotIn('kNoSandbox', text)

  def test_a_file_name_is_not_markup_or_a_command(self):
    text = risky_patches.summary(
        {'Sandbox': ['a`|<img src=x>\n::error::x/sandbox/b.cc']})
    row = text.split('\n')[-1]
    self.assertTrue(row.startswith('| Sandbox | `a?img src=x?'), row)
    self.assertNotIn('::', row)
    self.assertEqual(row.count('`'), 2)


class GitTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name)
    self.addCleanup(os.chdir, os.getcwd())
    os.chdir(self.root)
    self.git('init', '-q', '-b', 'main')
    self.base = self.commit('browser/a.cc', 'int a;\n')

  def git(self, *args):
    return subprocess.run(
        ('git', '-c', 'user.name=t', '-c', 'user.email=t@example.com',
         '-c', 'commit.gpgsign=false', '-c', 'core.autocrlf=false') + args,
        check=True, capture_output=True, text=True).stdout.strip()

  def commit(self, path, text):
    file = self.root / path
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(text.encode())
    self.git('add', '-A')
    self.git('commit', '-q', '-m', 'x')
    return self.git('rev-parse', 'HEAD')

  def run_main(self, *args, env=None):
    out, err = io.StringIO(), io.StringIO()
    with mock.patch.dict(os.environ, env or {}, clear=False), \
        contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
      if not env:
        os.environ.pop('GITHUB_ACTIONS', None)
        os.environ.pop('GITHUB_STEP_SUMMARY', None)
      code = risky_patches.main(list(args))
    return code, out.getvalue(), err.getvalue()

  def test_a_real_range(self):
    self.commit('patches/net-cert-a.cc.patch',
                PATCH.format('net/cert/a.cc', 'B();', 'C();'))
    head = self.commit('browser/a.cc', 'int a;\nBrowserURLHandler h;\n')
    code, out, _ = self.run_main(self.base, head)
    self.assertEqual(code, 0)
    self.assertIn('| Network and certificates | `patches/net-cert-a.cc.patch`',
                  out)
    self.assertIn('| Navigation | `browser/a.cc` |', out)

  def test_a_removed_patch(self):
    before = self.commit('patches/net-cert-a.cc.patch',
                         PATCH.format('net/cert/a.cc', 'B();', 'C();'))
    self.git('rm', '-q', 'patches/net-cert-a.cc.patch')
    self.git('commit', '-q', '-m', 'x')
    code, out, _ = self.run_main(before, 'HEAD')
    self.assertEqual(code, 0)
    self.assertIn('Network and certificates', out)

  def test_what_the_base_did_meanwhile_is_not_ours(self):
    self.git('switch', '-q', '-c', 'mine')
    mine = self.commit('browser/b.cc', 'int b;\n')
    self.git('switch', '-q', 'main')
    base = self.commit('browser/a.cc', 'BrowserURLHandler h;\n')
    code, out, _ = self.run_main(base, mine)
    self.assertEqual(code, 0)
    self.assertIn('No change to sandbox', out)

  def test_a_new_branch_starts_at_main(self):
    self.git('update-ref', 'refs/remotes/origin/main', self.base)
    head = self.commit('browser/a.cc', 'BrowserURLHandler h;\n')
    code, out, _ = self.run_main('0' * 40, head)
    self.assertEqual(code, 0)
    self.assertIn('Navigation', out)

  def test_in_actions(self):
    head = self.commit('browser/a.cc', 'BrowserURLHandler h;\n')
    summary = self.root / 'summary.md'
    code, out, _ = self.run_main(
        self.base, head,
        env={'GITHUB_ACTIONS': 'true', 'GITHUB_STEP_SUMMARY': str(summary)})
    self.assertEqual(code, 0)
    self.assertIn('::warning title=Security review::This change touches: '
                  'Navigation.', out)
    self.assertIn('| Navigation |', summary.read_text())

  def test_an_unknown_commit_is_an_error(self):
    code, out, err = self.run_main('f' * 40, 'HEAD')
    self.assertEqual((code, out), (2, ''))
    self.assertIn('failed', err)

  def test_an_option_is_not_a_commit(self):
    self.assertEqual(self.run_main('--output=x', 'HEAD')[0], 2)


if __name__ == '__main__':
  unittest.main()
