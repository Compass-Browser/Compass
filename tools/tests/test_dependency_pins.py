# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Tests for tools/dependency_pins.py, with made-up answers. No network."""

import contextlib
import io
import json
import os
import re
import sys
import tempfile
import unittest
import urllib.error
from pathlib import Path
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import dependency_pins as pins

GITHUB_ADVISORIES = pins.GITHUB + 'repos/a/b/security-advisories'
SPEC = {'pin': ('pin.txt', r'^v([\d.]+)$'), 'github': 'a/b', 'releases': True,
        'osv': ('npm', 'b')}


def advisory(ghsa='GHSA-aaaa-bbbb-cccc', cve=None, vulnerable='< 2.0',
             patched='2.0', severity='high'):
  return {'ghsa_id': ghsa, 'cve_id': cve, 'state': 'published',
          'severity': severity, 'summary': 'A hole',
          'vulnerabilities': [{'vulnerable_version_range': vulnerable,
                               'patched_versions': patched}]}


class VersionTest(unittest.TestCase):

  def test_order(self):
    versions = ['v1.2', '1.10-alpha', '1.10-beta.2', '1.10-rc1', '1.10',
                '1.10.1', 'pcre2-10.49', 'pcre2-10.50']
    keys = [pins.version_key(v) for v in versions]
    self.assertEqual(keys, sorted(keys))
    self.assertEqual(len(set(keys)), len(keys))

  def test_a_name_with_a_digit(self):
    self.assertEqual(pins.version_key('pcre2-10.50'),
                     pins.version_key('10.50'))
    self.assertEqual(pins.version_key('2.0'), pins.version_key('v2'))
    self.assertIsNone(pins.version_key('pcre2'))
    self.assertIsNone(pins.version_key(None))

  def test_ranges_as_people_write_them(self):
    for text, inside, outside in (
        ('<= 2.11.0', '2.11.0', '2.11.1'), ('<=5.1.1', '5.0.3', '5.1.2'),
        ('>= 3.10.0, <= 5.0.2', '4.0', '5.0.3'),
        ('>= 3.10.0 < 5.0.2', '3.10', '3.9'),
        ('4.0.0 - 4.3.0', '4.3', '4.3.1'), ('= 1.2', '1.2.0', '1.2.1'),
        ('< 1.0 || >= 2.0, < 2.1', '2.0.5', '1.5'),
        ('< 2.0', '2.0-beta.1', '2.0')):
      with self.subTest(text=text):
        self.assertIs(pins.in_range(inside, text), True)
        self.assertIs(pins.in_range(outside, text), False)
    for text in ('All', 'before the fix', '', None, '< 1.0 on Windows'):
      self.assertIsNone(pins.in_range('1.0', text))


