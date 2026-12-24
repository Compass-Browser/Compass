#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Tries a Chromium update in a checkout kept for that, and reports.

  trial_update.py run [VERSION]    try VERSION (default: Chrome's newest
                                   stable), or go on with a stopped trial
  trial_update.py run --dry-run    say what it would do, change nothing
  trial_update.py restore VERSION  put the checkout back as it was before
                                   that trial

It does what docs/rebasing.md says a person does: moves Chromium to the new
tag, puts the patches back with a 3-way merge, builds, and runs the unit and
browser tests. The result is a local branch, trial/<version>, and report.md
and report.json in a private directory. It never pushes, publishes, exports
patches or starts a release, and never touches a checkout without the marker
file: the marker says that nobody works there.

  touch <chromium dir>/.compass-trial-checkout

Each stage is recorded, so the same command goes on where a trial stopped:
after a reboot, after someone fixed the conflicts in src/, or after a fix
committed on the trial branch. --from STAGE repeats from there.

Exit codes: 0 no problem found (or nothing to update), 1 the trial found
problems, 2 it couldn't run, 3 something else is using the checkout.
"""

import argparse
import ast
import contextlib
import datetime
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

try:
  import fcntl
except ImportError:  # Windows: trials run on Linux.
  fcntl = None

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import chrome_release_alarm as alarm  # noqa: E402
from compass_tool import checkout, layout as layouts, overrides  # noqa: E402
from compass_tool import patches  # noqa: E402
from compass_tool.process import CommandError, git  # noqa: E402
from security import (PrivateDirError, private_dir,  # noqa: E402
                      write_private)

MARKER = '.compass-trial-checkout'
CONFIG = 'portable'
STAGES = ('branch', 'chromium', 'sync', 'merge', 'gen', 'build',
          'build_unit_tests', 'unit_tests', 'build_browser_tests',
          'browser_tests')
# A failure here doesn't stop the stages after it.
TEST_STAGES = ('unit_tests', 'browser_tests')

OK, PROBLEMS, CANNOT_RUN, LOCKED = 0, 1, 2, 3

MIN_FREE = 60 * 10**9
# googlesource.com turns away (429) gclient's default number of downloads.
SYNC_JOBS = 4
ATTEMPTS = 6
HOUR = 3600
TIMEOUTS = {'gen': HOUR, 'build': 14 * HOUR, 'build_unit_tests': 6 * HOUR,
            'build_browser_tests': 8 * HOUR, 'unit_tests': HOUR,
            'browser_tests': 5 * HOUR}

# Tests that fail now and then with nothing wrong in Compass, and why. More
# can go into known_flaky.txt in the findings directory, one name a line.
KNOWN_FLAKY = {
    'CompassSidebarBrowserTest.AppMenuIsBeforeTheSpaces':
        'fails when copies of it run at the same time',
}

# In a container there is no user namespace for the sandbox and little
# /dev/shm. So these runs say nothing about the sandbox itself.
CONTAINER_TEST_ARGS = ('--no-sandbox', '--disable-dev-shm-usage')

# The headless window is too narrow for tests that widen the sidebar, and
# without a GPU a canvas the test program reads back is blank.
BROWSER_TEST_ARGS = ('--window-size=1400,900',
                     '--disable-accelerated-2d-canvas')


class Refused(Exception):
  """The trial can't run here or now."""


class StageFailed(Exception):
  """A stage that didn't do its work; |details| goes into the report."""

  def __init__(self, message, **details):
    super().__init__(message)
    self.details = details


def now():
  return datetime.datetime.now(datetime.timezone.utc).strftime(
      '%Y-%m-%dT%H:%M:%SZ')


def newest_stable(current, fetch=alarm.fetch_json, min_fraction=0.05,
                  time_now=None):
  """The newest Chrome stable on desktop that isn't only a small test."""
  time_now = time_now or datetime.datetime.now(datetime.timezone.utc)
  versions = [current]
  for platform in ('mac', 'win', 'linux'):
    versions += [r['version'] for r in
                 alarm.fetch_history(platform, current, time_now, fetch)
                 if r['fraction'] >= min_fraction]
  return max(versions, key=alarm.version_key)


# --- Running things


@contextlib.contextmanager
def output_to(path):
  """Sends what this process and its children print to |path| meanwhile."""
  sys.stdout.flush()
  sys.stderr.flush()
  with open(path, 'a', encoding='utf-8', buffering=1) as log:
    os.chmod(path, 0o600)
    saved = os.dup(1), os.dup(2)
    try:
      os.dup2(log.fileno(), 1)
      os.dup2(log.fileno(), 2)
      with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
        yield log
    finally:
      log.flush()
      os.dup2(saved[0], 1)
      os.dup2(saved[1], 2)
      os.close(saved[0])
      os.close(saved[1])


