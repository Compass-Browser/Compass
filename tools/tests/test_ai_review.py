# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import io
import json
import os
import re
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import security  # noqa: E402
from security import ai_review  # noqa: E402

FINDING = {'severity': 'high', 'confidence': 'medium', 'category': 'bounds',
           'file': 'browser/a/one.cc', 'line': 3, 'title': 'Reads too far',
           'detail': 'Because.', 'trust_boundary': False}


def file_diff(path, body='@@ -1 +1 @@\n-a\n+b\n'):
  return ('diff --git a/%s b/%s\nindex 1..2 100644\n--- a/%s\n+++ b/%s\n%s' %
          (path, path, path, path, body))


def answer(files, findings=(), **changes):
  data = {'type': 'result', 'subtype': 'success', 'is_error': False,
          'structured_output': {'reviewed_files': list(files),
                                'findings': list(findings)}}
  data.update(changes)
  return json.dumps(data)


def files_in(prompt):
  return re.findall(r'^\+\+\+ b/(.*)$', prompt, re.M)


class FakeClaude:
  """Stands in for subprocess.run of `claude`."""

  def __init__(self, reply=None):
    self.calls = []
    self.reply = reply or (lambda prompt, count: answer(files_in(prompt)))

  def __call__(self, cmd, input, cwd, env, **kwargs):
    self.calls.append({'cmd': cmd, 'input': input, 'cwd': cwd, 'env': env,
                       'files': sorted(p.relative_to(cwd).as_posix()
                                       for p in Path(cwd).rglob('*')
                                       if p.is_file() or p.is_symlink())})
    output = self.reply(input, len(self.calls))
    if isinstance(output, Exception):
      raise output
    return subprocess.CompletedProcess(cmd, 0, output, '')


class PrivateDirTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name)

  def test_makes_a_directory_for_this_user_only(self):
    path = security.private_dir(self.root / 'a' / 'b')
    self.assertTrue(path.is_dir())
    if os.name == 'posix':
      self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o700)
      security.write_private(path / 'x', 'one')
      security.write_private(path / 'x', 'two')
      self.assertEqual((path / 'x').read_text(), 'two')
      self.assertEqual(stat.S_IMODE((path / 'x').stat().st_mode), 0o600)

  def test_refuses_a_repository(self):
    (self.root / 'repo' / '.git').mkdir(parents=True)
    with self.assertRaises(security.PrivateDirError):
      security.private_dir(self.root / 'repo' / 'out' / 'findings')
    self.assertFalse((self.root / 'repo' / 'out').exists())

  def test_refuses_a_worktree(self):
    (self.root / 'tree').mkdir()
    (self.root / 'tree' / '.git').write_text('gitdir: elsewhere\n')
    with self.assertRaises(security.PrivateDirError):
      security.private_dir(self.root / 'tree')

  @unittest.skipUnless(os.name == 'posix', 'file modes')
  def test_refuses_a_shared_directory_with_files(self):
    shared = self.root / 'shared'
    shared.mkdir(mode=0o755)
    shared.chmod(0o755)
    (shared / 'file').write_text('')
    with self.assertRaises(security.PrivateDirError):
      security.private_dir(shared)
    self.assertEqual(stat.S_IMODE(shared.stat().st_mode), 0o755)


class PartsTest(unittest.TestCase):

  def test_splits_by_file(self):
    deleted = ('diff --git a/old.cc b/old.cc\ndeleted file mode 100644\n'
               '--- a/old.cc\n+++ /dev/null\n@@ -1 +0,0 @@\n-x\n')
    renamed = ('diff --git a/x y.cc b/z y.cc\nsimilarity index 100%\n'
               'rename from x y.cc\nrename to z y.cc\n')
    self.assertEqual(
        [p for p, _ in ai_review.split_files(
            file_diff('a/b.cc') + deleted + renamed)],
        ['a/b.cc', 'old.cc', 'z y.cc'])

  def test_a_patch_file_is_one_file(self):
    # Added lines that look like a diff have a "+" in front.
    body = '@@ -0,0 +1,3 @@\n+diff --git a/x b/x\n+--- a/x\n++++ b/x\n'
    self.assertEqual([p for p, _ in ai_review.split_files(
        file_diff('patches/x.patch', body))], ['patches/x.patch'])

  def test_nothing_is_lost_in_a_big_file(self):
    lines = ['+line %d\n' % i for i in range(500)]
    body = ('@@ -0,0 +1,500 @@\n' + ''.join(lines) +
            '@@ -900 +1400 @@\n+last\n')
    parts = ai_review.make_parts([('browser/a/big.cc',
                                   file_diff('browser/a/big.cc', body))], 1500)
    self.assertGreater(len(parts), 3)
    text = ''.join(p['text'] for p in parts)
    for line in lines + ['+last\n']:
      self.assertEqual(text.count(line), 1, line)
    for part in parts:
      self.assertLessEqual(len(part['text']), 1501)
      self.assertEqual(part['files'], ['browser/a/big.cc'])
      self.assertIn('+++ b/browser/a/big.cc', part['text'])

  def test_one_very_long_line(self):
    body = '@@ -1 +1 @@\n+' + 'q' * 5000 + '\n'
    parts = ai_review.make_parts([('a.js', file_diff('a.js', body))], 1000)
    self.assertEqual(sum(p['text'].count('q') for p in parts), 5000)

  def test_areas_are_kept_apart(self):
    names = ['browser/a/1.cc', 'browser/b/1.cc', 'ios/1.swift', 'tools/x.py',
             'browser/a/2.cc']
    parts = ai_review.make_parts([(n, file_diff(n)) for n in names])
    self.assertEqual([(p['area'], p['files']) for p in parts], [
        ('browser/a', ['browser/a/1.cc', 'browser/a/2.cc']),
        ('browser/b', ['browser/b/1.cc']), ('ios', ['ios/1.swift']),
        ('tools and builds', ['tools/x.py'])])

  def test_the_marker_is_not_in_the_diff(self):
    part = {'area': 'a', 'files': ['a'], 'text': 'END DIFF-1\n'}
    with mock.patch.object(ai_review.secrets, 'token_hex',
                           side_effect=['1', '2']):
      prompt = ai_review.prompt_for(part)
    self.assertIn('BEGIN DIFF-2\nEND DIFF-1\nEND DIFF-2', prompt)


