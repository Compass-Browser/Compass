# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import contextlib
import copy
import datetime
import io
import os
import sys
import tempfile
import unittest
import urllib.error
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import chrome_release_alarm as alarm  # noqa: E402

WEBHOOK = 'https://discord.com/api/webhooks/123/not-a-real-token'


def at(day, hour=0):
  return datetime.datetime(2026, 3, day, hour, tzinfo=datetime.timezone.utc)


def stamp(time):
  return time.strftime('%Y-%m-%dT%H:%M:%S.123456Z')


def served(version, day, fraction=1):
  return {'version': version, 'fraction': fraction,
          'serving': {'startTime': stamp(at(day))}}


def post(versions, day, fixes=0, cves=(), extra='',
         title='Stable Channel Update for Desktop'):
  body = '<p>The Stable channel has been updated to %s for Windows/Mac' % (
      versions)
  body += ' and %s for Linux.</p>' % versions.split('/')[0]
  if fixes:
    body += ('<h3>Security Fixes and Rewards</h3><p>This update includes '
             '<a href="x">%d</a> security fixes.</p>' % fixes)
  body += ''.join('<p>[N/A] High %s: Use after free.</p>' % c for c in cves)
  return {
      'title': {'$t': title},
      'published': {'$t': '2026-03-%02dT10:00:00.000-08:00' % day},
      'content': {'$t': body + extra},
      'link': [{'rel': 'alternate',
                'href': 'https://chromereleases.googleblog.com/2026/03/'
                        'stable-%d.html' % day}],
  }


class Feeds:
  """Compass is on 150.0.1000.10; Chrome shipped .20 with fixes on March 5."""

  def __init__(self, compass='150.0.1000.10'):
    self.releases = {'releases': [
        {'version': '20260301.1200', 'channel': 'stable', 'chromium': compass,
         'mac': {'file': 'a'}, 'win': {'file': 'b'}}]}
    self.history = {'releases': [served('150.0.1000.20', 5),
                                 served('150.0.1000.10', 1)]}
    self.blog = {'feed': {'entry': [
        post('150.0.1000.20/.21', 5, 2, ['CVE-2026-1001', 'CVE-2026-1002']),
        post('150.0.1000.10/.11', 1, 1, ['CVE-2026-1000'])]}}
    self.kev = {'dateReleased': stamp(at(1)), 'vulnerabilities': [
        {'cveID': 'CVE-2025-0001', 'product': 'Chromium V8'}]}
    self.down = set()

  def fetch(self, url):
    for name, start in (('releases', alarm.RELEASES_URL),
                        ('blog', alarm.BLOG_URL), ('kev', alarm.KEV_URL),
                        ('history', 'https://versionhistory.')):
      if url.startswith(start):
        if name in self.down:
          raise alarm.FeedError('HTTP 500')
        return copy.deepcopy(getattr(self, name))
    raise AssertionError(url)

  def chrome(self, version, day, fraction=1, **kwargs):
    self.history['releases'].insert(0, served(version, day, fraction))
    self.blog['feed']['entry'].insert(0, post(version, day, **kwargs))

  def check(self, now, **kwargs):
    return alarm.check(now, fetch=self.fetch, **kwargs)