class CheckTest(unittest.TestCase):

  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name)
    self.pin('v1.0\n')
    self.answers = {
        GITHUB_ADVISORIES: [],
        pins.GITHUB + 'repos/a/b/releases/latest': {'tag_name': 'v1.0'},
        pins.OSV_URL: {},
    }
    patcher = mock.patch.object(pins, 'download', self.download)
    patcher.start()
    self.addCleanup(patcher.stop)

  def pin(self, text):
    (self.root / 'pin.txt').write_text(text, encoding='utf-8')

  def download(self, url, body=None, missing_ok=False):
    answer = self.answers[url.split('?')[0]]
    if isinstance(answer, Exception):
      raise answer
    if isinstance(answer, tuple):
      return answer
    return json.dumps(answer).encode(), None

  def check(self, spec=None, name='b'):
    return pins.check(name, spec or SPEC, self.root)

  def exit_code(self, result):
    return pins.report({'b': result}, brief=False)[1]

  def test_nothing_known(self):
    result = self.check()
    self.assertEqual(result, {'pin': '1.0', 'advisories': [], 'notes': [],
                              'errors': []})
    self.assertEqual(self.exit_code(result), 0)

  def test_a_hole_in_our_version(self):
    self.answers[GITHUB_ADVISORIES] = [
        advisory(), advisory('GHSA-old1-old1-old1', vulnerable='< 1.0')]
    result = self.check()
    self.assertEqual([a['id'] for a in result['advisories']],
                     ['GHSA-aaaa-bbbb-cccc'])
    self.assertEqual(self.exit_code(result), 1)

  def test_the_same_hole_in_both_feeds_counts_once(self):
    self.answers[GITHUB_ADVISORIES] = [advisory(cve='CVE-2026-1234')]
    self.answers[pins.OSV_URL] = {'vulns': [
        {'id': 'CVE-2026-1234', 'summary': 'x'},
        {'id': 'OSV-2026-9', 'aliases': ['CVE-2026-1234']},
        {'id': 'CVE-2026-7', 'withdrawn': '2026-01-01T00:00:00Z'}]}
    result = self.check()
    self.assertEqual(len(result['advisories']), 1)
    self.assertEqual(result['advisories'][0]['severity'], 'high')

  def test_an_unclear_range(self):
    self.answers[GITHUB_ADVISORIES] = [
        advisory(vulnerable='All', patched='')]
    self.assertTrue(self.check()['advisories'][0]['unsure'])
    # The fix decides, the last of them if there are several.
    self.answers[GITHUB_ADVISORIES] = [
        advisory(vulnerable='All', patched='0.8.3, 1.1 (see below)')]
    self.assertFalse(self.check()['advisories'][0]['unsure'])
    self.pin('v1.1\n')
    self.assertEqual(self.check()['advisories'], [])

  def test_a_reviewed_advisory(self):
    self.answers[GITHUB_ADVISORIES] = [advisory()]
    with mock.patch.dict(pins.REVIEWED,
                         {'b': {'GHSA-aaaa-bbbb-cccc': 'Not built.'}}):
      self.assertEqual(self.check()['advisories'], [])

  def test_a_newer_release_is_only_a_note(self):
    self.answers[pins.GITHUB + 'repos/a/b/releases/latest'] = {
        'tag_name': 'b-1.2'}
    result = self.check()
    self.assertEqual(result['notes'], ['1.2 is out'])
    self.assertEqual(self.exit_code(result), 0)

  def test_a_failed_feed_is_never_up_to_date(self):
    good = dict(self.answers)
    for url in good:
      for bad in (pins.FeedError('HTTP 500'), (b'<html>', None),
                  {'unexpected': 1, 'vulns': 'x'}, ['x'], (b'null', None)):
        with self.subTest(url=url, bad=bad):
          self.answers = dict(good)
          self.answers[url] = bad
          result = self.check()
          self.assertTrue(result['errors'])
          self.assertEqual(self.exit_code(result), 2)
          text, _ = pins.report({'b': result}, brief=False)
          self.assertNotIn('none known', text)

  def test_a_pin_that_moved_is_an_error(self):
    for text in ('version 1.0\n', 'v1.0\nv2.0\n'):
      self.pin(text)
      self.assertEqual(self.exit_code(self.check()), 2)
    (self.root / 'pin.txt').unlink()
    self.assertEqual(self.exit_code(self.check()), 2)

  def test_a_commit_without_versions(self):
    self.pin('a' * 40 + '\n')
    spec = {'pin': ('pin.txt', '^(%s)$' % pins.SHA), 'github': 'a/b',
            'commit': True}
    self.assertEqual(self.check(spec)['pin'], 'a' * 12)
    self.answers[GITHUB_ADVISORIES] = [advisory()]
    self.assertTrue(self.check(spec)['advisories'][0]['unsure'])

  def test_all_the_pages(self):
    second = pins.GITHUB + 'repositories/1/security-advisories'
    self.answers[GITHUB_ADVISORIES] = (b'[]', second + '?after=x')
    self.answers[second] = [advisory()]
    self.assertEqual(len(self.check()['advisories']), 1)
    self.answers[GITHUB_ADVISORIES] = (b'[]', 'https://example.com/')
    self.assertTrue(self.check()['errors'])

  def test_brief_names_nothing(self):
    self.answers[GITHUB_ADVISORIES] = [advisory()]
    text, code = pins.report({'Sparkle': self.check()}, brief=True)
    self.assertEqual(code, 1)
    self.assertIn('1 with known holes', text)
    for word in ('Sparkle', 'GHSA', 'A hole', '1.0'):
      self.assertNotIn(word, text)

  def test_brief_in_actions(self):
    out = io.StringIO()
    self.answers[GITHUB_ADVISORIES] = [advisory()]
    with mock.patch.dict(os.environ, {'GITHUB_ACTIONS': 'true'}), \
        mock.patch.object(pins, 'PINS', {'b': SPEC}), \
        mock.patch.object(pins, 'ROOT', self.root), \
        contextlib.redirect_stdout(out):
      self.assertEqual(pins.main([]), 1)
    self.assertNotIn('GHSA', out.getvalue())

  def test_a_title_stays_on_one_line(self):
    self.answers[GITHUB_ADVISORIES] = [
        dict(advisory(), summary='a\n::error::b\x1b[31m')]
    self.assertEqual(self.check()['advisories'][0]['title'],
                     'a ::error::b [31m')


