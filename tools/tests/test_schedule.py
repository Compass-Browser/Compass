# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import datetime
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import chrome_release_alarm as alarm  # noqa: E402
import release_reminder  # noqa: E402
from compass_tool import play, release, schedule  # noqa: E402
from compass_tool.cli import main  # noqa: E402

UTC = datetime.timezone.utc
OLD, NEW, NEXT = '160.0.8195.50', '160.0.8195.60', '161.0.8200.10'


def at(text):
  return datetime.datetime.strptime(text, '%Y-%m-%d %H:%M').replace(tzinfo=UTC)


def entry(version, chromium, platforms=('mac', 'win'), **channels):
  """A release that reached |channels| at those times."""
  times = {c: at(t).strftime('%Y-%m-%dT%H:%M:%SZ')
           for c, t in channels.items()}
  top = next(c for c in release.CHANNELS if c in times)
  out = {'version': version, 'chromium': chromium, 'channel': top,
         'commit': 'abc', 'date': min(times.values()), 'channels': times}
  out.update({p: {'file': 'x'} for p in platforms})
  return out


def manifest(*releases):
  return {'schema': 1, 'releases': list(releases)}


def feeds(chrome=NEW, stable_dates=None):
  """fetch() for Chrome's feeds: |chrome| is the newest stable, with fixes."""
  start = '2027-01-12T18:00:00Z'

  def fetch(url):
    if url == alarm.BLOG_URL:
      return {'feed': {'entry': [{
          'title': {'$t': 'Stable Channel Update for Desktop'},
          'published': {'$t': start},
          'content': {'$t': '<p>The Stable channel has been updated to %s. '
                            'This update includes 5 security fixes.</p>' %
                            chrome}}]}}
    if url == alarm.KEV_URL:
      return {'dateReleased': start, 'vulnerabilities': [
          {'product': 'Chromium V8', 'cveID': 'CVE-2026-1111'}]}
    if 'versionhistory' in url:
      return {'releases': [
          {'version': v, 'fraction': 1, 'serving': {'startTime': start}}
          for v in (chrome, '100.0.1.1')]}
    if 'chromiumdash' in url:
      number = int(url.rsplit('=', 1)[1])
      return {'mstones': [{'stable_date': (stable_dates or {}).get(
          number, '2030-01-01') + 'T00:00:00'}]}
    raise AssertionError(url)

  return fetch


class ReachedTest(unittest.TestCase):

  def test_a_more_tested_channel_counts(self):
    r = entry('20270113.1000', NEW, canary='2027-01-13 10:00',
              stable='2027-01-14 10:00')
    self.assertEqual(at('2027-01-14 10:00'), release.reached(r, 'beta'))
    self.assertEqual(at('2027-01-13 10:00'), release.reached(r, 'canary'))

  def test_not_yet(self):
    self.assertIsNone(release.reached(
        entry('20270113.1000', NEW, canary='2027-01-13 10:00'), 'beta'))

  def test_from_before_the_times_were_kept(self):
    r = {'version': '20261222.2244', 'channel': 'canary',
         'date': '2026-12-22T22:11:40Z'}
    release.put_on(r, 'beta', '2026-12-23T08:00:00Z')
    self.assertEqual('beta', r['channel'])
    self.assertEqual({'canary': '2026-12-22T22:11:40Z',
                      'beta': '2026-12-23T08:00:00Z'}, r['channels'])