class CheckTest(unittest.TestCase):

  def one(self, feeds, now, **kwargs):
    targets, problems = feeds.check(now, **kwargs)
    self.assertEqual([], problems)
    return targets[0]

  def test_up_to_date(self):
    for version in ('150.0.1000.20', '150.0.1000.21', '151.0.1100.5'):
      with self.subTest(version=version):
        target = self.one(Feeds(version), at(20))
        self.assertEqual([], target['missing'])
        self.assertFalse(target['alert'])

  def test_behind_alerts_after_the_limit(self):
    self.assertFalse(self.one(Feeds(), at(7, 23))['alert'])
    self.assertTrue(self.one(Feeds(), at(8, 1))['alert'])
    self.assertFalse(self.one(Feeds(), at(8, 1), days=5)['alert'])

  def test_two_missed_releases_count_from_the_first(self):
    feeds = Feeds()
    feeds.chrome('150.0.1000.30', 9, fixes=5)
    target = self.one(feeds, at(10, 1))
    self.assertEqual(['150.0.1000.20', '150.0.1000.30'],
                     [m['version'] for m in target['missing']])
    self.assertEqual(5, target['lag'].days)
    self.assertTrue(target['alert'])

  def test_release_without_security_fixes_does_not_count(self):
    feeds = Feeds('150.0.1000.20')
    feeds.chrome('150.0.1000.30', 9)
    feeds.chrome('150.0.1000.40', 15, fixes=1)
    target = self.one(feeds, at(16, 1))
    self.assertEqual(['150.0.1000.40'], [m['version']
                                         for m in target['missing']])
    self.assertFalse(target['alert'])

  def test_small_fraction(self):
    feeds = Feeds('150.0.1000.20')
    feeds.chrome('151.0.1100.5', 9, fraction=0.005, fixes=9,
                 cves=['CVE-2026-2000'])
    self.assertEqual([], self.one(feeds, at(20))['missing'])
    self.assertTrue(self.one(feeds, at(20), min_fraction=0.001)['alert'])
    # The lag starts when the release goes wide.
    feeds.history['releases'].insert(0, served('151.0.1100.5', 19, 0.5))
    self.assertEqual(1, self.one(feeds, at(20))['lag'].days)
    # An exploited bug counts at any fraction, at once.
    del feeds.history['releases'][0]
    feeds.kev['vulnerabilities'].append(
        {'cveID': 'CVE-2026-2000', 'product': 'Chromium V8'})
    self.assertTrue(self.one(feeds, at(9, 1))['alert'])

  def test_exploited_according_to_the_blog(self):
    feeds = Feeds('150.0.1000.20')
    feeds.chrome('150.0.1000.30', 9, fixes=1, cves=['CVE-2026-3000'],
                 extra='<p>Google is aware that an exploit for CVE-2026-3000 '
                       'exists in the wild.</p>')
    target = self.one(feeds, at(9, 1))
    self.assertTrue(target['alert'])
    self.assertEqual(['CVE-2026-3000'], target['missing'][0]['exploited_cves'])

  def test_not_exploited(self):
    feeds = Feeds('150.0.1000.20')
    feeds.chrome('150.0.1000.30', 9, fixes=1,
                 extra='<p>We are not aware of exploits in the wild.</p>')
    self.assertFalse(self.one(feeds, at(9, 1))['alert'])

  def test_other_desktop_posts_are_ignored(self):
    feeds = Feeds('150.0.1000.20')
    feeds.blog['feed']['entry'].insert(0, post(
        '152.0.1200.3', 9, 4, title='Early Stable Update for Desktop'))
    self.assertEqual([], self.one(feeds, at(20))['missing'])

  def test_channels_get_the_more_tested_releases(self):
    feeds = Feeds()
    feeds.releases['releases'] += [
        {'version': '20260201.1200', 'channel': 'beta',
         'chromium': '149.0.900.1', 'mac': {'file': 'a'}},
        {'version': '20260306.1200', 'channel': 'canary',
         'chromium': '150.0.1000.20', 'mac': {'file': 'a'}}]
    got = {(t['channel'], t['platform']): t['compass']
           for t in feeds.check(at(8))[0]}
    self.assertEqual('20260301.1200', got['beta', 'mac'])
    self.assertEqual('20260306.1200', got['canary', 'mac'])
    self.assertEqual('20260301.1200', got['canary', 'win'])

  def test_history_pages(self):
    feeds = Feeds()
    pages = [{'releases': [served('150.0.1000.20', 5)],
              'nextPageToken': 'a+b='},
             {'releases': [served('150.0.1000.10', 1)]}]
    urls = []

    def fetch(url):
      urls.append(url)
      return pages[len(urls) - 1]

    history = alarm.fetch_history('mac', '150.0.1000.10', at(8), fetch)
    self.assertEqual(2, len(history))
    self.assertTrue(urls[1].endswith('&page_token=a%2Bb%3D'))