def run_logged(cmd, cwd, log, timeout, env=None):
  """Runs |cmd| with its output added to |log|. Returns its exit code, or
  None when it took longer than |timeout| seconds and was stopped."""
  with open(log, 'a', encoding='utf-8') as file:
    os.chmod(log, 0o600)
    file.write('$ ' + ' '.join(map(str, cmd)) + '\n')
    file.flush()
    # Its own process group, so that stopping it stops its children too.
    process = subprocess.Popen([str(c) for c in cmd], cwd=str(cwd), env=env,
                               stdin=subprocess.DEVNULL, stdout=file,
                               stderr=subprocess.STDOUT,
                               start_new_session=True)
    try:
      return process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
      return None
    finally:
      if process.poll() is None:
        with contextlib.suppress(ProcessLookupError):
          os.killpg(process.pid, signal.SIGTERM)
        try:
          process.wait(timeout=20)
        except subprocess.TimeoutExpired:
          with contextlib.suppress(ProcessLookupError):
            os.killpg(process.pid, signal.SIGKILL)
          process.wait()


@contextlib.contextmanager
def locked(path, wait=0):
  """Holds |path| (flock): the fuzz runner uses the same checkout."""
  with open(path, 'a', encoding='utf-8') as file:
    deadline = time.monotonic() + wait
    while True:
      try:
        fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        break
      except BlockingIOError:
        if time.monotonic() >= deadline:
          raise
        time.sleep(min(30, max(0.1, deadline - time.monotonic())))
    yield


# --- The checkout


def digest(change):
  return hashlib.sha256(change).hexdigest()


def patched_repos(layout):
  repos = set(patches.patches_by_repo(layout.patches_dir, layout.src))
  return sorted(repos | {layout.src})


def changes(layout):
  """(repo, path) of every changed file in src/ and its patched nested
  repositories."""
  for repo in patched_repos(layout):
    if not repo.is_dir():
      continue
    exclude = ('compass',) if repo == layout.src else ()
    for path in patches.changed_files(repo, exclude):
      yield repo, path


def relative_name(layout, repo, path):
  return (repo / path).relative_to(layout.src).as_posix()


def foreign_changes(layout, own=()):
  """The changed files in src/ that hold something nobody saved: neither a
  committed version of their patch nor what a trial left (|own|, digests)."""
  found = []
  for repo, path in changes(layout):
    change = patches.diff(repo, path)
    patch = (layout.patches_dir / repo.relative_to(layout.src) /
             patches.patch_name(path))
    if (not change or digest(change) in own or
        (patch.is_file() and
         patches.matches_a_version(change, [patch.read_bytes()])) or
        patches.matches_a_version(
            change, patches.past_versions(layout.patches_dir, patch))):
      continue
    found.append(relative_name(layout, repo, path))
  return found


def put_back(layout, own=()):
  """Takes our patches out of src/. Checks every file before the first one
  is touched, so changes nobody saved are never lost."""
  for repo in patched_repos(layout):
    if repo.is_dir():
      git(['reset', '--quiet'], repo)  # The index only.
  foreign = foreign_changes(layout, own)
  if foreign:
    raise Refused('src/ has changes that no patch and no trial has:\n  ' +
                  '\n  '.join(foreign[:20]))
  paths = {}
  for repo, path in list(changes(layout)):
    paths.setdefault(repo, []).append(path)
  for repo, changed in paths.items():
    # Together: git rewrites Chromium's large index for each command.
    ours = set(git(['ls-files', '-z', '--', *changed],
                   repo).stdout.split('\0'))
    tracked = [path for path in changed if path in ours]
    if tracked:
      git(['checkout', 'HEAD', '--', *tracked], repo)
    for path in changed:
      if path not in ours:
        (repo / path).unlink()


def src_version(layout):
  """The tag src/ is on, or ''."""
  result = git(['tag', '--points-at', 'HEAD'], layout.src, check=False)
  tags = [t for t in result.stdout.split() if alarm.VERSION.match(t)]
  return max(tags, key=alarm.version_key) if tags else ''


def nested_checkouts(layout):
  """{directory: revision or ''} of the git checkouts gclient made."""
  entries = layout.chromium_dir / '.gclient_entries'
  if not entries.is_file():
    return {}
  text = entries.read_text()
  found = ast.literal_eval(text[text.index('{'):])
  out = {}
  for name, url in found.items():
    directory = layout.chromium_dir / name
    if ':' in name or name == 'src' or not (directory / '.git').exists():
      continue
    revision = re.search(r'@([0-9a-f]{40})\Z', url or '')
    out[directory] = revision.group(1) if revision else ''
  return out