class DowngradeTest(unittest.TestCase):

  BETA_AHEAD = manifest(
      entry('20270114.1000', OLD, stable='2027-01-14 10:00'),
      entry('20270118.1000', NEXT, beta='2027-01-18 10:00'))

  def test_a_later_stable_with_an_older_chromium(self):
    found = schedule.downgrades(self.BETA_AHEAD, '20270119.1000', NEW,
                                'stable', ['mac'])
    self.assertEqual(['beta', 'canary'], [f.split()[0] for f in found])

  def test_fine_once_beta_has_a_later_one(self):
    ahead = manifest(*self.BETA_AHEAD['releases'],
                     entry('20270119.1100', NEXT, beta='2027-01-19 11:00'))
    self.assertEqual([], schedule.downgrades(ahead, '20270119.1000', NEW,
                                             'stable', ['mac', 'win']))

  def test_canary_with_an_older_chromium_leaves_beta_alone(self):
    found = schedule.downgrades(self.BETA_AHEAD, '20270119.1000', NEW,
                                'canary', ['win'])
    self.assertEqual(['canary'], [f.split()[0] for f in found])

  def test_a_platform_beta_does_not_have(self):
    self.assertEqual([], schedule.downgrades(
        self.BETA_AHEAD, '20270119.1000', NEW, 'stable', ['android']))

  def test_the_manifest_is_left_alone(self):
    before = json.dumps(self.BETA_AHEAD)
    schedule.downgrades(self.BETA_AHEAD, '20270119.1000', NEW, 'stable',
                        ['mac'])
    self.assertEqual(before, json.dumps(self.BETA_AHEAD))

  def test_urgent_does_not_skip_it(self):
    with self.assertRaisesRegex(release.ReleaseError, 'older Chromium'):
      schedule.check(self.BETA_AHEAD, '20270119.1000', NEW, 'stable', ['mac'],
                     urgent='crash', now=at('2027-01-19 12:00'))


class StableTest(unittest.TestCase):

  VERSION = '20270113.1700'

  def setUp(self):
    folder = tempfile.TemporaryDirectory()
    self.addCleanup(folder.cleanup)
    self.folder = Path(folder.name)
    self.log = self.folder / 'log' / 'urgent.jsonl'
    self.changelog(self.VERSION)
    self.said = []

  def changelog(self, version):
    for name in schedule.CHANGELOGS.values():
      (self.folder / (name + '.json')).write_text(
          json.dumps({'releases': [{'version': version}]}))

  def check(self, now='2027-01-14 12:00', chromium=NEW, fetch=None,
            **options):
    released = options.pop('manifest', None) or manifest(
        entry(self.VERSION, chromium, beta='2027-01-13 18:00'))
    schedule.check(released, self.VERSION, chromium, 'stable',
                   options.pop('platforms', ['mac', 'win']), joins=False,
                   now=at(now), folder=self.folder, fetch=fetch or feeds(),
                   log=self.log, say=self.said.append, **options)

  def refused(self, pattern, **options):
    with self.assertRaisesRegex(release.ReleaseError, pattern):
      self.check(**options)

  def test_ready(self):
    self.check()
    self.assertEqual([], self.said)

  def test_friday(self):
    self.refused('Friday', now='2027-01-15 12:00')

  def test_too_short_on_beta(self):
    self.refused('for 15.0 hours', now='2027-01-14 09:00')

  def test_never_on_beta(self):
    self.refused('never been on beta', manifest=manifest(
        entry(self.VERSION, NEW, canary='2027-01-12 10:00')))

  def test_lacks_security_fixes(self):
    self.refused('lacks the security fixes in Chrome %s' % NEW, chromium=OLD)

  def test_a_feed_that_fails_is_not_up_to_date(self):
    def fetch(url):
      raise alarm.FeedError('HTTP 500')
    self.refused('HTTP 500', fetch=fetch)

  def test_no_changelog(self):
    self.changelog('20270101.1000')
    self.refused('changelog entry for mac, windows')

  def test_urgent_says_and_keeps_why(self):
    self.check(now='2027-01-16 12:00', urgent='sites crash')
    self.assertIn('Saturday', self.said[0])
    kept = json.loads(self.log.read_text())
    self.assertEqual(('sites crash', self.VERSION),
                     (kept['reason'], kept['version']))
    self.assertEqual(1, len(kept['skipped']))

  def test_urgent_needs_a_reason(self):
    self.refused('needs the reason', urgent=' ')

  def test_dry_run_only_says(self):
    self.check(now='2027-01-15 12:00', dry_run=True)
    self.assertIn('Friday', self.said[0])
    self.assertFalse(self.log.exists())

  def test_a_platform_joins_a_stable_release(self):
    self.changelog('none')
    self.check(now='2027-01-15 12:00', platforms=['linux'], manifest=manifest(
        entry(self.VERSION, NEW, stable='2027-01-14 12:00')))

  def test_other_channels_only_compare_chromium(self):
    schedule.check(manifest(), '20270115.1000', NEW, 'beta', ['mac'],
                   now=at('2027-01-15 12:00'), fetch=None)


