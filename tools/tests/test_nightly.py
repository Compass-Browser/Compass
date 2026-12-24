# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from security import nightly  # noqa: E402

# Stands in for the test program: what each fuzz test does goes by its name.
FAKE = '''#!%s
import os, sys, time
args = sys.argv[1:]
if '--list_fuzz_tests' in args:
  print('[*] Fuzz test: S.Good\\n[*] Fuzz test: S.Crash\\n[*] Fuzz test: S.Idle')
  sys.exit(0)
name = [a[7:] for a in args if a.startswith('--fuzz=')][0]
if name == 'S.Good':
  print('Total runs: 1234')
elif name == 'S.Crash':
  with open(os.path.join(os.environ['FUZZTEST_REPRODUCERS_OUT_DIR'], 'c1'),
            'w') as f:
    f.write('SECRET INPUT')
  print('ERROR: AddressSanitizer: heap-buffer-overflow on address 0x1')
  sys.exit(1)
''' % sys.executable


class ParseTest(unittest.TestCase):

  def test_times(self):
    self.assertEqual(nightly.seconds('90'), 90)
    self.assertEqual(nightly.seconds('20m'), 1200)
    for bad in ('0', '-1', '1d', ''):
      with self.assertRaises(Exception):
        nightly.seconds(bad)

  def test_failed_tests(self):
    text = ('[1/3] A.Ok (3 ms)\n[2/3] B.Dies (CRASHED)\n'
            '[3/3] C.Slow (TIMED OUT)\n1 test failed:\n'
            '    D.Wrong (../../compass/d_unittest.cc:12)\n')
    self.assertEqual(nightly.failed_tests(text), ['B.Dies', 'C.Slow',
                                                  'D.Wrong'])

  def test_what_failed(self):
    self.assertIn('heap-use-after-free', nightly.what_failed(
        'x\n==1==ERROR: AddressSanitizer: heap-use-after-free on\nstack'))
    self.assertIn('Check failed', nightly.what_failed('F a.cc(3)] Check failed: x'))
    self.assertEqual(nightly.what_failed('all well'), '')


@unittest.skipIf(sys.platform == 'win32', 'runs on Linux')
class RunTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.dir = Path(temp.name)
    self.out = self.dir / 'src/out/Asan'
    self.out.mkdir(parents=True)
    for name in nightly.FUZZ_BINARIES:
      binary = self.out / name
      # Each program has tests of its own.
      binary.write_text(FAKE if name == 'compass_fuzztests'
                        else FAKE.replace('S.', 'P.'))
      binary.chmod(0o755)

  def run_it(self, *extra, findings=None):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
      code = nightly.main([
          '--findings', str(findings or self.dir / 'found'), '--src',
          str(self.dir / 'src'), '--fuzz-for', '1s', '--lock',
          str(self.dir / 'lock'), *extra])
    return code, out.getvalue(), err.getvalue()

  def test_nothing_found(self):
    code, out, _ = self.run_it('--only', 'S.Good')
    self.assertEqual(code, 0)
    self.assertIn('passed', out)

  def test_a_crash_is_kept_and_only_named(self):
    code, out, err = self.run_it()
    self.assertEqual(code, 1)
    self.assertIn('S.Crash', out)
    self.assertIn('P.Crash', out)
    self.assertNotIn('overflow', out + err)
    report = json.loads((self.dir / 'found/report.json').read_text())
    by_name = {r['test']: r for r in report['results']}
    self.assertIn('heap-buffer-overflow', by_name['S.Crash']['failure'])
    self.assertEqual(Path(by_name['S.Crash']['inputs'][0]).read_text(),
                     'SECRET INPUT')
    self.assertEqual(os.stat(self.dir / 'found').st_mode & 0o777, 0o700)

  def test_a_test_that_tried_nothing_has_not_passed(self):
    code, out, _ = self.run_it('--only', 'S.Idle')
    self.assertEqual(code, 1)
    self.assertIn('did not run', out)

  def test_findings_stay_out_of_a_repository(self):
    (self.dir / 'repo/.git').mkdir(parents=True)
    code, _, err = self.run_it(findings=self.dir / 'repo/found')
    self.assertEqual(code, 2)
    self.assertIn('git repository', err)
    self.assertFalse((self.dir / 'repo/found').exists())

  def test_waits_for_nobody(self):
    held = nightly.lock(self.dir / 'lock')
    self.addCleanup(held.close)
    self.assertEqual(self.run_it()[0], 2)

  def test_not_built(self):
    (self.out / 'compass_parser_fuzztests').unlink()
    self.assertEqual(self.run_it()[0], 2)

  def test_unknown_test(self):
    self.assertEqual(self.run_it('--only', 'S.Gone')[0], 2)


if __name__ == '__main__':
  unittest.main()