def repair_checkouts(layout):
  """Finishes the nested checkouts a refused download left without files:
  gclient then takes them for complete. Only while no patch is applied.
  Returns the ones that are still broken."""
  broken = []
  for directory, revision in nested_checkouts(layout).items():
    def complete():
      return (git(['rev-parse', '-q', '--verify', 'HEAD'], directory,
                  check=False).returncode == 0 and
              git(['ls-files'], directory, check=False).stdout and
              not git(['ls-files', '-d'], directory, check=False).stdout)
    if complete():
      continue
    print('incomplete: %s' % directory, flush=True)
    if revision:
      git(['fetch', '--depth=1', 'origin', revision], directory, check=False)
      git(['checkout', '--quiet', '--force', '--detach', revision], directory,
          check=False)
    else:
      git(['checkout', '--quiet', 'HEAD', '--', '.'], directory, check=False)
    if not complete():
      broken.append(directory.relative_to(layout.chromium_dir).as_posix())
  return broken


# --- Reading results


def build_errors(log, start=0, limit=40):
  """The compiler and GN errors in |log| from byte |start|, once each."""
  found = []
  with open(log, 'rb') as file:
    file.seek(start)
    for raw in file:
      line = re.sub(r'\x1b\[[0-9;]*m', '', raw.decode('utf-8', 'replace'))
      line = line.strip()[:400]
      if (re.search(r'(?:^|\s)(?:fatal )?error:|^ERROR at |^FAILED: |'
                    r'undefined (?:symbol|reference)', line) and
          line not in found):
        found.append(line)
        if len(found) == limit:
          break
  return found


def read_summary(path):
  """(tests run, {failed test: status}, tests not run) in a test launcher
  summary (--test-launcher-summary-output)."""
  data = json.loads(Path(path).read_text(encoding='utf-8'))
  results = {}
  for iteration in data['per_iteration_data']:
    for name, runs in iteration.items():
      if runs:
        results[name] = runs[-1]['status']
  failed = {name: status for name, status in results.items()
            if status not in ('SUCCESS', 'SKIPPED', 'NOTRUN')}
  not_run = sorted({name for name, status in results.items()
                    if status == 'NOTRUN'} |
                   {name for name in (set(data.get('all_tests', [])) -
                                      set(results) -
                                      set(data.get('disabled_tests', [])))
                    if 'MANUAL_' not in name})
  return len(results), failed, not_run


def previous_failures(findings, version, stage):
  """(version, failed tests) of the newest other trial that finished
  |stage|, so that a report can tell new failures from old ones."""
  best = None
  for path in findings.glob('*/state.json'):
    try:
      state = json.loads(path.read_text(encoding='utf-8'))
      entry = state['stages'][stage]
      if (state['version'] != version and 'failed' in entry and
          not entry.get('not_run') and
          (best is None or entry['finished'] > best[0])):
        best = (entry['finished'], state['version'], set(entry['failed']))
    except (ValueError, KeyError, TypeError):
      continue
  return (best[1], best[2]) if best else (None, set())


# --- The trial