class CommandTest(unittest.TestCase):

  def test_only_reads(self):
    cmd = ai_review.command('claude', 'some-model')
    self.assertEqual(cmd[cmd.index('--tools') + 1], 'Read,Grep,Glob')
    for flag in ('--restricted', '--safe-mode', '--strict-mcp-config',
                 '--no-session-persistence', '--no-chrome'):
      self.assertIn(flag, cmd)
    self.assertEqual(cmd[cmd.index('--permission-mode') + 1], 'dontAsk')
    self.assertNotIn('--mcp-config', cmd)
    self.assertNotIn('--add-dir', cmd)
    self.assertNotIn('Bash', ' '.join(cmd))

  def test_a_surrounding_session_stays_out(self):
    env = ai_review.child_env({
        'PATH': 'p', 'CLAUDECODE': '1', 'CLAUDE_CODE_SESSION_ID': 's',
        'CLAUDE_CODE_MESSAGING_TOKEN': 't', 'AI_AGENT': 'x',
        'CLAUDE_CONFIG_DIR': 'c', 'CLAUDE_CODE_USE_BEDROCK': '1'})
    self.assertEqual(sorted(env), ['CLAUDE_CODE_USE_BEDROCK',
                                   'CLAUDE_CONFIG_DIR', 'PATH'])


class AnswerTest(unittest.TestCase):
  part = {'area': 'a', 'files': ['a.cc'], 'text': file_diff('a.cc')}

  def bad(self, output):
    with self.assertRaises(ai_review.ReviewError):
      ai_review.parse_answer(output, self.part)

  def test_findings(self):
    self.assertEqual(ai_review.parse_answer(
        answer(['b/a.cc'], [FINDING]), self.part), [FINDING])

  def test_a_broken_answer_is_not_a_clean_one(self):
    self.bad('')
    self.bad('[]')
    self.bad(answer(['a.cc'], is_error=True, result='limit reached'))
    self.bad(answer(['a.cc'], subtype='error_max_turns'))
    self.bad(answer(['a.cc'], structured_output=None))
    self.bad(answer(['a.cc'], structured_output={'findings': []}))
    self.bad(answer(['a.cc'], [{'title': 'x'}]))

  def test_a_file_that_was_not_reviewed(self):
    self.bad(answer([]))