class TasksTest(unittest.TestCase):

  STABLE = entry('20270106.1700', OLD, beta='2027-01-06 18:00',
                 stable='2027-01-07 12:00')

  def tasks(self, now, *releases, chrome=NEW, main=NEW, milestones=None):
    def missing(chromium):
      old = release.version_key(chromium) < release.version_key(chrome)
      return [{'version': chrome}] if old else []
    # This week's: next week's have the same names.
    out = {}
    for t in schedule.tasks(manifest(self.STABLE, *releases), at(now), main,
                            milestones or {}, missing):
      out.setdefault(t.what, t)
    return out

  def test_a_week_on_time(self):
    done = entry('20270113.1700', NEW, beta='2027-01-13 18:00',
                 stable='2027-01-14 12:00')
    found = self.tasks('2027-01-15 08:00', done)
    self.assertEqual({'done'}, {t.state for t in found.values()})

  def test_seven_days_ahead(self):
    found = schedule.tasks(manifest(self.STABLE), at('2026-12-26 20:00'), NEW,
                           {}, lambda c: [])
    self.assertEqual([(30, 'due')], [(t.due.day, t.state) for t in found])

  def test_stable_is_due_then_late(self):
    beta = entry('20270113.1700', NEW, beta='2027-01-13 18:00')
    found = self.tasks('2027-01-14 08:00', beta)['Stable']
    self.assertEqual('due', found.state)
    self.assertIn('release promote 20270113.1700', found.detail)
    self.assertEqual('late',
                     self.tasks('2027-01-15 08:00', beta)['Stable'].state)

  def test_last_weeks_stable_stays_late(self):
    states = [(t.due.day, t.state) for t in schedule.tasks(
        manifest(self.STABLE), at('2027-01-18 08:00'), NEW, {},
        lambda c: [{'version': NEW}] if c == OLD else [])
              if t.what == 'Stable']
    self.assertEqual([(14, 'late'), (21, 'due')], states)

  def test_stable_can_wait_without_security_fixes(self):
    found = self.tasks('2027-01-15 08:00', chrome=OLD, main=OLD)
    self.assertEqual('optional', found['Stable'].state)

  def test_beta_without_chromes_fixes_is_late_on_thursday(self):
    monday = entry('20270111.1000', OLD, beta='2027-01-11 12:00')
    name = 'Beta with Chrome\'s fixes'
    self.assertEqual('due',
                     self.tasks('2027-01-13 08:00', monday)[name].state)
    self.assertEqual('late',
                     self.tasks('2027-01-14 08:00', monday)[name].state)

  def test_one_desktop_is_not_a_release(self):
    half = entry('20270113.1700', NEW, ('mac',), stable='2027-01-14 12:00')
    self.assertEqual('late',
                     self.tasks('2027-01-15 08:00', half)['Stable'].state)

  def test_nothing_before_the_schedule_starts(self):
    found = schedule.tasks(manifest(self.STABLE), at('2026-12-22 08:00'), NEW,
                           {}, lambda c: [])
    self.assertEqual([], found)

  def test_main_moves(self):
    name = 'main moves to Chromium 161'
    dates = {161: datetime.date(2027, 1, 19)}
    found = self.tasks('2027-01-14 08:00', milestones=dates)[name]
    self.assertEqual((14, 'due'), (found.due.day, found.state))
    self.assertEqual('late', self.tasks('2027-01-15 08:00',
                                        milestones=dates)[name].state)

  def test_the_calendar(self):
    fetch = feeds(stable_dates={161: '2027-01-19', 162: '2027-02-02'})
    self.assertEqual({161: datetime.date(2027, 1, 19)},
                     schedule.upcoming_milestones(
                         NEW, datetime.date(2027, 1, 20), fetch))


