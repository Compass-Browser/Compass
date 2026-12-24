#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Fuzzes Compass and runs its unit tests under AddressSanitizer, on a Linux
build machine (docs/security-checks.md).

  nightly.py --findings DIR [--build] [--unit-tests] [--fuzz-for 20m]

What it finds can be a hole nobody has fixed yet, so everything goes to
--findings, a private folder outside any git repository: logs, the inputs that
crash, the corpus each fuzz test goes on from, and report.json / report.md.
What it prints names the tests that failed and nothing else.

Exit codes: 0 nothing found, 1 something found, 2 it couldn't run.
"""

import argparse
import concurrent.futures
import datetime
import json
import os
import re
import signal
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from security import (PrivateDirError, private_dir,  # noqa: E402
                      write_private)

REPO = Path(__file__).resolve().parents[2]
FUZZ_BINARIES = ('compass_parser_fuzztests', 'compass_fuzztests')
UNIT_BINARY = 'compass_unittests'
# There is no display on a build machine.
HEADLESS = '--ozone-platform=headless'
# The first of these in a log is what went wrong.
CRASH = re.compile(
    r'(ERROR: (?:AddressSanitizer|LeakSanitizer)[^\n]*|'
    r'[^\n]*(?:Check failed:|\bFATAL:)[^\n]*|'
    r'[^\n]*: Failure\n[^\n]*|'
    r'[^\n]*(?:Per-input timeout exceeded|RSS limit exceeded|'
    r'[Ss]tack (?:usage )?limit exceeded|BUG FOUND)[^\n]*)')
FAILED_TEST = re.compile(
    r'^\s+(\w+(?:/\w+)?\.\w+(?:/\w+)?) \([^)]*\.(?:cc|mm|h):\d+\)', re.M)
UNFINISHED = re.compile(r'^\[\d+/\d+\] (\S+) \((?:CRASHED|TIMED OUT)\)', re.M)


class CannotRun(Exception):
  """The checks didn't run: not the same as finding nothing."""


def seconds(text: str) -> int:
  match = re.fullmatch(r'(\d+)([smh]?)', text)
  if not match or not int(match[1]):
    raise argparse.ArgumentTypeError('a time like 90s, 20m or 2h')
  return int(match[1]) * {'': 1, 's': 1, 'm': 60, 'h': 3600}[match[2]]


def lock(path: Path):
  """Holds the checkout, which the trial update uses too, until it exits."""
  import fcntl
  handle = open(path, 'a')
  try:
    fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
  except OSError:
    raise CannotRun('the checkout is in use (%s)' % path)
  return handle


def environment(binary: Path) -> dict:
  """For |binary|, <src>/out/<dir>/<name>."""
  env = dict(os.environ)
  env['ASAN_OPTIONS'] = 'detect_leaks=0:symbolize=1:handle_abort=1'
  # Looking for a desktop bus can outlast a short test, which then fails.
  env.setdefault('DBUS_SESSION_BUS_ADDRESS', 'disabled:')
  # Function names and lines in what ASan reports.
  symbolizer = (binary.resolve().parents[2] /
                'third_party/llvm-build/Release+Asserts/bin/llvm-symbolizer')
  if symbolizer.is_file():
    env['ASAN_SYMBOLIZER_PATH'] = str(symbolizer)
  return env


def run(command: list, log: Path, timeout: int, env: dict) -> int | None:
  """The exit code, or None if it had to be stopped. Output goes to |log|."""
  with open(log, 'wb') as out:
    process = subprocess.Popen(command, stdout=out, stderr=subprocess.STDOUT,
                               stdin=subprocess.DEVNULL, env=env,
                               start_new_session=True)
    try:
      return process.wait(timeout)
    except subprocess.TimeoutExpired:
      # Its children too: only the ones it started, in its own session.
      os.killpg(process.pid, signal.SIGKILL)
      process.wait()
      return None