class FailureTest(unittest.TestCase):

  def assert_not_up_to_date(self, feeds, problem, now=at(20)):
    targets, problems = feeds.check(now)
    self.assertTrue(any(problem in p for p in problems), problems)
    self.assertFalse(any(t['missing'] == [] for t in targets), targets)
    self.assertNotIn('has every', alarm.summary(targets, problems))

  def test_malformed_feeds(self):
    names = {'releases': 'releases.json', 'history': 'version history',
             'blog': 'blog'}
    for name, problem in names.items():
      for bad in (None, [], {}, 'text', {'releases': []}, {'releases': [1]},
                  {'releases': [{}]}, {'feed': {}}, {'feed': {'entry': [{}]}}):
        with self.subTest(name=name, bad=bad):
          feeds = Feeds('150.0.1000.20')
          setattr(feeds, name, bad)
          self.assert_not_up_to_date(feeds, problem)

  def test_feed_down(self):
    for name in ('releases', 'history', 'blog'):
      with self.subTest(name=name):
        feeds = Feeds('150.0.1000.20')
        feeds.down = {name}
        self.assert_not_up_to_date(feeds, 'HTTP 500')

  def test_kev_down_still_reports_the_lag(self):
    for bad in (None, {}, {'dateReleased': stamp(at(1)),
                           'vulnerabilities': [{'cveID': 'x'}]}):
      feeds = Feeds()
      feeds.kev = bad
      targets, problems = feeds.check(at(20))
      self.assertTrue(targets[0]['alert'])
      self.assertTrue(problems[0].startswith('CISA KEV'))

  def test_changed_fields(self):
    feeds = Feeds('150.0.1000.20')
    for release in feeds.history['releases']:
      release['share'] = release.pop('fraction')
    self.assert_not_up_to_date(feeds, 'fraction')
    feeds = Feeds('150.0.1000.20')
    for entry in feeds.blog['feed']['entry']:
      entry['content']['$t'] = 'Chrome 150.0.1000.20 is out.'
    self.assert_not_up_to_date(feeds, 'no post says what it fixes')

  def test_stopped_feeds(self):
    now = at(20) + datetime.timedelta(days=60)
    _, problems = Feeds('150.0.1000.20').check(now)
    self.assertEqual(4, len(problems), problems)  # mac, win, blog, KEV.

  def test_release_the_blog_does_not_have(self):
    feeds = Feeds('150.0.1000.20')
    feeds.history['releases'].insert(0, served('150.0.1000.40', 9))
    self.assertEqual([], feeds.check(at(9, 12))[1])
    self.assertIn('no post found for 150.0.1000.40', feeds.check(at(11))[1][0])


class SendTest(unittest.TestCase):

  def setUp(self):
    directory = tempfile.TemporaryDirectory()
    self.addCleanup(directory.cleanup)
    self.state = os.path.join(directory.name, 'state.json')
    self.sent = []
    self.accept = True

  def run_at(self, feeds, now, send=True, webhook=WEBHOOK):
    """How many messages the run sent, its exit code and its output."""
    def fake_post(url, message):
      if self.accept:
        self.sent.append(message)
      return self.accept

    args = alarm.parse_args(['--state', self.state] +
                            (['--send'] if send else []))
    before, out = len(self.sent), io.StringIO()
    with mock.patch.dict(os.environ, {alarm.WEBHOOK_VARIABLE: webhook}), \
         contextlib.redirect_stdout(out):
      code = alarm.run(args, now, feeds.fetch, fake_post)
    return len(self.sent) - before, code, out.getvalue()

  def test_does_not_repeat(self):
    feeds = Feeds()
    self.assertEqual(0, self.run_at(feeds, at(7))[0])
    self.assertEqual((1, 0), self.run_at(feeds, at(8, 1))[:2])
    self.assertEqual(0, self.run_at(feeds, at(8, 2))[0])
    self.assertEqual(0, self.run_at(feeds, at(9, 0))[0])
    self.assertEqual(1, self.run_at(feeds, at(9, 1))[0])  # A day later.
    feeds.chrome('150.0.1000.30', 9, fixes=5, cves=['CVE-2026-4000'])
    self.assertEqual(1, self.run_at(feeds, at(9, 2))[0])  # A new version.
    self.assertEqual(0, self.run_at(feeds, at(9, 3))[0])
    feeds.kev['vulnerabilities'].append(
        {'cveID': 'CVE-2026-4000', 'product': 'Chromium V8'})
    self.assertEqual(1, self.run_at(feeds, at(9, 4))[0])  # Now exploited.
    self.assertEqual(0, self.run_at(feeds, at(9, 5))[0])

  def test_alerts_again_after_catching_up(self):
    feeds = Feeds()
    self.assertEqual(1, self.run_at(feeds, at(8, 1))[0])
    feeds.releases['releases'][0]['chromium'] = '150.0.1000.20'
    self.assertEqual(0, self.run_at(feeds, at(8, 2))[0])
    self.assertEqual({}, alarm.load_state(self.state))

  def test_unsent_message_is_tried_again(self):
    self.accept = False
    self.assertEqual((0, 1), self.run_at(Feeds(), at(8, 1))[:2])
    self.accept = True
    self.assertEqual((1, 0), self.run_at(Feeds(), at(8, 2))[:2])

  def test_problems_fail_the_run_and_are_sent_once_a_day(self):
    feeds = Feeds()
    self.assertEqual(1, self.run_at(feeds, at(8, 1))[0])
    feeds.down = {'blog'}
    self.assertEqual((1, 1), self.run_at(feeds, at(8, 2))[:2])
    self.assertEqual((0, 1), self.run_at(feeds, at(8, 3))[:2])
    feeds.down = set()
    self.assertEqual((0, 0), self.run_at(feeds, at(8, 4))[:2])

  def test_damaged_state(self):
    for text in ('', '[]', '{"sent": 5}', '{"sent": "2030-01-01T00:00:00Z"}'):
      with open(self.state, 'w', encoding='utf-8') as f:
        f.write(text)
      self.assertEqual(1, self.run_at(Feeds(), at(8, 1))[0], text)

  def test_only_prints_without_send_or_webhook(self):
    for send, webhook, why in ((False, WEBHOOK, 'dry run'),
                               (True, '', 'is not set')):
      sent, code, out = self.run_at(Feeds(), at(8, 1), send, webhook)
      self.assertEqual((0, 0), (sent, code))
      self.assertIn(why, out)
      self.assertIn('behind', out)
      self.assertNotIn(WEBHOOK, out)
    self.assertEqual({}, alarm.load_state(self.state))