class ReminderTest(unittest.TestCase):

  def run_it(self, now, released, webhook='https://x', took=True):
    sent = []
    chrome = feeds(stable_dates={161: '2027-01-19'})

    def fetch(url):
      return released if url == alarm.RELEASES_URL else chrome(url)

    def post(url, text):
      sent.append(text)
      return took

    out = io.StringIO()
    with contextlib.redirect_stdout(out), \
        mock.patch.dict(os.environ, {alarm.WEBHOOK_VARIABLE: webhook}):
      code = release_reminder.run(True, at(now), fetch, post, NEW)
    return code, sent, out.getvalue()

  LATE = manifest(entry('20270106.1700', OLD, stable='2027-01-07 12:00'))

  def test_says_what_is_late(self):
    code, sent, _ = self.run_it('2027-01-15 07:41', self.LATE)
    self.assertEqual((0, 1), (code, len(sent)))
    self.assertIn('Stable, due Thu 14 Jan', sent[0])
    self.assertIn('Chromium 161', sent[0])

  def test_quiet_when_on_time(self):
    code, sent, out = self.run_it('2027-01-12 07:41', self.LATE)
    self.assertEqual((0, []), (code, sent))
    self.assertIn('Nothing is late', out)

  def test_without_a_webhook_it_prints(self):
    code, sent, out = self.run_it('2027-01-15 07:41', self.LATE, webhook='')
    self.assertEqual((0, []), (code, sent))
    self.assertIn('is not set', out)

  def test_the_test_message(self):
    for webhook, took, code, count in (('https://x', True, 0, 1),
                                       ('https://x', False, 1, 1),
                                       ('', True, 1, 0)):
      sent = []
      with contextlib.redirect_stdout(io.StringIO()), \
          mock.patch.dict(os.environ, {alarm.WEBHOOK_VARIABLE: webhook}):
        self.assertEqual(code, release_reminder.send_test(
            lambda url, text: sent.append(text) or took))
      self.assertEqual(count, len(sent))

  def test_problems_fail(self):
    self.assertEqual(1, self.run_it('2027-01-15 07:41', {})[0])
    self.assertEqual(1, self.run_it('2027-01-15 07:41', self.LATE,
                                    took=False)[0])


class CommandLineTest(unittest.TestCase):
  """The commands ask before they change anything."""

  def run_main(self, *args):
    err = io.StringIO()
    with contextlib.redirect_stderr(err), \
        contextlib.redirect_stdout(io.StringIO()):
      code = main(list(args))
    return code, err.getvalue()

  def test_promote(self):
    released = manifest(entry('20270113.1700', NEW, canary='2027-01-13 10:00'))
    with mock.patch.object(release, 'load', return_value=released), \
        mock.patch.object(release, 'fetch_manifest', return_value=released), \
        mock.patch.object(alarm, 'fetch_json', feeds()), \
        mock.patch.object(release, 'write_feeds') as write:
      code, err = self.run_main('release', 'promote', '20270113.1700', '--to',
                                'stable')
    self.assertEqual(1, code)
    self.assertIn('never been on beta', err)
    write.assert_not_called()
    self.assertEqual('canary', released['releases'][0]['channel'])

  def test_urgent_promotion_keeps_when(self):
    released = manifest(entry('20270113.1700', NEW, beta='2027-01-13 10:00'))
    with tempfile.TemporaryDirectory() as folder, \
        mock.patch.object(release, 'load', return_value=released), \
        mock.patch.object(release, 'fetch_manifest', return_value=released), \
        mock.patch.object(alarm, 'fetch_json', feeds()), \
        mock.patch.object(schedule.log_urgent, '__defaults__',
                          (Path(folder) / 'log',)), \
        mock.patch.object(schedule.check, '__defaults__', tuple(
            Path(folder) / 'log' if d == schedule.URGENT_LOG else d
            for d in schedule.check.__defaults__)), \
        mock.patch('compass_tool.cli.promote_android'), \
        mock.patch('compass_tool.cli.prune_symbols'), \
        mock.patch.object(release, 'promote_on_github'), \
        mock.patch.object(release, 'upload') as upload, \
        mock.patch.object(release, 'write_feeds', return_value=[]):
      code, err = self.run_main('release', 'promote', '20270113.1700',
                                '--urgent', 'sites crash')
      self.assertIn('sites crash', (Path(folder) / 'log').read_text())
    self.assertEqual((0, ''), (code or 0, err))
    upload.assert_called_once()
    self.assertEqual('stable', released['releases'][0]['channel'])
    self.assertEqual({'beta', 'stable'},
                     set(released['releases'][0]['channels']))

  def test_play_production(self):
    released = manifest()
    with mock.patch.object(release, 'fetch_manifest', return_value=released), \
        mock.patch.object(play, 'promote') as promote:
      for where in (['--channel', 'stable'], ['--track', 'production']):
        code, err = self.run_main('play', 'promote', '--version',
                                  '20270113.1700', *where)
        self.assertEqual(1, code)
        self.assertIn('releases.json has no', err)
    promote.assert_not_called()


if __name__ == '__main__':
  unittest.main()