def list_fuzz_tests(binary: Path) -> list:
  result = subprocess.run([str(binary), '--list_fuzz_tests', HEADLESS],
                          capture_output=True, text=True, timeout=120,
                          env=environment(binary))
  names = re.findall(r'^\[\*\] Fuzz test: (\S+)$', result.stdout, re.M)
  if not names:
    raise CannotRun('%s lists no fuzz tests' % binary.name)
  return names


def what_failed(text: str) -> str:
  match = CRASH.search(text)
  return ' '.join(match[0].split())[:400] if match else ''


def fuzz(binary: Path, name: str, budget: int, findings: Path,
         logs: Path) -> dict:
  corpus = findings / 'corpus' / name
  crashes = findings / 'crashes' / name
  for folder in (corpus, crashes):
    folder.mkdir(parents=True, exist_ok=True)
  before = set(crashes.rglob('*'))
  env = environment(binary)
  env['FUZZTEST_TESTSUITE_IN_DIR'] = str(corpus)
  env['FUZZTEST_TESTSUITE_OUT_DIR'] = str(corpus)
  env['FUZZTEST_REPRODUCERS_OUT_DIR'] = str(crashes)
  log = logs / (name + '.log')
  started = time.monotonic()
  code = run([str(binary), '--fuzz=' + name, '--fuzz_for=%ds' % budget,
              '--time_limit_per_input=20s', '--rss_limit_mb=4096',
              '--single-process-tests', HEADLESS], log, budget + 300, env)
  text = log.read_text(errors='replace')
  runs = [int(n) for n in re.findall(r'(?:Total runs|runs): (\d+)', text)]
  result = {'test': name, 'seconds': round(time.monotonic() - started),
            'runs': max(runs, default=0), 'log': str(log),
            'inputs': sorted(str(p) for p in set(crashes.rglob('*')) - before
                             if p.is_file())}
  failure = what_failed(text)
  if code == 0 and not failure and not result['inputs']:
    # A fuzz test that tried nothing hasn't passed.
    result['state'] = 'passed' if result['runs'] else 'did not run'
  elif code is None and not failure:
    result.update(state='failed', failure='stopped: it went on past its time')
  else:
    result.update(state='failed', failure=failure or 'exit code %s' % code)
  return result


def fuzz_all(tests: dict, budget: int, jobs: int, findings: Path,
             logs: Path) -> list:
  """|tests|: the program of each fuzz test."""
  with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
    return list(pool.map(
        lambda name: fuzz(tests[name], name, budget, findings, logs), tests))


def failed_tests(text: str) -> list:
  return sorted(set(FAILED_TEST.findall(text)) | set(UNFINISHED.findall(text)))


def unit_tests(binary: Path, jobs: int, logs: Path) -> dict:
  log = logs / (binary.name + '.log')
  started = time.monotonic()
  code = run([str(binary), HEADLESS, '--test-launcher-jobs=%d' % jobs,
              '--test-launcher-retry-limit=1'], log, 3 * 3600,
             environment(binary))
  text = log.read_text(errors='replace')
  result = {'test': binary.name, 'seconds': round(time.monotonic() - started),
            'log': str(log), 'failed': failed_tests(text)}
  if code == 0:
    ran = re.search(r'SUCCESS: all tests passed', text)
    result['state'] = 'passed' if ran else 'did not run'
  else:
    result.update(state='failed',
                  failure=what_failed(text) or 'exit code %s' % code)
  return result


def write_report(findings: Path, logs: Path, results: list) -> dict:
  report = {'time': datetime.datetime.now().astimezone().isoformat('T',
                                                                   'seconds'),
            'results': results,
            'failed': [r['test'] for r in results if r['state'] != 'passed']}
  lines = ['# Security checks, %s' % report['time'], '']
  for r in results:
    lines.append('- **%s**: %s, %d s%s' % (
        r['test'], r['state'], r['seconds'],
        ', %d inputs' % r['runs'] if 'runs' in r else ''))
    if r.get('failure'):
      lines.append('  - `%s`' % r['failure'].replace('`', "'"))
    for name in r.get('failed', []):
      lines.append('  - ' + name)
    for path in r.get('inputs', []):
      lines.append('  - input: ' + path)
    if r['state'] != 'passed':
      lines.append('  - log: ' + r['log'])
  for folder in (logs, findings):
    write_private(folder / 'report.json', json.dumps(report, indent=1) + '\n')
    write_private(folder / 'report.md', '\n'.join(lines) + '\n')
  return report


