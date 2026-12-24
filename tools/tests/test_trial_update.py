# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import datetime
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from compass_tool import checkout, layout as layouts  # noqa: E402
from compass_tool import patches  # noqa: E402
from compass_tool.process import CommandError  # noqa: E402
from security import trial_update as trial  # noqa: E402

OLD, NEW = '150.0.1000.10', '150.0.1000.20'
LINES = ['line %d\n' % i for i in range(30)]


def run_git(cwd, *args):
  return subprocess.run(
      ['git', '-c', 'user.name=t', '-c', 'user.email=t@localhost',
       '-c', 'commit.gpgsign=false', '-c', 'protocol.file.allow=always',
       '-c', 'init.defaultBranch=main', *args], cwd=str(cwd), check=True,
      capture_output=True, text=True).stdout.strip()


def write(path, text):
  path.parent.mkdir(parents=True, exist_ok=True)
  path.write_text(text)


def changed(lines, index, text):
  return ''.join(lines[:index] + [text + '\n'] + lines[index + 1:])


def summary(results, all_tests=None, disabled=()):
  return {'per_iteration_data': [{name: [{'status': status}] for name, status
                                  in results.items()}],
          'all_tests': sorted(all_tests or results),
          'disabled_tests': list(disabled)}


class FakeTools:
  """Stands in for tools/compass: |results| has what each test run gives."""

  def __init__(self):
    self.calls = []
    self.displays = []
    self.codes = {}
    self.output = {}
    self.results = {}

  def __call__(self, cmd, cwd, log, timeout, env=None):
    args = [str(c) for c in cmd[2:]]
    self.calls.append(args)
    if 'test' in args:
      self.displays.append((env or {}).get('DISPLAY'))
    stage = log.stem
    with open(log, 'a') as file:
      file.write(self.output.get(stage, ''))
    for arg in args:
      if arg.startswith('--test-launcher-summary-output='):
        path = Path(arg.split('=', 1)[1])
        data = self.results.get(path.stem, summary({'A.One': 'SUCCESS'}))
        if data is not None:
          path.write_text(json.dumps(data))
    return self.codes.get(stage, 0)