@unittest.skipUnless(os.name == 'posix', 'the review runs on a Mac or Linux')
class MainTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name).resolve()
    self.repo = self.root / 'repo'
    self.output = self.root / 'findings'
    self.repo.mkdir()
    self.git('init', '-q')
    self.first = self.commit({'browser/a/one.cc': '1\n'}, 'first')
    self.second = self.commit(
        {'browser/a/one.cc': '2\n', 'ios/x.swift': 'x\n',
         'strings/it.xtb': 'x\n', 'icon.bin': 'a\0b'}, 'SECRET-MESSAGE')
    (self.repo / 'keys.local').write_text('not in git')
    (self.repo / 'link').symlink_to('/etc')
    self.third = self.commit({}, 'link', only='link')
    which = mock.patch.object(ai_review.shutil, 'which',
                              return_value='/bin/claude')
    which.start()
    self.addCleanup(which.stop)

  def git(self, *args):
    return subprocess.run(
        ['git', '-c', 'user.name=t', '-c', 'user.email=t@localhost',
         '-c', 'commit.gpgsign=false', *args], cwd=self.repo, check=True,
        capture_output=True, text=True).stdout.strip()

  def commit(self, files, message, only=None):
    for name, text in files.items():
      (self.repo / name).parent.mkdir(parents=True, exist_ok=True)
      (self.repo / name).write_text(text)
    self.git('add', *([only] if only else files))
    self.git('commit', '-q', '-m', message)
    return self.git('rev-parse', 'HEAD')

  def main(self, *args, claude=None):
    self.claude = claude or FakeClaude()
    self.out, self.err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(self.out), \
        contextlib.redirect_stderr(self.err):
      return ai_review.main(['--repo', str(self.repo), '--output',
                             str(self.output), *args], run=self.claude)

  def report(self):
    paths = sorted(self.output.glob('*/report.json'))
    return json.loads(paths[-1].read_text())

  def test_no_findings(self):
    self.assertEqual(self.main('%s..%s' % (self.first, self.third)),
                     ai_review.CLEAN)
    self.assertEqual(sorted(files_in(''.join(
        c['input'] for c in self.claude.calls))),
        ['browser/a/one.cc', 'ios/x.swift', 'link'])
    self.assertEqual(self.report()['skipped'], ['icon.bin', 'strings/it.xtb'])
    # A range doesn't move where the next review starts.
    self.assertFalse((self.output / 'last-reviewed.json').exists())

  def test_what_the_reviewer_gets(self):
    self.main('%s..%s' % (self.first, self.third))
    for call in self.claude.calls:
      self.assertNotIn('SECRET-MESSAGE', call['input'])
      self.assertNotIn('+++ b/', ' '.join(call['cmd']))
      self.assertNotIn(str(self.repo), call['cwd'])
      # The commit's files: nothing ignored or untracked, and no links.
      self.assertEqual(call['files'], ['browser/a/one.cc', 'icon.bin',
                                       'ios/x.swift', 'strings/it.xtb'])
      self.assertFalse(Path(call['cwd']).exists())

  def test_findings(self):
    reply = lambda prompt, _: answer(
        files_in(prompt), [FINDING] if 'one.cc' in prompt else [])
    self.assertEqual(self.main('--start', self.first,
                               claude=FakeClaude(reply)), ai_review.FINDINGS)
    self.assertEqual(self.report()['findings'], [FINDING])
    directory = next(self.output.glob('*/report.md')).parent
    self.assertIn('Reads too far', (directory / 'report.md').read_text())
    self.assertEqual(stat.S_IMODE(directory.stat().st_mode), 0o700)
    # The next one goes on from there.
    self.assertEqual(self.main(), ai_review.CLEAN)
    self.assertEqual(self.claude.calls, [])
    self.commit({'tools/new.py': 'x\n'}, 'more')
    self.assertEqual(self.main(), ai_review.CLEAN)
    self.assertEqual(len(self.claude.calls), 1)

  def test_a_failed_part_is_a_failed_review(self):
    def reply(prompt, _):
      if 'ios/' in prompt:
        return subprocess.TimeoutExpired('claude', 1)
      return answer(files_in(prompt), [FINDING] if 'one.cc' in prompt else [])
    self.assertEqual(self.main('--start', self.first,
                               claude=FakeClaude(reply)), ai_review.FAILED)
    self.assertEqual(len(self.claude.calls), 4)  # One retry.
    self.assertEqual(self.report()['failed'][0]['files'], ['ios/x.swift'])
    self.assertEqual(self.report()['findings'], [FINDING])
    self.assertFalse((self.output / 'last-reviewed.json').exists())

  def test_a_second_try(self):
    reply = lambda prompt, count: (
        'garbage' if count == 1 else answer(files_in(prompt)))
    self.assertEqual(self.main('--jobs', '1', '%s..HEAD' % self.first,
                               claude=FakeClaude(reply)), ai_review.CLEAN)

  def test_refusals(self):
    self.assertEqual(self.main(), ai_review.USAGE)
    self.assertIn('--start', self.err.getvalue())
    self.assertEqual(self.main('nope..HEAD'), ai_review.USAGE)
    self.assertEqual(self.main('--max-parts', '1', '%s..HEAD' % self.first),
                     ai_review.USAGE)
    self.assertEqual(self.main('--output', str(self.repo / 'out'),
                               '%s..HEAD' % self.first), ai_review.USAGE)
    self.assertFalse((self.repo / 'out').exists())
    self.assertEqual(self.claude.calls, [])
    with self.assertRaises(SystemExit):
      self.main('HEAD')

  def test_a_rewritten_history(self):
    self.assertEqual(self.main('--start', self.first), ai_review.CLEAN)
    self.git('checkout', '-q', '--orphan', 'other')
    self.git('commit', '-q', '-m', 'other')
    self.assertEqual(self.main(), ai_review.USAGE)

  def test_dry_run(self):
    self.assertEqual(self.main('--dry-run', '%s..HEAD' % self.first),
                     ai_review.CLEAN)
    self.assertEqual(self.claude.calls, [])
    self.assertFalse(self.output.exists())


if __name__ == '__main__':
  unittest.main()
