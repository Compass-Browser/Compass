#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Says when a released Compass lacks security fixes Chrome stable has.

  chrome_release_alarm.py [--days 3] [--min-fraction 0.05] [--state FILE]
                          [--send]

Compares the Chromium version of the newest Compass on each channel and
platform (releases.json on the update server) with Chrome's stable releases
(VersionHistory API), what they fixed (the Chrome Releases blog) and which
of those bugs are being exploited (the blog and CISA's KEV catalog).

The lag counts from the first Chrome release with security fixes that we
lack, not from the latest. It alerts after --days, or at once when a missing
fix is for an exploited bug. Without --send it only prints. With --send it
posts to the Discord webhook in $CHROME_ALARM_WEBHOOK, if set, and records
that in --state so that it doesn't repeat itself (should_send).

Exits with 1 when a feed can't be read or no longer looks as expected: that
is never "up to date". An alert alone exits with 0.

Not covered: iOS (Compass uses the system's WebKit there), and platforms
releases.json doesn't list (Linux and Android today).

The hourly workflow (.github/workflows/chrome-release-alarm.yml) runs it.
Everything downloaded is data: only versions, numbers, dates, CVE ids and
blog links that match a strict pattern reach the output.
"""

import argparse
import datetime
import html
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request

RELEASES_URL = 'https://updates.compassbrowser.org/releases.json'
HISTORY_URL = ('https://versionhistory.googleapis.com/v1/chrome/platforms/%s/'
               'channels/stable/versions/all/releases'
               '?order_by=version%%20desc&page_size=100')
BLOG_URL = ('https://chromereleases.googleblog.com/feeds/posts/default/-/'
            'Stable%20updates/Desktop%20Update?alt=json&max-results=25')
KEV_URL = ('https://www.cisa.gov/sites/default/files/feeds/'
           'known_exploited_vulnerabilities.json')
WEBHOOK_VARIABLE = 'CHROME_ALARM_WEBHOOK'

# releases.json's platform key: VersionHistory's name.
PLATFORMS = {'mac': 'mac', 'win': 'win64', 'linux': 'linux',
             'android': 'android'}
# As in compass_tool/release.py: a channel also gets the releases of the
# channels before it.
CHANNELS = ('stable', 'beta', 'canary')

MAX_BYTES = 40 * 1024 * 1024
MAX_PAGES = 10
# A feed whose newest entry is older than this has stopped (Chrome's longest
# pause, around the new year, is about three weeks).
STALE = datetime.timedelta(days=30)
# How long a widely served Chrome version may go without a blog post.
POST_GRACE = datetime.timedelta(days=1)
DAY = datetime.timedelta(days=1)

VERSION = re.compile(r'\d{1,4}\.\d{1,4}\.\d{1,6}\.\d{1,6}\Z')
# "159.0.8154.112/.113" or "158.0.8127.107 /.108".
POST_VERSIONS = re.compile(
    r'(?<![\d.])(\d{2,4}\.\d{1,4}\.\d{4,6})\.(\d{1,6})(?:\s*/\s*\.(\d{1,6}))?'
    r'(?![\d])')
CVE = re.compile(r'CVE-\d{4}-\d{4,7}')
COMPASS_VERSION = re.compile(r'\d{8}\.\d{4}\Z')
POST_LINK = re.compile(
    r'https?://chromereleases\.googleblog\.com(/\d{4}/\d\d/[\w-]+\.html)\Z',
    re.ASCII)
EXPLOITED = re.compile(r'in the wild|actively exploited|active exploitation',
                       re.I)
NOT_EXPLOITED = re.compile(r'\b(?:not aware|unaware|no evidence|no reports?|'
                           r'no known)\b', re.I)
WEBHOOK = re.compile(r'https://(?:\w+\.)?discord(?:app)?\.com/api/'
                     r'(?:v\d+/)?webhooks/\d+/[\w-]+\Z', re.ASCII)


class FeedError(Exception):
  """A feed that can't be read or doesn't look as expected."""


# --- Reading the feeds


class _NoRedirect(urllib.request.HTTPRedirectHandler):

  def redirect_request(self, *args, **kwargs):
    return None


def fetch_json(url, attempts=3):
  # The update server's CDN turns away Python's default User-Agent.
  request = urllib.request.Request(url, headers={'User-Agent': 'compass-tools'})
  for attempt in range(attempts):
    if attempt:
      time.sleep(5 * attempt)
    try:
      with urllib.request.urlopen(request, timeout=30) as response:
        data = response.read(MAX_BYTES + 1)
      if len(data) > MAX_BYTES:
        raise FeedError('larger than %d bytes' % MAX_BYTES)
      return json.loads(data.decode('utf-8'))
    except urllib.error.HTTPError as e:
      error = 'HTTP %d' % e.code
    except (OSError, ValueError) as e:
      error = type(e).__name__
  raise FeedError('no valid JSON after %d attempts (%s)' % (attempts, error))


def version_key(version):
  return tuple(int(part) for part in version.split('.'))


def check_version(value):
  if not isinstance(value, str) or not VERSION.match(value):
    raise FeedError('a Chromium version has an unexpected form')
  return value


def parse_time(value):
  """An ISO 8601 time with a zone, to the second."""
  match = re.match(r'(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)(?:\.\d+)?'
                   r'(Z|[+-]\d\d:\d\d)\Z', value if isinstance(value, str)
                   else '')
  if not match:
    raise FeedError('a time has an unexpected form')
  zone = '+00:00' if match.group(2) == 'Z' else match.group(2)
  try:
    parsed = datetime.datetime.fromisoformat(match.group(1) + zone)
  except ValueError:
    raise FeedError('a time has an unexpected form') from None
  return parsed.astimezone(datetime.timezone.utc)


def items(data, *path):
  """The non-empty list of objects at |path| in |data|."""
  for key in path:
    data = data.get(key) if isinstance(data, dict) else None
  if (not isinstance(data, list) or not data or
      not all(isinstance(item, dict) for item in data)):
    raise FeedError('no list of objects at "%s"' % '.'.join(path))
  return data


def parse_releases(data):
  """[{channel, platform, compass, chromium}]: what each channel's users
  get today on each platform."""
  releases = items(data, 'releases')
  for release in releases:
    if (not isinstance(release.get('version'), str) or
        not COMPASS_VERSION.match(release['version'])):
      raise FeedError('a Compass version has an unexpected form')
    if release.get('channel') not in CHANNELS:
      raise FeedError('a release has an unknown channel')
    check_version(release.get('chromium'))
  targets = []
  for index, channel in enumerate(CHANNELS):
    for platform in PLATFORMS:
      served = [r for r in releases
                if r.get(platform) and r['channel'] in CHANNELS[:index + 1]]
      if served:
        newest = max(served, key=lambda r: version_key(r['version']))
        targets.append({'channel': channel, 'platform': platform,
                        'compass': newest['version'],
                        'chromium': newest['chromium']})
  if not targets:
    raise FeedError('no release for a known platform')
  return targets


def parse_history(data):
  """[{version, fraction, start}] of one page of the VersionHistory API."""
  out = []
  for release in items(data, 'releases'):
    fraction = release.get('fraction')
    if (isinstance(fraction, bool) or not isinstance(fraction, (int, float)) or
        not 0 <= fraction <= 1):
      raise FeedError('a release has no valid fraction')
    serving = release.get('serving')
    out.append({
        'version': check_version(release.get('version')),
        'fraction': fraction,
        'start': parse_time(serving.get('startTime')
                            if isinstance(serving, dict) else None),
    })
  return out


def fetch_history(platform, oldest, now, fetch):
  """Chrome's stable releases on |platform|, back to |oldest| or before."""
  url = HISTORY_URL % PLATFORMS[platform]
  out, token = [], ''
  for _ in range(MAX_PAGES):
    data = fetch(url + ('&page_token=' + token if token else ''))
    out += parse_history(data)
    token = data.get('nextPageToken') or ''
    if min(version_key(r['version']) for r in out) <= version_key(oldest):
      break
    if not token:
      raise FeedError('it ends before the version Compass has')
    if not isinstance(token, str) or not re.match(r'[\w=%+/.-]+\Z', token,
                                                 re.ASCII):
      raise FeedError('the next page has an unexpected form')
    token = urllib.request.quote(token, safe='')
  else:
    raise FeedError('the version Compass has is not in %d pages' % MAX_PAGES)
  if now - max(r['start'] for r in out) > STALE:
    raise FeedError('nothing new for %d days' % STALE.days)
  return out


def parse_post(entry):
  """A stable desktop post, or None for another kind of post."""
  def text(key):
    value = entry.get(key)
    value = value.get('$t') if isinstance(value, dict) else None
    if not isinstance(value, str):
      raise FeedError('a post has no %s' % key)
    return value

  if re.search(r'extended|early|beta|dev\b', text('title'), re.I):
    return None
  # Block tags end a sentence, so that a CVE's own line stays apart.
  body = re.sub(r'</?(?:p|div|li|br|h\d|tr)\b[^>]*>', '\n', text('content'),
                flags=re.I)
  body = html.unescape(re.sub(r'<[^>]*>', ' ', body)).replace('\xa0', ' ')
  match = POST_VERSIONS.search(body)
  if not match:
    raise FeedError('a stable post names no version')
  numbers = [int(n) for n in match.groups()[1:] if n]
  low, high = ('%s.%d' % (match.group(1), n)
               for n in (min(numbers), max(numbers)))
  cves = set(CVE.findall(body))
  count = re.search(r'includes?\s+(\d{1,5})\s+security\s+fix', body, re.I)
  fixes = max(int(count.group(1)) if count else 0, len(cves))
  exploited, named = False, set()
  for sentence in re.split(r'\n|(?<=[.!?])\s+(?=[A-Z])', body):
    if EXPLOITED.search(sentence) and not NOT_EXPLOITED.search(sentence):
      exploited = True
      named |= set(CVE.findall(sentence))
  link = ''
  for candidate in entry.get('link') or []:
    if isinstance(candidate, dict) and candidate.get('rel') == 'alternate':
      found = POST_LINK.match(str(candidate.get('href')))
      if found:
        link = 'https://chromereleases.googleblog.com' + found.group(1)
  return {
      'low': check_version(low), 'high': check_version(high),
      'published': parse_time(text('published')),
      # A post with the section but no count we can read still has fixes.
      'security': bool(fixes or exploited or
                       re.search(r'security fixes', body, re.I)),
      'fixes': fixes, 'cves': cves, 'exploited': exploited,
      'exploited_cves': named, 'link': link,
  }


def parse_blog(data, now):
  """The blog's stable desktop posts, oldest version first. Android has the
  same fixes as the desktop version (its posts say so)."""
  posts = [p for p in map(parse_post, items(data, 'feed', 'entry')) if p]
  if not posts:
    raise FeedError('no stable desktop post')
  if not any(p['fixes'] for p in posts):
    raise FeedError('no post says what it fixes')
  if now - max(p['published'] for p in posts) > STALE:
    raise FeedError('nothing new for %d days' % STALE.days)
  return sorted(posts, key=lambda p: version_key(p['low']))


def parse_kev(data, now):
  """The CVE ids CISA knows to be exploited."""
  entries = items(data, 'vulnerabilities')
  if now - parse_time(data.get('dateReleased')) > STALE:
    raise FeedError('nothing new for %d days' % STALE.days)
  if not any('chrom' in str(e.get('product')).lower() and
             CVE.fullmatch(str(e.get('cveID'))) for e in entries):
    raise FeedError('no Chromium entry')
  # Every product's: a CVE that a Chrome post names is Chrome's too, even
  # when CISA files it under the library it is in.
  return {e['cveID'] for e in entries if CVE.fullmatch(str(e.get('cveID')))}


# --- Comparing


def missing_releases(chromium, history, posts, kev, min_fraction):
  """Chrome's security releases newer than |chromium| on a platform with
  |history|, each with when it started ("since")."""
  out = []
  for post in posts:
    if version_key(post['low']) <= version_key(chromium):
      continue
    exploited_cves = post['exploited_cves'] | (post['cves'] & kev)
    exploited = post['exploited'] or bool(exploited_cves)
    if not (post['security'] or exploited):
      continue
    served = [r for r in history
              if version_key(post['low']) <= version_key(r['version']) <=
              version_key(post['high'])]
    # A test on a few users is not a release yet, unless the bug is exploited.
    wide = [r for r in served if r['fraction'] >= min_fraction]
    if served and not wide and not exploited:
      continue
    starts = [r['start'] for r in (wide or served)]
    out.append({
        'version': post['low'], 'fixes': post['fixes'], 'link': post['link'],
        'since': min(starts) if starts else post['published'],
        'exploited': exploited, 'exploited_cves': sorted(exploited_cves),
    })
  return out


def unannounced(history, posts, now):
  """A version most users have had for a day that is newer than any post:
  then the blog, or how we read it, has a gap."""
  newest = max(version_key(p['high']) for p in posts)
  found = [r['version'] for r in history
           if r['fraction'] >= 0.5 and now - r['start'] > POST_GRACE and
           version_key(r['version']) > newest]
  return max(found, key=version_key) if found else None


def check(now, days=3.0, min_fraction=0.05, fetch=fetch_json):
  """(targets, problems). Each target has "missing" (None when it couldn't be
  checked), "lag" and "alert"."""
  problems = []

  def read(name, function):
    try:
      return function()
    except FeedError as e:
      problems.append('%s: %s' % (name, e))
    except (AttributeError, KeyError, TypeError, ValueError,
            OverflowError) as e:
      problems.append('%s: unexpected content (%s)' % (name,
                                                       type(e).__name__))
    return None

  targets = read('Compass releases.json',
                 lambda: parse_releases(fetch(RELEASES_URL))) or []
  posts = read('Chrome Releases blog', lambda: parse_blog(fetch(BLOG_URL), now))
  kev = read('CISA KEV', lambda: parse_kev(fetch(KEV_URL), now))
  histories = {}
  for platform in PLATFORMS:
    versions = [t['chromium'] for t in targets if t['platform'] == platform]
    if versions:
      histories[platform] = read(
          'Chrome version history (%s)' % platform,
          lambda: fetch_history(platform, min(versions, key=version_key), now,
                                fetch))
  if posts:
    for platform, history in histories.items():
      version = (unannounced(history, posts, now)
                 if history and platform != 'android' else None)
      if version:
        problems.append('Chrome Releases blog: no post found for %s, which '
                        'most %s users have' % (version, platform))

  for target in targets:
    target.update(missing=None, lag=None, alert=False)
    history = histories.get(target['platform'])
    if posts is None or history is None:
      continue
    missing = missing_releases(target['chromium'], history, posts,
                               kev or set(), min_fraction)
    target['missing'] = missing
    if missing:
      target['lag'] = max(now - min(m['since'] for m in missing),
                          datetime.timedelta())
      target['alert'] = (target['lag'] >= datetime.timedelta(days=days) or
                         any(m['exploited'] for m in missing))
  return targets, problems


# --- Not repeating


def load_state(path):
  """What was last sent. A lost or damaged file only costs one more message."""
  try:
    with open(path, encoding='utf-8') as f:
      state = json.load(f)
  except (OSError, ValueError):
    return {}
  return state if isinstance(state, dict) else {}


def save_state(path, state):
  temporary = path + '.tmp'
  with open(temporary, 'w', encoding='utf-8') as f:
    json.dump(state, f, indent=2, sort_keys=True)
  os.replace(temporary, path)


def sent_within(state, now, hours):
  try:
    age = now - parse_time(state.get('sent'))
  except (FeedError, AttributeError):
    return False
  # Half an hour less: scheduled runs don't start on the minute.
  return (datetime.timedelta() <= age <
          datetime.timedelta(hours=hours) - datetime.timedelta(minutes=30))


def describe(targets):
  """The part of the state that says what an alert was about."""
  alerting = [t for t in targets if t['alert']]
  missing = [m for t in alerting for m in t['missing']]
  return {
      'targets': sorted('%s/%s' % (t['channel'], t['platform'])
                        for t in alerting),
      'chrome': sorted({m['version'] for m in missing}, key=version_key),
      'exploited': sorted({c for m in missing for c in m['exploited_cves']} |
                          {m['version'] for m in missing if m['exploited']}),
  }


def should_send(about, state, now, hours):
  """An alert goes out when a channel or platform crosses the limit, when
  Chrome ships another fix we lack, when a missing fix turns out to be
  exploited, and otherwise once a day."""
  if not about['targets']:
    return False
  if not sent_within(state, now, hours):
    return True
  for key, values in about.items():
    known = state.get(key)
    if not isinstance(known, list) or any(v not in known for v in values):
      return True
  return False


# --- Saying it


def escape(text):
  """|text| on one line, without Discord formatting or mentions."""
  text = re.sub(r'\s+', ' ', str(text))
  return re.sub(r'([\\*_~`|<>\[\]()#@:])', r'\\\1', text)


def groups(targets):
  """Targets with the same Compass release and the same gap, together."""
  out = {}
  for t in targets:
    missing = (None if t['missing'] is None
               else tuple(m['version'] for m in t['missing']))
    out.setdefault((t['compass'], missing), []).append(t)
  return list(out.values())


def names(group, key):
  return ', '.join(dict.fromkeys(t[key] for t in group))


def days_text(lag):
  return '%.1f days' % (lag / DAY)


def alert_message(targets):
  alerting = [t for t in targets if t['alert']]
  releases = {}
  for m in (m for t in alerting for m in t['missing']):
    if (m['version'] not in releases or
        m['since'] < releases[m['version']]['since']):
      releases[m['version']] = m
  releases = sorted(releases.values(), key=lambda m: version_key(m['version']))
  exploited = any(m['exploited'] for m in releases)
  lines = ['**Compass lacks a Chrome fix for an exploited bug**' if exploited
           else '**Compass is behind on Chrome security fixes**']
  for group in groups(alerting):
    first = group[0]
    lines.append('- %s %s (%s), Chromium %s: %s behind' % (
        escape(names(group, 'channel')), escape(first['compass']),
        escape(names(group, 'platform')), escape(first['chromium']),
        days_text(max(t['lag'] for t in group))))
  lines.append('Chrome stable releases it lacks:')
  # The exploited ones first, then the newest, if they don't all fit.
  shown = sorted(releases, key=lambda m: (m['exploited'],
                                          version_key(m['version'])))[-6:]
  for m in sorted(shown, key=lambda m: version_key(m['version'])):
    line = '- %s, %s' % (escape(m['version']), m['since'].date().isoformat())
    if m['fixes']:
      line += ', %d security fix%s' % (m['fixes'],
                                       '' if m['fixes'] == 1 else 'es')
    if m['exploited']:
      line += ', **exploited**'
      if m['exploited_cves']:
        line += ' ' + escape(', '.join(m['exploited_cves'][:5]))
    if m['link']:
      line += ' <%s>' % m['link']
    lines.append(line)
  if len(shown) < len(releases):
    lines.append('- and %d more' % (len(releases) - len(shown)))
  return '\n'.join(lines)[:2000]


def problem_message(problems):
  return '\n'.join(['**The Chrome release alarm can\'t check everything**'] +
                   ['- ' + escape(p) for p in problems])[:2000]


def summary(targets, problems):
  lines = []
  for group in groups(targets):
    first = group[0]
    head = '%s %s (%s), Chromium %s: ' % (
        names(group, 'channel'), first['compass'], names(group, 'platform'),
        first['chromium'])
    if first['missing'] is None:
      lines.append(head + 'NOT CHECKED, see the problems below')
    elif not first['missing']:
      lines.append(head + 'has every security fix Chrome stable has')
    else:
      lines.append(head + '%s behind, %d security release%s missing%s' % (
          days_text(max(t['lag'] for t in group)), len(first['missing']),
          '' if len(first['missing']) == 1 else 's',
          ' (ALERT)' if any(t['alert'] for t in group) else ''))
  absent = [p for p in PLATFORMS if p not in {t['platform'] for t in targets}]
  if targets and absent:
    lines.append('Not in releases.json, so not checked: ' + ', '.join(absent))
  lines += ['PROBLEM: ' + p for p in problems]
  return '\n'.join(lines)


def post_to_discord(webhook, content):
  """True when Discord took the message. Never prints the URL."""
  if not WEBHOOK.match(webhook):
    print('$%s is not a Discord webhook URL' % WEBHOOK_VARIABLE)
    return False
  request = urllib.request.Request(
      webhook + '?wait=true',
      data=json.dumps({'content': content,
                       'allowed_mentions': {'parse': []}}).encode('utf-8'),
      headers={'Content-Type': 'application/json',
               'User-Agent': 'compass-tools'})
  try:
    with urllib.request.build_opener(_NoRedirect).open(request, timeout=30):
      return True
  except urllib.error.HTTPError as e:
    print('Discord refused the message: HTTP %d' % e.code)
  except Exception as e:  # Only its type: the text could hold the URL.
    print('The message was not sent: %s' % type(e).__name__)
  return False


def run(args, now, fetch=fetch_json, post=post_to_discord):
  targets, problems = check(now, args.days, args.min_fraction, fetch)
  print(summary(targets, problems))
  state = load_state(args.state) if args.state else {}
  about = describe(targets)
  messages = []
  if should_send(about, state, now, args.repeat_hours):
    messages.append(('alert', alert_message(targets)))
  elif about['targets']:
    print('\nAlready sent, nothing new.')
  failed = state.get('problems')
  if problems and not sent_within(failed if isinstance(failed, dict) else {},
                                  now, args.repeat_hours):
    messages.append(('problems', problem_message(problems)))

  webhook = os.environ.get(WEBHOOK_VARIABLE, '').strip() if args.send else ''
  sent_all = True
  stamp = now.strftime('%Y-%m-%dT%H:%M:%SZ')
  for kind, message in messages:
    if not webhook:
      print('\nNot sent (%s). The message:\n\n%s' % (
          '$%s is not set' % WEBHOOK_VARIABLE if args.send else 'dry run',
          message))
    elif post(webhook, message):
      print('\nSent (%s).' % kind)
      if kind == 'alert':
        state.update(about, sent=stamp)
      else:
        state['problems'] = {'sent': stamp}
    else:
      sent_all = False
  if args.send:
    # Once everything was checked and is fine, the next alert is a new one.
    if not problems:
      state.pop('problems', None)
      if not about['targets']:
        state = {}
    if args.state:
      save_state(args.state, state)
  return 1 if problems or not sent_all else 0


def parse_args(argv):
  parser = argparse.ArgumentParser(
      description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument('--days', type=float, default=3,
                      help='alert this many days after the first Chrome '
                      'security release we lack (3)')
  parser.add_argument('--min-fraction', type=float, default=0.05,
                      help='ignore releases served to a smaller share of users '
                      'than this, unless they fix an exploited bug (0.05)')
  parser.add_argument('--repeat-hours', type=float, default=24,
                      help='repeat an unchanged alert this often (24)')
  parser.add_argument('--state', help='file that remembers what was sent')
  parser.add_argument('--send', action='store_true',
                      help='post to the Discord webhook in $%s' %
                      WEBHOOK_VARIABLE)
  return parser.parse_args(argv)


def main():
  return run(parse_args(sys.argv[1:]),
             datetime.datetime.now(datetime.timezone.utc))


if __name__ == '__main__':
  sys.exit(main())