@unittest.skipIf(trial.fcntl is None, 'trials run on Linux')
class TrialTest(unittest.TestCase):

  @classmethod
  def setUpClass(cls):
    # Made once and copied for each test.
    temp = tempfile.TemporaryDirectory()
    cls.addClassCleanup(temp.cleanup)
    cls.template = Path(temp.name).resolve() / 'work'
    cls.template.mkdir()
    maker = cls('test_locked')
    maker.use(cls.template)
    maker.make()

  def use(self, work):
    self.work = work
    self.upstream = work / 'upstream'
    self.chromium = work / 'compass-chromium'
    self.root = work / 'compass'
    self.findings = work / 'findings'
    self.layout = layouts.Layout(self.root, self.chromium, False)

  def make(self):
    # Upstream, with two versions. NEW changes line 5 of moves.cc and
    # clash.cc, and deletes gone.cc.
    self.upstream.mkdir()
    run_git(self.upstream, 'init', '-q')
    for name in ('plain.cc', 'moves.cc', 'clash.cc', 'gone.cc'):
      write(self.upstream / name, ''.join(LINES))
    write(self.upstream / '.gn', '')
    run_git(self.upstream, 'add', '.')
    run_git(self.upstream, 'commit', '-qm', 'old')
    run_git(self.upstream, 'tag', OLD)
    self.tag_new({'moves.cc': changed(LINES, 5, 'theirs'),
                  'clash.cc': changed(LINES, 5, 'theirs')}, ['gone.cc'])
    # The checkout, on OLD with our patches in.
    src = self.chromium / 'src'
    src.mkdir(parents=True)
    run_git(src, 'init', '-q')
    run_git(src, 'remote', 'add', 'origin', str(self.upstream))
    run_git(src, 'fetch', '-q', '--depth=1', 'origin',
            '+refs/tags/%s:refs/tags/%s' % (OLD, OLD))
    run_git(src, 'checkout', '-q', '--detach', OLD)
    write(src / '.git/info/exclude', '/compass\n')
    (self.chromium / trial.MARKER).write_text('')
    self.root.mkdir()
    run_git(self.root, 'init', '-q')
    write(self.root / 'config/chromium_version', OLD + '\n')
    (self.root / 'patches').mkdir()
    self.patch('plain.cc', changed(LINES, 20, 'ours'))
    # Line 7: git needs a 3-way merge, and manages.
    self.patch('moves.cc', changed(LINES, 8, 'ours'))
    run_git(self.root, 'add', '.')
    run_git(self.root, 'commit', '-qm', 'base')

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.use(Path(temp.name).resolve() / 'work')
    shutil.copytree(self.template, self.work, symlinks=True)
    run_git(self.layout.src, 'remote', 'set-url', 'origin',
            str(self.upstream))
    self.tools = FakeTools()
    self.sleeps = []
    self.syncs = []
    patcher = mock.patch.object(checkout, 'gclient_sync', self.gclient_sync)
    patcher.start()
    self.addCleanup(patcher.stop)
    # Room for a trial, however little this machine has.
    patcher = mock.patch.object(
        trial.shutil, 'disk_usage',
        return_value=mock.Mock(free=2 * trial.MIN_FREE))
    patcher.start()
    self.addCleanup(patcher.stop)

  def tag_new(self, files, deleted=()):
    for name, text in files.items():
      write(self.upstream / name, text)
    for name in deleted:
      (self.upstream / name).unlink()
    run_git(self.upstream, 'add', '-A')
    run_git(self.upstream, 'commit', '-qm', 'new')
    run_git(self.upstream, 'tag', NEW)

  def patch(self, name, text):
    """Changes |name| in src/ and saves the patch."""
    write(self.layout.src / name, text)
    (self.root / 'patches' / patches.patch_name(name)).write_bytes(
        patches.diff(self.layout.src, name))

  def commit_patches(self):
    run_git(self.root, 'add', '.')
    run_git(self.root, 'commit', '-qm', 'patches')

  def gclient_sync(self, layout):
    self.syncs.append(os.environ.get('GCLIENT_JOBS'))

  @contextlib.contextmanager
  def screen(self):
    self.screens = getattr(self, 'screens', 0) + 1
    yield {'DISPLAY': ':%d' % self.screens}

  def trial(self, version=NEW, **options):
    options.setdefault('base', 'main')
    options.setdefault('screen', self.screen)
    return trial.Trial(self.layout, version, self.findings, run=self.tools,
                       sleep=self.sleeps.append, **options)

  def go(self, **options):
    t = self.trial(**options)
    t.check()
    code = t.go(say=lambda _: None)
    return t, code

  def src(self, name):
    return (self.layout.src / name).read_text()

  # What a whole trial does.

  def test_a_good_update(self):
    t, code = self.go()
    self.assertEqual(code, trial.OK, t.state)
    self.assertEqual(trial.src_version(self.layout), NEW)
    self.assertIn('ours', self.src('plain.cc'))
    self.assertIn('theirs', self.src('moves.cc'))
    self.assertIn('ours', self.src('moves.cc'))
    self.assertEqual(t.state['stages']['merge']['merged'], ['moves.cc.patch'])
    # The result is on a local branch; main and patches/ are as they were.
    self.assertEqual(run_git(self.root, 'branch', '--show-current'),
                     'trial/' + NEW)
    self.assertEqual(run_git(self.root, 'diff', '--name-only', 'main'),
                     'config/chromium_version')
    self.assertEqual(self.syncs, ['4'])
    self.assertNotIn('GCLIENT_JOBS', os.environ)
    built = [c for c in self.tools.calls if c[0] == 'build']
    self.assertEqual([c[6:] for c in built],
                     [['chrome', 'chrome_sandbox'], ['compass_unittests'],
                      ['compass_browsertests']])
    for call in self.tools.calls:
      self.assertIn(call[0], ('gen', 'build', 'test'))
      self.assertTrue(call[0] == 'gen' or '--skip-patches' in call)
    browser = [c for c in self.tools.calls if '--browser' in c]
    self.assertIn('--test-launcher-jobs=4', browser[0])
    self.assertIn('--window-size=1400,900', browser[0])
    unit = [c for c in self.tools.calls
            if c[0] == 'test' and '--browser' not in c]
    self.assertNotIn('--window-size=1400,900', unit[0])
    report = json.loads((t.directory / 'report.json').read_text())
    self.assertEqual(report['outcome'], 'passed')
    self.assertIn('**passed**', (t.directory / 'report.md').read_text())
    # Again: nothing left to do.
    self.tools.calls.clear()
    self.assertEqual(self.go()[1], trial.OK)
    self.assertEqual(self.tools.calls, [])

  def test_nothing_is_pushed(self):
    real = subprocess.run
    commands = []

    def spy(cmd, *args, **kwargs):
      commands.append([str(c) for c in cmd])
      return real(cmd, *args, **kwargs)
    with mock.patch.object(subprocess, 'run', spy):
      self.go()
    self.assertTrue(commands)
    for cmd in commands:
      self.assertNotIn('push', cmd)
      self.assertNotIn('clean', cmd)
      self.assertNotIn('--hard', cmd)

  def test_conflicts_stop_it_until_someone_fixes_them(self):
    self.patch('clash.cc', changed(LINES, 5, 'ours'))
    self.patch('gone.cc', changed(LINES, 5, 'ours'))
    self.commit_patches()
    t, code = self.go()
    self.assertEqual(code, trial.PROBLEMS)
    merge = t.state['stages']['merge']
    self.assertEqual({c['file']: c['kind'] for c in merge['conflicts']},
                     {'clash.cc': 'markers', 'gone.cc': 'not applied'})
    self.assertEqual(merge['merged'], ['moves.cc.patch'])
    self.assertNotIn('gen', t.state['stages'])
    self.assertEqual(self.tools.calls, [])
    text = (t.directory / 'report.md').read_text()
    self.assertIn('`clash.cc`', text)
    self.assertIn('Not reached: gen', text)
    # Still there.
    self.assertEqual(self.go()[1], trial.PROBLEMS)
    # Fixed, but gone.cc's patch still has no place.
    write(self.layout.src / 'clash.cc', changed(LINES, 5, 'both'))
    t, code = self.go()
    self.assertEqual([c['file'] for c in
                      t.state['stages']['merge']['conflicts']], ['gone.cc'])
    # It moves to a new file.
    write(self.layout.src / 'gone.cc', 'ours\n')
    t, code = self.go()
    self.assertEqual(code, trial.OK, t.state)
    self.assertIn('both', self.src('clash.cc'))
    # A person's work: a restart must not throw it away.
    again = self.trial()
    again.forget_from('merge')
    self.assertEqual(again.go(say=lambda _: None), trial.PROBLEMS)
    self.assertIn('clash.cc', again.state['stages']['merge']['message'])
    self.assertIn('both', self.src('clash.cc'))

  def test_a_merge_that_was_cut_off(self):
    real = patches.apply

    def cut(*args, **kwargs):
      real(*args, **kwargs)
      raise KeyboardInterrupt
    with mock.patch.object(patches, 'apply', cut):
      with self.assertRaises(KeyboardInterrupt):
        self.go()
    t, code = self.go()
    self.assertEqual(code, trial.OK, t.state)
    self.assertEqual(t.state['stages']['merge']['merged'], ['moves.cc.patch'])

  def test_restore(self):
    t, _ = self.go()
    t = self.trial()
    t.check()
    t.restore()
    self.assertEqual(trial.src_version(self.layout), OLD)
    self.assertNotIn('theirs', self.src('moves.cc'))
    self.assertIn('ours', self.src('moves.cc'))
    self.assertEqual(self.layout.chromium_version(), OLD)
    self.assertEqual(trial.foreign_changes(self.layout), [])
    # Again from the start; the first trial's branch stays.
    self.assertEqual(self.go()[1], trial.OK)
    self.assertEqual(len(run_git(self.root, 'branch', '--list',
                                 'trial/*').splitlines()), 2)

  # When it must not start.

  def test_refuses_without_the_marker(self):
    (self.chromium / trial.MARKER).unlink()
    with self.assertRaisesRegex(trial.Refused, 'not a checkout for trials'):
      self.trial().check()

  def test_refuses_uncommitted_changes(self):
    write(self.root / 'new.txt', 'x')
    with self.assertRaisesRegex(trial.Refused, 'uncommitted'):
      self.trial().check()

  def test_refuses_unsaved_changes_in_src(self):
    write(self.layout.src / 'gone.cc', 'mine\n')
    with self.assertRaisesRegex(trial.Refused, 'gone.cc'):
      self.trial().check()
    write(self.layout.src / 'gone.cc', ''.join(LINES))
    # On top of a patch, too.
    write(self.layout.src / 'plain.cc',
          self.src('plain.cc') + 'and more\n')
    with self.assertRaisesRegex(trial.Refused, 'plain.cc'):
      self.trial().check()
    self.assertIn('and more', self.src('plain.cc'))

  def test_an_older_patch_in_src_is_no_unsaved_change(self):
    before = (self.root / 'patches/plain.cc.patch').read_bytes()
    after = before.replace(b'+ours', b'+better')
    (self.root / 'patches/plain.cc.patch').write_bytes(after)
    self.commit_patches()
    t, code = self.go()
    self.assertEqual(code, trial.OK, t.state)
    self.assertIn('better', self.src('plain.cc'))

  def test_refuses_to_go_on_elsewhere(self):
    self.go()
    run_git(self.root, 'checkout', '-q', 'main')
    with self.assertRaisesRegex(trial.Refused, 'trial/'):
      self.trial().check()

  def test_refuses_little_space(self):
    with mock.patch.object(trial.shutil, 'disk_usage',
                           return_value=mock.Mock(free=10**9)):
      with self.assertRaisesRegex(trial.Refused, 'GB'):
        self.trial().check()

  # The download.

  def test_tests_get_a_screen_in_a_container(self):
    self.tools.results['unit_tests'] = summary({'A.One': 'FAILURE'})
    self.assertEqual(self.go()[1], trial.OK)
    # The unit tests, their second try, the browser tests.
    self.assertEqual(self.tools.displays, [':1', ':2', ':3'])

  def test_tests_use_the_real_screen_elsewhere(self):
    with mock.patch.dict(os.environ, {'DISPLAY': ':0'}):
      self.assertEqual(self.go(container=False)[1], trial.OK)
    self.assertEqual(self.tools.displays, [':0', ':0'])

  def test_a_refused_download_is_tried_again(self):
    fails = [CommandError('429'), CommandError('429')]

    def sync(layout):
      self.syncs.append(1)
      if fails:
        raise fails.pop()
    with mock.patch.object(checkout, 'gclient_sync', sync):
      _, code = self.go()
    self.assertEqual(code, trial.OK)
    self.assertEqual(self.sleeps, [120, 240])

  def test_a_download_that_never_works(self):
    with mock.patch.object(checkout, 'gclient_sync',
                           side_effect=CommandError('429')):
      t, code = self.go()
    self.assertEqual(code, trial.CANNOT_RUN)
    self.assertEqual(t.state['stages']['sync']['status'], 'failed')
    # The next run goes on there.
    self.assertEqual(self.go()[1], trial.OK)

  def test_an_empty_checkout_is_filled(self):
    library = self.work / 'library'
    library.mkdir()
    run_git(library, 'init', '-q')
    write(library / 'a.c', 'a\n')
    run_git(library, 'add', '.')
    run_git(library, 'commit', '-qm', 'a')
    revision = run_git(library, 'rev-parse', 'HEAD')
    nested = self.layout.src / 'third_party/lib'
    nested.mkdir(parents=True)
    run_git(nested, 'init', '-q')
    run_git(nested, 'remote', 'add', 'origin', str(library))
    (self.chromium / '.gclient_entries').write_text(
        'entries = {\n  "src": "https://x/src.git",\n'
        '  "src/third_party/lib": "https://x/lib.git@%s",\n'
        '  "src/tool:pkg": "https://x/pkg@1",\n}\n' % revision)
    with contextlib.redirect_stdout(io.StringIO()):
      self.assertEqual(trial.repair_checkouts(self.layout), [])
      self.assertEqual((nested / 'a.c').read_text(), 'a\n')
      (nested / 'a.c').unlink()
      self.assertEqual(trial.repair_checkouts(self.layout), [])
      self.assertTrue((nested / 'a.c').is_file())

  # Builds and tests.

  def test_a_build_that_breaks(self):
    self.tools.codes['build'] = 1
    self.tools.output['build'] = (
        '[1/2] CXX a.o\n\x1b[1m../../a.cc:3:4: \x1b[31merror: no member\x1b[0m'
        '\n../../a.cc:3:4: error: no member\n')
    t, code = self.go()
    self.assertEqual(code, trial.PROBLEMS)
    self.assertEqual(t.state['stages']['build']['errors'],
                     ['../../a.cc:3:4: error: no member'])
    self.assertNotIn('unit_tests', t.state['stages'])
    self.tools.codes.clear()
    self.assertEqual(self.go()[1], trial.OK)

  def test_failures_are_sorted_out(self):
    flaky = next(iter(trial.KNOWN_FLAKY))
    names = ['A.Good', 'A.Bad', 'A.PRE_Shaky', 'A.Shaky', flaky]
    self.tools.results['unit_tests'] = summary(
        {'A.Good': 'SUCCESS', 'A.Bad': 'CRASH', 'A.PRE_Shaky': 'FAILURE',
         'A.Shaky': 'SUCCESS', flaky: 'TIMEOUT'},
        names + ['A.DISABLED', 'A.MANUAL_x'], ['A.DISABLED'])
    self.tools.results['unit_tests_retry'] = summary(
        {'A.Bad': 'CRASH', 'A.Shaky': 'SUCCESS', flaky: 'FAILURE'})
    t, code = self.go()
    self.assertEqual(code, trial.PROBLEMS)
    result = t.state['stages']['unit_tests']
    self.assertEqual(result['new_failures'], ['A.Bad'])
    self.assertEqual(result['passed_on_retry'], ['A.PRE_Shaky'])
    self.assertEqual(result['known_flaky'], [flaky])
    self.assertEqual(result['not_run'], [])
    self.assertEqual((t.directory / 'unit_tests.filter').read_text().split(),
                     sorted(['A.Bad', 'A.Shaky', flaky]))
    # A test failure doesn't stop the browser tests.
    self.assertEqual(t.state['stages']['browser_tests']['status'], 'done')

  def test_only_unreliable_tests_failed(self):
    self.findings.mkdir(mode=0o700)
    (self.findings / 'known_flaky.txt').write_text('A.Bad  # why\n')
    self.tools.results['unit_tests'] = summary({'A.Bad': 'FAILURE'})
    self.tools.results['unit_tests_retry'] = summary({'A.Bad': 'FAILURE'})
    self.assertEqual(self.go()[1], trial.OK)

  def test_a_failure_the_trial_before_had(self):
    self.tools.results['unit_tests'] = summary({'A.Bad': 'FAILURE'})
    self.tools.results['unit_tests_retry'] = summary({'A.Bad': 'FAILURE'})
    self.assertEqual(self.go(version=OLD)[1], trial.PROBLEMS)
    t, code = self.go()
    self.assertEqual(code, trial.OK)
    self.assertEqual(t.state['stages']['unit_tests']['failed_before'],
                     ['A.Bad'])
    self.assertIn('Compared with the trial of ' + OLD,
                  (t.directory / 'report.md').read_text())

  def test_tests_that_never_ran(self):
    self.tools.results['unit_tests'] = summary(
        {'A.One': 'SUCCESS'}, ['A.One', 'A.Two'])
    t, code = self.go()
    self.assertEqual(code, trial.PROBLEMS)
    self.assertEqual(t.state['stages']['unit_tests']['not_run'], ['A.Two'])

  def test_no_results_is_a_failure(self):
    self.tools.results['browser_tests'] = None
    self.tools.codes['browser_tests'] = None
    t, code = self.go()
    self.assertEqual(code, trial.PROBLEMS)
    self.assertIn('too long', t.state['stages']['browser_tests']['message'])
    self.tools.results['browser_tests'] = summary({})
    t, code = self.go()
    self.assertEqual(t.state['stages']['browser_tests']['message'],
                     'no test ran')

  def test_findings_are_private(self):
    t, _ = self.go()
    # The test launcher writes its own files as it likes; the directories
    # keep others out.
    for path in [self.findings, t.directory, t.directory / 'report.md',
                 t.directory / 'state.json', t.directory / 'merge.log']:
      self.assertEqual(path.stat().st_mode & 0o077, 0, path)

  # The command.

  def main(self, *args):
    self.out, self.err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(self.out), \
        contextlib.redirect_stderr(self.err), \
        mock.patch.object(trial, 'run_logged', self.tools):
      return trial.main([*args, '--findings', str(self.findings)],
                        self.layout)

  def test_locked(self):
    with trial.locked(self.work / 'checkout.lock'):
      self.assertEqual(self.main('run', NEW), trial.LOCKED)
    self.assertEqual(run_git(self.root, 'branch', '--show-current'), 'main')
    self.assertNotIn(NEW, [p.name for p in self.findings.glob('*')])

  def test_dry_run_changes_nothing(self):
    self.assertEqual(self.main('run', NEW, '--dry-run'), trial.OK)
    self.assertIn(NEW, self.out.getvalue())
    self.assertNotIn('Would refuse', self.out.getvalue())
    self.assertFalse(self.findings.exists())
    self.assertFalse((self.work / 'checkout.lock').exists())

  def test_the_findings_stay_out_of_the_repository(self):
    self.findings = self.root / 'findings'
    self.assertEqual(self.main('run', NEW), trial.CANNOT_RUN)
    self.assertFalse(self.findings.exists())

  def test_the_same_version(self):
    with mock.patch.object(trial, 'newest_stable', return_value=OLD):
      self.assertEqual(self.main('run'), trial.OK)
    self.assertIn('already', self.out.getvalue())
    self.assertEqual(self.tools.calls, [])

  def test_restore_needs_a_trial(self):
    self.assertEqual(self.main('restore', NEW), trial.CANNOT_RUN)
    with self.assertRaises(SystemExit):
      self.main('restore')
    with self.assertRaises(SystemExit):
      self.main('run', '../../x')

  # Stopping a child.

  def test_a_child_that_takes_too_long(self):
    log = self.work / 'log'
    begin = time.monotonic()
    self.assertIsNone(trial.run_logged(
        [sys.executable, '-c', 'import time; time.sleep(60)'], self.work, log,
        0.5))
    self.assertLess(time.monotonic() - begin, 20)
    self.assertEqual(trial.run_logged(
        [sys.executable, '-c', 'print("hi"); raise SystemExit(3)'], self.work,
        log, 30), 3)
    self.assertIn('hi', log.read_text())