def build(out: str, targets: list, jobs: int, log: Path) -> None:
  if out != 'Asan':
    raise CannotRun('--build only builds out/Asan')
  branch = subprocess.run(['git', 'branch', '--show-current'], cwd=REPO,
                          capture_output=True, text=True, check=True).stdout
  if branch.startswith('trial/'):
    raise CannotRun('the checkout is on %s: put it back first (trial_update.py '
                    'restore)' % branch.strip())
  env = dict(os.environ)
  if run([sys.executable, str(REPO / 'tools/compass'), 'gen', 'asan'], log,
         1800, env) != 0:
    raise CannotRun('gen failed: %s' % log)
  if run([sys.executable, str(REPO / 'tools/compass'), 'build', '-c', 'asan',
          '-j', str(jobs), *targets], log, 24 * 3600, env) != 0:
    raise CannotRun('the build failed: %s' % log)


def main(argv=None) -> int:
  parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
  parser.add_argument('--findings', type=Path, required=True)
  parser.add_argument('--src', type=Path, help='Chromium src',
                      default=REPO.parent / 'compass-chromium/src')
  parser.add_argument('--out', default='Asan', help='folder under src/out')
  parser.add_argument('--build', action='store_true', help='build first')
  parser.add_argument('--unit-tests', action='store_true',
                      help='also run compass_unittests')
  parser.add_argument('--no-fuzz', action='store_true')
  parser.add_argument('--fuzz-for', type=seconds, default=seconds('20m'),
                      help='for each fuzz test')
  parser.add_argument('--only', action='append', default=[],
                      help='a fuzz test; may repeat')
  parser.add_argument('--jobs', type=int, default=8)
  parser.add_argument('--build-jobs', type=int, default=18)
  parser.add_argument('--lock', type=Path)
  args = parser.parse_args(argv)
  try:
    findings = private_dir(args.findings)
    held = lock(args.lock or REPO.parent / 'checkout.lock')
    logs = findings / 'runs' / time.strftime('%Y%m%d-%H%M%S')
    private_dir(logs)
    out = args.src / 'out' / args.out
    targets = ([UNIT_BINARY] if args.unit_tests else []) + (
        [] if args.no_fuzz else list(FUZZ_BINARIES))
    if not targets:
      raise CannotRun('nothing to do')
    if args.build:
      build(args.out, targets, args.build_jobs, logs / 'build.log')
    for target in targets:
      if not (out / target).is_file():
        raise CannotRun('%s is not built' % (out / target))
    results = []
    if args.unit_tests:
      results.append(unit_tests(out / UNIT_BINARY, args.jobs, logs))
    if not args.no_fuzz:
      tests = {name: out / binary for binary in FUZZ_BINARIES
               for name in list_fuzz_tests(out / binary)}
      unknown = set(args.only) - set(tests)
      if unknown:
        raise CannotRun('no such fuzz test: %s' % ', '.join(sorted(unknown)))
      if args.only:
        tests = {name: tests[name] for name in args.only}
      results += fuzz_all(tests, args.fuzz_for, args.jobs, findings, logs)
    report = write_report(findings, logs, results)
    held.close()
  except (CannotRun, PrivateDirError, OSError,
          subprocess.SubprocessError) as e:
    print('nightly: could not run: %s' % e, file=sys.stderr)
    return 2
  for r in results:
    print('%-12s %s' % (r['state'], r['test']))
  print('report: %s' % (logs / 'report.md'))
  return 1 if report['failed'] else 0


if __name__ == '__main__':
  sys.exit(main())