@contextlib.contextmanager
def virtual_screen():
  """A screen for the tests in a container, which has none: Xvfb with a
  window manager, as upstream's testing/xvfb.py. Without one every test that
  makes a window crashes, and with --ozone-platform=headless those that wait
  for a drawn menu hang. Gives the environment to run them in."""
  read, write = os.pipe()
  started = []
  try:
    try:
      # It picks a free display and says which.
      started.append(subprocess.Popen(
          ['Xvfb', '-displayfd', str(write), '-screen', '0', '1920x1200x24',
           '-nolisten', 'tcp'], pass_fds=(write,), stdin=subprocess.DEVNULL,
          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
      os.close(write)
      write = None
      with os.fdopen(read) as file:
        read = None
        display = file.readline().strip()
      if not display:
        raise StageFailed("Xvfb didn't start")
      # Looking for a desktop bus can outlast a short test, which then fails.
      env = {'DISPLAY': ':' + display, 'DBUS_SESSION_BUS_ADDRESS': 'disabled:'}
      started.append(subprocess.Popen(
          ['openbox'], env=dict(os.environ, **env), stdin=subprocess.DEVNULL,
          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
    except FileNotFoundError as e:
      raise StageFailed('the tests need a virtual screen: install xvfb and '
                        'openbox (no %s)' % e.filename) from None
    yield env
  finally:
    for end in (read, write):
      if end is not None:
        os.close(end)
    for process in reversed(started):
      process.terminate()
      process.wait()


class Trial:

  def __init__(self, layout, version, findings, jobs=18, test_jobs=4,
               base='origin/main', container=True, run=run_logged,
               sleep=time.sleep, screen=virtual_screen):
    self.layout = layout
    self.version = version
    self.findings = findings
    self.directory = private_dir(findings / version)
    self.jobs = jobs
    self.test_jobs = test_jobs
    self.base = base
    self.container = container
    self.run = run
    self.sleep = sleep
    self.screen = screen
    self.branch = 'trial/' + version
    self.resumed = None  # How the running stage ended last time.
    self.state_file = self.directory / 'state.json'
    self.state = {'version': version, 'stages': {}}
    if self.state_file.is_file():
      self.state = json.loads(self.state_file.read_text(encoding='utf-8'))

  def save(self):
    write_private(self.state_file, json.dumps(self.state, indent=1) + '\n')

  def log(self, stage):
    return self.directory / (stage + '.log')

  def own(self):
    """Digests of the changes that trials left in src/."""
    found = set()
    for path in self.findings.glob('*/state.json'):
      with contextlib.suppress(ValueError, AttributeError):
        found |= set(json.loads(path.read_text(encoding='utf-8')).get(
            'left', []))
    return found

  # Before anything is changed.

  def started(self):
    return bool(self.state['stages'])

  def check(self):
    """Raises Refused unless this checkout is one to try things in."""
    layout = self.layout
    if not (layout.chromium_dir / MARKER).is_file():
      raise Refused('%s has no %s: not a checkout for trials' %
                    (layout.chromium_dir, MARKER))
    if not (layout.src / '.git').exists():
      raise Refused('no Chromium checkout at %s' % layout.src)
    dirty = git(['status', '--porcelain'], layout.root).stdout.strip()
    if dirty:
      raise Refused('%s has uncommitted changes:\n%s' % (layout.root, dirty))
    free = shutil.disk_usage(layout.chromium_dir).free
    if free < MIN_FREE:
      raise Refused('only %d GB free, a trial wants %d' %
                    (free // 10**9, MIN_FREE // 10**9))
    if self.started():
      self.check_resume()
    else:
      foreign = foreign_changes(layout, self.own())
      if foreign:
        raise Refused('src/ has changes that no patch and no trial has:\n  ' +
                      '\n  '.join(foreign[:20]))

  def check_resume(self):
    stages = self.state['stages']
    if stages.get('branch', {}).get('status') == 'done':
      current = git(['branch', '--show-current'],
                    self.layout.root).stdout.strip()
      if current != self.branch:
        raise Refused('%s is on "%s", not on the trial\'s branch %s; '
                      '--from branch starts the trial again' %
                      (self.layout.root, current or 'no branch', self.branch))
    if stages.get('chromium', {}).get('status') == 'done':
      if src_version(self.layout) != self.version:
        raise Refused('src/ is no longer on %s; use --from chromium' %
                      self.version)

  # The stages. Each returns its details for the report or raises.

  def stage_branch(self):
    root = self.layout.root
    remote, _, name = self.base.partition('/')
    if name and remote in git(['remote'], root).stdout.split():
      git(['fetch', '--quiet', remote, name], root)
    base = git(['rev-parse', '--verify', self.base + '^{commit}'],
               root).stdout.strip()
    # What `restore` goes back to.
    self.state.setdefault('before', {
        'commit': git(['rev-parse', 'HEAD'], root).stdout.strip(),
        'chromium': src_version(self.layout),
    })
    if git(['rev-parse', '-q', '--verify', 'refs/heads/' + self.branch], root,
           check=False).returncode == 0:
      # An earlier trial's, perhaps with someone's fixes: keep it.
      git(['branch', '-m', self.branch, '%s-before-%s' %
           (self.branch, re.sub(r'\D', '', now()))], root)
    git(['checkout', '--quiet', '-b', self.branch, base], root)
    git(['submodule', 'update', '--init'], root)
    current = self.layout.chromium_version()
    if alarm.version_key(self.version) < alarm.version_key(current):
      raise StageFailed('%s is already on %s' % (self.base, current))
    return {'base': base, 'from': current}

  def stage_chromium(self):
    layout = self.layout
    put_back(layout, self.own())
    self.patiently(lambda: checkout.checkout_version(layout, self.version))
    if layout.chromium_version() != self.version:
      layout.version_file.write_text(self.version + '\n')
      git(['-c', 'user.name=Compass trial', '-c', 'user.email=trial@localhost',
           '-c', 'commit.gpgsign=false', 'commit', '--quiet', '-m',
           'Trial: Chromium ' + self.version, '--',
           str(layout.version_file.relative_to(layout.root))], layout.root)
    return {}

  def patiently(self, action, repair=lambda: None):
    """|action| again after a while when the server turns it away."""
    for attempt in range(1, ATTEMPTS + 1):
      try:
        return action()
      except CommandError as e:
        print('attempt %d: %s' % (attempt, e), flush=True)
        if attempt == ATTEMPTS:
          raise
        repair()
        self.sleep(attempt * 120)

  def stage_sync(self):
    # gclient reads its number of jobs from the environment.
    before = os.environ.get('GCLIENT_JOBS')
    os.environ['GCLIENT_JOBS'] = str(SYNC_JOBS)
    try:
      self.patiently(lambda: checkout.gclient_sync(self.layout),
                     lambda: repair_checkouts(self.layout))
    finally:
      if before is None:
        del os.environ['GCLIENT_JOBS']
      else:
        os.environ['GCLIENT_JOBS'] = before
    broken = repair_checkouts(self.layout)
    if broken:
      raise StageFailed('incomplete checkouts', errors=broken)
    return {}

  def conflict_kind(self, patch):
    """How |patch| is left in src/: 'markers', 'not applied', or None when
    someone has dealt with it."""
    repo = self.layout.src / patch.parent.relative_to(self.layout.patches_dir)
    path = patches.target_path(patch)
    file = repo / path
    if file.is_file() and re.search(rb'^<{7} ', file.read_bytes(), re.M):
      return 'markers'
    if patches.state(repo, patch) == patches.APPLIED:
      return None
    return None if patches.diff(repo, path) else 'not applied'

  def stage_merge(self):
    layout = self.layout
    earlier = self.state['stages'].get('merge', {}).get('conflicts')
    if earlier:
      # Someone may have resolved them in src/ since.
      failures = [layout.patches_dir / c['patch'] for c in earlier]
      merged = self.state['stages']['merge'].get('merged', [])
    else:
      own = self.own()
      if self.resumed in ('running', 'interrupted'):
        # A merge that was cut off: src/ had no changes when it began, so
        # what the patched files hold now is its work.
        targets = {relative_name(layout, repo, patches.target_path(patch))
                   for repo, repo_patches in patches.patches_by_repo(
                       layout.patches_dir, layout.src).items()
                   for patch in repo_patches}
        for repo in patched_repos(layout):
          git(['reset', '--quiet'], repo)
        own |= {digest(patches.diff(repo, path))
                for repo, path in changes(layout)
                if relative_name(layout, repo, path) in targets}
      put_back(layout, own)
      start = self.log('merge').stat().st_size
      failures = patches.apply(layout.patches_dir, layout.src, three_way=True)
      sys.stdout.flush()
      with open(self.log('merge'), 'rb') as log:
        log.seek(start)
        merged = [line.split()[1].decode() for line in log
                  if line.startswith(b'merged ')]
      for repo in patched_repos(layout):
        # --3way stages what it merged; `patches export` and `git diff`
        # want plain changes.
        git(['reset', '--quiet'], repo)
    conflicts = []
    for patch in failures:
      kind = self.conflict_kind(patch)
      if kind:
        conflicts.append({
            'patch': patch.relative_to(layout.patches_dir).as_posix(),
            'file': relative_name(
                layout, layout.src / patch.parent.relative_to(
                    layout.patches_dir), patches.target_path(patch)),
            'kind': kind})
    if not earlier:
      # So that a later trial knows these changes as the script's own. Not
      # after a person's fixes: those must not be thrown away.
      self.state['left'] = sorted(
          digest(patches.diff(repo, path)) for repo, path in changes(layout))
    details = {'merged': merged, 'conflicts': conflicts,
               'orphaned_overrides': overrides.orphans(layout.overrides_dir,
                                                       layout.src)}
    if conflicts:
      raise StageFailed('%d patch(es) need a person' % len(conflicts),
                        **details)
    return details

  def compass(self, stage, *args, extra_env=None):
    """Runs tools/compass. The patches are in src/ already, some merged and
    so different from patches/: hence --skip-patches where it's known."""
    log = self.log(stage)
    start = log.stat().st_size if log.exists() else 0
    env = dict(os.environ, COMPASS_CHROMIUM_DIR=str(self.layout.chromium_dir),
               **(extra_env or {}))
    code = self.run([sys.executable, self.layout.root / 'tools' / 'compass',
                     *args], self.layout.root, log, TIMEOUTS[stage], env)
    return code, start

  def step(self, stage, *args):
    code, start = self.compass(stage, *args)
    if code != 0:
      raise StageFailed(
          'took too long' if code is None else 'exit code %d' % code,
          errors=build_errors(self.log(stage), start))
    return {}

  def stage_gen(self):
    details = self.step('gen', 'gen', CONFIG)
    text = self.log('gen').read_text(encoding='utf-8', errors='replace')
    details['unknown_gn_args'] = sorted(set(re.findall(
        r'variable "(\w+)" was set as a build argument', text)))
    return details

  def build(self, stage, *targets):
    return self.step(stage, 'build', '-c', CONFIG, '--skip-patches', '-j',
                     str(self.jobs), *targets)

  def stage_build(self):
    return self.build('build', 'chrome', 'chrome_sandbox')

  def stage_build_unit_tests(self):
    return self.build('build_unit_tests', 'compass_unittests')

  def stage_build_browser_tests(self):
    return self.build('build_browser_tests', 'compass_browsertests')

  def known_flaky(self):
    known = dict(KNOWN_FLAKY)
    extra = self.findings / 'known_flaky.txt'
    if extra.is_file():
      for line in extra.read_text(encoding='utf-8').splitlines():
        name, _, reason = line.partition('#')
        if name.strip():
          known[name.strip()] = reason.strip()
    return known

  def launch(self, stage, name, jobs, *extra):
    """One run of a stage's tests: what read_summary() gives."""
    summary = self.directory / (name + '.json')
    if summary.exists():
      summary.unlink()
    args = ['--test-launcher-jobs=%d' % jobs, '--test-launcher-retry-limit=0',
            '--test-launcher-summary-output=%s' % summary, *extra]
    if self.container:
      args += CONTAINER_TEST_ARGS
    browser = []
    if stage == 'browser_tests':
      browser = ['--browser']
      args += BROWSER_TEST_ARGS
    screen = self.screen() if self.container else contextlib.nullcontext()
    with screen as env:
      code, start = self.compass(
          stage, 'test', '-c', CONFIG, '--skip-patches', '-j', str(self.jobs),
          *browser, '--', *args, extra_env=env)
    try:
      return read_summary(summary)
    except (OSError, ValueError, KeyError, TypeError, IndexError):
      raise StageFailed(
          'the tests took too long' if code is None else
          'the tests ended with exit code %d and no results' % code,
          errors=build_errors(self.log(stage), start)) from None

  def tests(self, stage):
    count, failed, not_run = self.launch(stage, stage, self.test_jobs)
    if not count:
      raise StageFailed('no test ran')
    flaky = []
    if failed:
      # Once more, one at a time. A PRE_ test only runs with its test.
      wanted = sorted({name.replace('PRE_', '') for name in failed})
      filter_file = self.directory / (stage + '.filter')
      write_private(filter_file, '\n'.join(wanted) + '\n')
      again, still, _ = self.launch(stage, stage + '_retry', 1,
                                    '--test-launcher-filter-file=%s' %
                                    filter_file)
      if again:
        still = {name.replace('PRE_', '') for name in still}
        flaky = [name for name in failed
                 if name.replace('PRE_', '') not in still]
        failed = {n: s for n, s in failed.items() if n not in flaky}
    known = self.known_flaky()
    before, failed_before = previous_failures(self.findings, self.version,
                                              stage)
    new = sorted(n for n in failed if n not in known and
                 n not in failed_before)
    details = {'run': count, 'failed': failed, 'new_failures': new,
               'passed_on_retry': sorted(flaky),
               'known_flaky': sorted(n for n in failed if n in known),
               'failed_before': sorted(n for n in failed if n not in known and
                                       n in failed_before),
               'compared_with': before, 'not_run': not_run}
    if new or not_run:
      raise StageFailed('%d new failure(s), %d test(s) not run' %
                        (len(new), len(not_run)), **details)
    return details

  def stage_unit_tests(self):
    return self.tests('unit_tests')

  def stage_browser_tests(self):
    return self.tests('browser_tests')

  # All of them.

  def forget_from(self, first):
    for stage in STAGES[STAGES.index(first):]:
      self.state['stages'].pop(stage, None)

  def go(self, say=print):
    """Runs what's left. Returns the exit code."""
    stages = self.state['stages']
    for stage in STAGES:
      if stages.get(stage, {}).get('status') == 'done':
        continue
      say('%s  %s' % (now(), stage))
      entry = {'status': 'running', 'started': now()}
      # The merge looks at its earlier conflicts.
      earlier = stages.get(stage, {})
      self.resumed = earlier.get('status')
      stages[stage] = dict(earlier, **entry)
      self.save()
      begin = time.monotonic()
      try:
        if stage in TIMEOUTS:
          # These log their child's output themselves.
          details = getattr(self, 'stage_' + stage)()
        else:
          with output_to(self.log(stage)):
            details = getattr(self, 'stage_' + stage)()
        entry.update(details, status='done')
      except StageFailed as e:
        entry.update(e.details, status='failed', message=str(e))
      except (CommandError, Refused, OSError, subprocess.SubprocessError) as e:
        entry.update(status='failed', message=str(e)[:2000])
      except BaseException:
        stages[stage] = dict(earlier, status='interrupted')
        self.save()
        raise
      entry.update(finished=now(), seconds=round(time.monotonic() - begin))
      stages[stage] = entry
      self.save()
      self.report()
      if entry['status'] == 'failed':
        say('%s  %s: %s' % (now(), stage, entry['message']))
        if stage not in TEST_STAGES:
          break
    failed = [s for s in STAGES if stages.get(s, {}).get('status') == 'failed']
    # The update itself wasn't tried when it didn't get past the download.
    return (OK if not failed else
            CANNOT_RUN if failed[0] in ('branch', 'chromium', 'sync') else
            PROBLEMS)

  def report(self):
    stages = self.state['stages']
    failed = [s for s in STAGES if stages.get(s, {}).get('status') == 'failed']
    left = [s for s in STAGES if s not in stages]
    outcome = ('problems' if failed else 'unfinished' if left else 'passed')
    data = dict(self.state, outcome=outcome, branch=self.branch,
                written=now())
    data.pop('left', None)
    write_private(self.directory / 'report.json',
                  json.dumps(data, indent=1) + '\n')
    write_private(self.directory / 'report.md', self.markdown(data, left))

  def markdown(self, data, left):
    stages = data['stages']
    lines = ['# Trial update to Chromium %s' % self.version, '',
             'Result: **%s**. Branch `%s`, from Chromium %s.' %
             (data['outcome'], self.branch,
              stages.get('branch', {}).get('from', '?')), '',
             '| Stage | Result | Time |', '|---|---|---|']
    for stage in STAGES:
      entry = stages.get(stage)
      if entry:
        lines.append('| %s | %s | %s |' % (
            stage, entry.get('message', '').splitlines()[0]
            if entry.get('message') else entry['status'],
            datetime.timedelta(seconds=entry.get('seconds', 0))))
    if left:
      lines += ['', 'Not reached: ' + ', '.join(left) + '.']

    def section(title, items):
      if items:
        lines.extend(['', '## ' + title, ''])
        lines.extend('- `%s`' % str(item).replace('`', "'")
                     for item in items)

    merge = stages.get('merge', {})
    conflicts = merge.get('conflicts', [])
    section('Conflicts (merge markers in src/)',
            [c['file'] for c in conflicts if c['kind'] == 'markers'])
    section('Patches that could not be merged at all',
            [c['patch'] for c in conflicts if c['kind'] != 'markers'])
    section('Merged by git: worth a look', merge.get('merged'))
    section('Overrides whose upstream file is gone',
            merge.get('orphaned_overrides'))
    section('GN arguments Chromium no longer has',
            stages.get('gen', {}).get('unknown_gn_args'))
    for stage in STAGES:
      entry = stages.get(stage, {})
      section('Errors in %s' % stage, entry.get('errors'))
    for stage in TEST_STAGES:
      entry = stages.get(stage, {})
      if 'run' not in entry:
        continue
      lines += ['', '## %s: %d run' % (stage, entry['run'])]
      if entry['compared_with']:
        lines += ['', 'Compared with the trial of %s.' %
                  entry['compared_with']]
      elif entry['failed']:
        lines += ['', 'No earlier trial to compare with: a failure may be '
                  'older than this update.']
      if self.container:
        lines += ['', 'Run without the sandbox, as in any container.']
      for title, key in (('New failures', 'new_failures'),
                         ('Failed before too', 'failed_before'),
                         ('Known to be unreliable', 'known_flaky'),
                         ('Passed on the second try', 'passed_on_retry'),
                         ('Not run', 'not_run')):
        section('%s: %s' % (stage, title), entry[key])
    lines += ['', 'Not covered: Mac, Windows, Android and iOS builds, and '
              'the checks by hand (`tools/compass patches tests --manual`).']
    return '\n'.join(lines) + '\n'

  def restore(self):
    """Puts the checkout back as it was before this trial."""
    before = self.state.get('before')
    if not before or not before['chromium']:
      raise Refused('no record of the checkout before the trial of %s' %
                    self.version)
    layout = self.layout
    with output_to(self.log('restore')):
      put_back(layout, self.own())
      git(['checkout', '--quiet', '--detach', before['commit']], layout.root)
      git(['submodule', 'update', '--init'], layout.root)
      self.patiently(
          lambda: checkout.checkout_version(layout, before['chromium']))
      self.stage_sync()
      failures = patches.apply(layout.patches_dir, layout.src)
    if failures:
      raise Refused('%d patch(es) did not apply after going back' %
                    len(failures))
    # Another trial of this version starts from the beginning.
    del self.state['before']
    self.state.update(stages={}, left=[])
    self.save()


# --- Command line


def parse_args(argv):
  parser = argparse.ArgumentParser(
      description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument('command', choices=['run', 'restore'])
  parser.add_argument('version', nargs='?')
  parser.add_argument('--dry-run', action='store_true')
  parser.add_argument('--from', dest='first', choices=STAGES,
                      help='repeat from this stage')
  parser.add_argument('--base', default='origin/main',
                      help='what the trial branch starts from')
  parser.add_argument('--baseline', action='store_true',
                      help='also when Compass is on that version already: '
                      'the results are what later trials are compared with')
  parser.add_argument('--findings', type=Path,
                      help='private directory for reports (default: '
                      '$COMPASS_FINDINGS_DIR/trial-update, else '
                      'findings/trial-update beside the Chromium directory)')
  parser.add_argument('--lock', type=Path,
                      help='default: checkout.lock beside the Chromium '
                      'directory')
  parser.add_argument('--wait', type=int, default=0, metavar='SECONDS',
                      help='how long to wait for the lock')
  parser.add_argument('-j', '--jobs', type=int, default=18)
  parser.add_argument('--test-jobs', type=int, default=4)
  parser.add_argument('--sandbox', action='store_true',
                      help='run the tests with the sandbox (not in a '
                      'container)')
  args = parser.parse_args(argv)
  if args.version and not alarm.VERSION.match(args.version):
    parser.error('not a Chromium version: ' + args.version)
  if args.command == 'restore' and not args.version:
    parser.error('restore needs the version of the trial')
  return args


def dry_run(args, layout, version, findings, lock):
  print('Would try Chromium %s (Compass has %s).' %
        (version, layout.chromium_version()))
  print('Compass:  %s\nChromium: %s\nFindings: %s\nLock:     %s\nBase:     %s'
        % (layout.root, layout.src, findings, lock, args.base))
  problems = []
  if fcntl is None:
    problems.append('no flock on this system')
  if not (layout.chromium_dir / MARKER).is_file():
    problems.append('%s has no %s: not a checkout for trials' %
                    (layout.chromium_dir, MARKER))
  if git(['status', '--porcelain'], layout.root).stdout.strip():
    problems.append('%s has uncommitted changes' % layout.root)
  print('Stages:   ' + ', '.join(STAGES))
  for problem in problems:
    print('Would refuse: ' + problem)


def main(argv=None, layout=None):
  args = parse_args(argv)
  layout = layout or layouts.detect()
  findings = args.findings
  if not findings:
    shared = os.environ.get('COMPASS_FINDINGS_DIR')
    findings = (Path(shared) if shared else
                layout.chromium_dir.parent / 'findings') / 'trial-update'
  lock = args.lock or layout.chromium_dir.parent / 'checkout.lock'
  try:
    current = layout.chromium_version()
    version = args.version or newest_stable(current)
    if args.dry_run:
      dry_run(args, layout, version, findings, lock)
      return OK
    if args.command == 'run':
      if version == current and not args.baseline and not (
          findings / version / 'state.json').exists():
        print('Compass is on %s already.' % current)
        return OK
    if fcntl is None:
      raise Refused('no flock on this system')
    # Before the lock and the findings: neither belongs beside a checkout
    # someone works in.
    if not (layout.chromium_dir / MARKER).is_file():
      raise Refused('%s has no %s: not a checkout for trials' %
                    (layout.chromium_dir, MARKER))
    findings = private_dir(findings)
    with locked(lock, args.wait):
      trial = Trial(layout, version, findings, args.jobs, args.test_jobs,
                    args.base, not args.sandbox)
      if args.first:
        trial.forget_from(args.first)
      trial.check()
      if args.command == 'restore':
        trial.restore()
        print('Back on Chromium %s.' % src_version(layout))
        return OK
      code = trial.go()
      print('Report: %s' % (trial.directory / 'report.md'))
      return code
  except BlockingIOError:
    print('Something else is using the checkout (%s).' % lock,
          file=sys.stderr)
    return LOCKED
  except (Refused, StageFailed, PrivateDirError, CommandError,
          alarm.FeedError) as e:
    print('Not run: %s' % e, file=sys.stderr)
    return CANNOT_RUN


def stop(signum, _frame):
  raise SystemExit(128 + signum)


if __name__ == '__main__':
  signal.signal(signal.SIGTERM, stop)
  sys.exit(main())