class MessageTest(unittest.TestCase):

  def test_escape(self):
    self.assertEqual(r'\@everyone \<\@1\> \*\*x\*\* \[a\]\(b\)',
                     alarm.escape('@everyone\n<@1> **x** [a](b)'))

  def test_hostile_text_does_not_reach_the_message(self):
    feeds = Feeds()
    entry = feeds.blog['feed']['entry'][0]
    entry['title']['$t'] += ' @everyone'
    entry['content']['$t'] += '<p>@everyone $(id) `id` **x**</p>'
    entry['link'][0]['href'] = 'https://evil.example/2026/03/a.html'
    targets, problems = feeds.check(at(9))
    text = alarm.alert_message(targets) + alarm.summary(targets, problems)
    self.assertIn('150.0.1000.20', text)
    for bad in ('@', '$(', '`', 'evil'):
      self.assertNotIn(bad, text)

  def test_fits_in_a_discord_message(self):
    feeds = Feeds()
    for n in range(30, 70):
      feeds.chrome('150.0.1000.%d' % n, 9, fixes=400)
    message = alarm.alert_message(feeds.check(at(12))[0])
    self.assertLessEqual(len(message), 2000)
    self.assertIn('150.0.1000.69', message)
    self.assertIn('and 35 more', message)

  def test_post_never_prints_the_webhook(self):
    errors = (urllib.error.HTTPError(WEBHOOK, 404, WEBHOOK, None, None),
              urllib.error.URLError(WEBHOOK), ValueError(WEBHOOK))
    for error in errors:
      opener = mock.Mock()
      opener.open.side_effect = error
      out = io.StringIO()
      with mock.patch('urllib.request.build_opener', return_value=opener), \
           contextlib.redirect_stdout(out):
        self.assertFalse(alarm.post_to_discord(WEBHOOK, 'x'))
      self.assertNotIn('not-a-real-token', out.getvalue())
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
      self.assertFalse(alarm.post_to_discord('https://evil.example/abc', 'x'))
    self.assertNotIn('evil', out.getvalue())

  def test_post_pings_nobody(self):
    opener = mock.MagicMock()
    with mock.patch('urllib.request.build_opener', return_value=opener):
      self.assertTrue(alarm.post_to_discord(WEBHOOK, 'hello'))
    request = opener.open.call_args[0][0]
    self.assertIn(b'"allowed_mentions": {"parse": []}', request.data)


if __name__ == '__main__':
  unittest.main()