@unittest.skipIf(trial.fcntl is None, 'trials run on Linux')
class VirtualScreenTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.bin = Path(temp.name)
    path = mock.patch.dict(os.environ, {'PATH': temp.name})
    path.start()
    self.addCleanup(path.stop)

  def program(self, name, script):
    write(self.bin / name, '#!/bin/sh\n' + script)
    (self.bin / name).chmod(0o755)

  def test_both_programs_run_until_the_end(self):
    self.program('Xvfb', 'echo 42 >&$2; exec /bin/sleep 60\n')
    self.program('openbox', 'echo "$DISPLAY" > "$0.display"\n'
                 'exec /bin/sleep 60\n')
    started = []
    popen = subprocess.Popen

    def record(*args, **kwargs):
      started.append(popen(*args, **kwargs))
      return started[-1]
    with mock.patch.object(subprocess, 'Popen', record):
      with trial.virtual_screen() as env:
        self.assertEqual(env['DISPLAY'], ':42')
        self.assertEqual([p.poll() for p in started], [None, None])
        display = self.bin / 'openbox.display'
        for _ in range(100):
          if display.exists() and display.read_text():
            break
          time.sleep(0.05)
        self.assertEqual(display.read_text(), ':42\n')
    self.assertNotIn(None, [p.returncode for p in started])

  def test_says_what_is_missing(self):
    with self.assertRaisesRegex(trial.StageFailed, 'xvfb.*no Xvfb'):
      with trial.virtual_screen():
        self.fail('no screen')
    self.program('Xvfb', 'exit 1\n')
    with self.assertRaisesRegex(trial.StageFailed, "didn't start"):
      with trial.virtual_screen():
        self.fail('no screen')


class NewestStableTest(unittest.TestCase):

  def test_small_tests_do_not_count(self):
    history = {'mac': [('150.0.1000.21', 1.0), ('151.0.1.1', 0.005)],
               'win': [('150.0.1000.20', 0.5)], 'linux': [(OLD, 1.0)]}

    def fetch_history(platform, oldest, now, fetch):
      return [{'version': v, 'fraction': f} for v, f in history[platform]]
    with mock.patch.object(trial.alarm, 'fetch_history', fetch_history):
      self.assertEqual(trial.newest_stable(OLD), '150.0.1000.21')

  def test_a_feed_that_fails_is_not_up_to_date(self):
    def fetch(url):
      raise trial.alarm.FeedError('down')
    with self.assertRaises(trial.alarm.FeedError):
      trial.newest_stable(OLD, fetch, time_now=datetime.datetime.now(
          datetime.timezone.utc))


if __name__ == '__main__':
  unittest.main()