class DownloadTest(unittest.TestCase):

  def requests(self, url, *answers):
    seen = []

    def open_(request, timeout=30):
      seen.append(request.get_header('Authorization'))
      answer = answers[len(seen) - 1]
      if isinstance(answer, int):
        raise urllib.error.HTTPError(url, answer, '', {}, None)
      response = mock.MagicMock()
      response.__enter__.return_value = response
      response.read.return_value = answer
      response.headers = {}
      return response

    with mock.patch.object(pins, '_open', open_), \
        mock.patch.object(pins.time, 'sleep'), \
        mock.patch.dict(os.environ, {'GITHUB_TOKEN': 'token'}):
      try:
        result = pins.download(url)
      except pins.FeedError as e:
        result = e
    return seen, result

  def test_the_token_goes_to_github_alone(self):
    self.assertEqual(self.requests(pins.GITHUB + 'x', b'1')[0],
                     ['Bearer token'])
    self.assertEqual(self.requests(pins.OSV_URL, b'1')[0], [None])

  def test_without_the_token_when_it_is_refused(self):
    seen, result = self.requests(pins.GITHUB + 'x', 403, b'1')
    self.assertEqual(seen, ['Bearer token', None])
    self.assertEqual(result, (b'1', None))

  def test_gives_up(self):
    seen, result = self.requests(pins.OSV_URL, 500, 500, 500)
    self.assertEqual(len(seen), 3)
    self.assertIsInstance(result, pins.FeedError)


class RealPinsTest(unittest.TestCase):
  """Every pin is still where PINS says."""

  def test_pins(self):
    for name, spec in pins.PINS.items():
      with self.subTest(name=name):
        self.assertRegex(pins.read_pattern(pins.ROOT, spec['pin']),
                         r'\A(\d+(\.\d+)+|%s)\Z' % pins.SHA)
        if 'version' in spec:
          self.assertRegex(pins.read_pattern(pins.ROOT, spec['version']),
                           r'\A\d+(\.\d+)+\Z')

  def test_every_bergamot_source_is_covered(self):
    text = (pins.ROOT / pins.BERGAMOT_SCRIPT).read_text(encoding='utf-8')
    sources = set(re.findall(r"'(%s)'" % pins.SHA, text))
    covered = {pins.read_pattern(pins.ROOT, s['pin'])
               for s in pins.PINS.values()}
    self.assertTrue(sources)
    self.assertLessEqual(sources, covered)

  def test_reviewed_names_real_pins(self):
    self.assertLessEqual(set(pins.REVIEWED), set(pins.PINS))


if __name__ == '__main__':
  unittest.main()
