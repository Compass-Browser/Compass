# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""The release schedule (docs/release-schedule.md): what a release must pass
before it goes to a channel, and what is due when.

Used by `compass release` (which refuses), `compass release next` (which says
what's due) and tools/release_reminder.py (which says what's late).
"""

from __future__ import annotations

import datetime
import json
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional

import chrome_release_alarm as alarm

from . import release

REPO = Path(__file__).resolve().parents[2]
CHANGELOG_DIR = REPO / 'website' / 'changelog'
CHROMIUM_VERSION_FILE = REPO / 'config' / 'chromium_version'
MILESTONE_URL = ('https://chromiumdash.appspot.com/fetch_milestone_schedule'
                 '?mstone=%d')
# Why a check was skipped. On this machine only: releases.json is public, and
# the reason can be a hole that isn't fixed everywhere yet.
URGENT_LOG = release.RELEASE_DIR / 'urgent-releases.jsonl'

# Overnight: Wednesday evening's beta can be Thursday's stable.
BETA_TIME = datetime.timedelta(hours=16)
DAY = datetime.timedelta(days=1)
MONDAY, WEDNESDAY, THURSDAY, FRIDAY = 0, 2, 3, 4
# The schedule's first releases.
FIRST_BETA = datetime.date(2026, 12, 30)
FIRST_STABLE = datetime.date(2027, 1, 7)
# main moves to a new Chromium on the Thursday before Chrome's Tuesday.
MOVE_BEFORE = 5 * DAY

# A release's platforms: their changelogs. "linux" isn't in releases.json.
CHANGELOGS = {'mac': 'mac', 'win': 'windows', 'linux': 'linux',
              'android': 'android'}


def major(chromium: str) -> int:
  return int(chromium.split('.')[0])


# What a release must pass ----------------------------------------------------


def downgrades(manifest: Dict, version: str, chromium: str, channel: str,
               platforms: Iterable[str]) -> List[str]:
  """Who would move to an older Chromium if |version| went to |channel|. The
  feeds compare Compass's versions only, and every less tested channel gets
  the release too."""
  after = [dict(r) for r in manifest['releases']]
  found = next((r for r in after if r['version'] == version), None)
  if not found:
    found = {'version': version, 'chromium': chromium}
    after.append(found)
  found['channel'] = channel
  for platform in platforms:
    found[platform] = found.get(platform) or {}
    # latest() wants something in it.
    found[platform] = found[platform] or {'new': True}
  out = []
  for platform in release.PLATFORMS:
    for users in release.CHANNELS:
      old = release.latest(manifest, users, platform)
      new = release.latest({'releases': after}, users, platform)
      if old and new and (release.version_key(new['chromium']) <
                          release.version_key(old['chromium'])):
        out.append('%s users on %s would go from %s (Chromium %s) back to '
                   'Chromium %s' % (users, platform, old['version'],
                                    old['chromium'], new['chromium']))
  return out


def check_chromium(manifest: Dict, version: str, chromium: str, channel: str,
                   platforms: Iterable[str]) -> None:
  """Raises ReleaseError if someone would move to an older Chromium."""
  back = downgrades(manifest, version, chromium, channel, platforms)
  if back:
    raise release.ReleaseError(
        '%s can\'t go to %s:\n%s\nPublish a newer canary or beta with the '
        'newer Chromium first (docs/release-schedule.md, "Never move people '
        'to an older Chromium"). --urgent doesn\'t skip this.' % (
            version, channel, '\n'.join('- ' + b for b in back)))


def lacking(chromium: str, platforms: Iterable[str], now: datetime.datetime,
            fetch: Optional[Callable] = None) -> List[Dict]:
  """Chrome's stable releases with security fixes that |chromium| lacks,
  oldest first. Raises ReleaseError when that can't be found out."""
  fetch = fetch or alarm.fetch_json
  platforms = [p for p in platforms if p in alarm.PLATFORMS]
  missing = {}
  try:
    posts = alarm.parse_blog(fetch(alarm.BLOG_URL), now)
    kev = alarm.parse_kev(fetch(alarm.KEV_URL), now)
    for platform in platforms:
      history = alarm.fetch_history(platform, chromium, now, fetch)
      for m in alarm.missing_releases(chromium, history, posts, kev, 0.05):
        missing[m['version']] = m
      gap = (alarm.unannounced(history, posts, now)
             if platform != 'android' else None)
      if gap:
        raise alarm.FeedError('no post found for %s' % gap)
  except (alarm.FeedError, AttributeError, KeyError, TypeError,
          ValueError) as e:
    raise release.ReleaseError('Chrome\'s releases can\'t be read (%s)' %
                               (e or type(e).__name__))
  return sorted(missing.values(),
                key=lambda m: release.version_key(m['version']))


def changelog_versions(platform: str, folder: Path = CHANGELOG_DIR) -> set:
  path = folder / ('%s.json' % CHANGELOGS[platform])
  if not path.is_file():
    return set()
  return {r.get('version') for r in json.loads(path.read_text(
      encoding='utf-8')).get('releases', [])}


def not_ready_for_stable(manifest: Dict, version: str, chromium: str,
                         platforms: Iterable[str], now: datetime.datetime,
                         folder: Path = CHANGELOG_DIR,
                         fetch: Optional[Callable] = None) -> List[str]:
  """Why |version| can't go to stable yet; |now| in the local time zone."""
  platforms = list(platforms)
  out = []
  if now.weekday() >= FRIDAY:
    out.append('it\'s %s: stable releases go out from Monday to Thursday' %
               now.strftime('%A'))
  found = next((r for r in manifest['releases'] if r['version'] == version),
               None)
  since = release.reached(found, 'beta') if found else None
  if not since:
    out.append('it has never been on beta')
  elif now - since < BETA_TIME:
    out.append('it has been on beta for %.1f hours, not %d' % (
        (now - since) / datetime.timedelta(hours=1),
        BETA_TIME / datetime.timedelta(hours=1)))
  try:
    missing = lacking(chromium, platforms, now, fetch)
    if missing:
      out.append('Chromium %s lacks the security fixes in Chrome %s' % (
          chromium, ', '.join(m['version'] for m in missing)))
  except release.ReleaseError as e:
    out.append('%s, so missing security fixes would go unseen' % e)
  absent = [CHANGELOGS[p] for p in platforms
            if version not in changelog_versions(p, folder)]
  if absent:
    out.append('no changelog entry for %s (website/changelog/, then '
               'tools/website/changelog_json.py)' % ', '.join(absent))
  return out


def log_urgent(version: str, reason: str, skipped: List[str],
               now: datetime.datetime, path: Path = URGENT_LOG) -> None:
  path.parent.mkdir(parents=True, exist_ok=True)
  with open(path, 'a', encoding='utf-8') as f:
    f.write(json.dumps({'date': now.isoformat(timespec='seconds'),
                        'version': version, 'reason': reason,
                        'skipped': skipped}, ensure_ascii=False) + '\n')


def check(manifest: Dict, version: str, chromium: str, channel: str,
          platforms: Iterable[str], urgent: Optional[str] = None,
          dry_run: bool = False, joins: bool = True,
          now: Optional[datetime.datetime] = None,
          folder: Path = CHANGELOG_DIR, fetch: Optional[Callable] = None,
          log: Path = URGENT_LOG, say: Callable = print) -> None:
  """Raises ReleaseError if |version| may not go to |channel| now. |urgent|, a
  reason, skips everything but the check for an older Chromium. With |joins|,
  a version that's released already stays on its channel, as when Windows is
  published after macOS."""
  platforms = list(platforms)
  now = now or datetime.datetime.now().astimezone()
  if urgent is not None and not urgent.strip():
    raise release.ReleaseError('--urgent needs the reason')
  found = next((r for r in manifest['releases'] if r['version'] == version),
               None)
  if found and joins:
    channel = found['channel']
  chromium = chromium or (found or {}).get('chromium', '')
  if not chromium:
    raise release.ReleaseError('which Chromium is %s? (--chromium)' % version)
  check_chromium(manifest, version, chromium, channel, platforms)
  # On stable already: it passed, and another platform joins it.
  if channel != 'stable' or (found and found['channel'] == 'stable'):
    return
  problems = not_ready_for_stable(manifest, version, chromium, platforms, now,
                                  folder, fetch)
  if not problems:
    return
  text = '\n'.join('- ' + p for p in problems)
  if dry_run:
    say('%s isn\'t ready for stable:\n%s' % (version, text))
  elif urgent:
    log_urgent(version, urgent.strip(), problems, now, log)
    say('Urgent (%s), in spite of:\n%s' % (urgent.strip(), text))
  else:
    raise release.ReleaseError(
        '%s isn\'t ready for stable:\n%s\nFor an urgent fix, --urgent '
        '"<reason>" skips these (docs/release-schedule.md).' % (version, text))


# What is due -----------------------------------------------------------------


class Task:
  """Something the schedule asks for. |state| is "done", "late", "due" or, for
  what can be skipped, "optional"."""

  def __init__(self, due: datetime.date, what: str, state: str,
               detail: str = ''):
    self.due, self.what, self.state, self.detail = due, what, state, detail


def upcoming_milestones(main: str, until: datetime.date,
                        fetch: Optional[Callable] = None) -> Dict:
  """{major: the day Chrome's stable is planned} for the majors after |main|'s
  that main should move to by |until|."""
  out = {}
  fetch = fetch or alarm.fetch_json
  number = major(main) + 1
  while True:
    try:
      data = fetch(MILESTONE_URL % number)
      day = alarm.items(data, 'mstones')[0]['stable_date']
      day = datetime.date.fromisoformat(day[:10])
    except (alarm.FeedError, KeyError, TypeError, ValueError) as e:
      raise release.ReleaseError('Chromium\'s calendar can\'t be read (%s)' %
                                 (e or type(e).__name__))
    if day - MOVE_BEFORE > until:
      return out
    out[number] = day
    number += 1


def _newest(manifest: Dict, channel: str,
            since: Optional[datetime.date] = None,
            zone: Optional[datetime.tzinfo] = None) -> Optional[Dict]:
  """The newest desktop release that reached |channel|, since that day. Both
  desktops: a release that only one of them got isn't out yet."""
  out = []
  for r in manifest['releases']:
    when = release.reached(r, channel)
    if (when and r.get('mac') and r.get('win') and
        (since is None or when.astimezone(zone).date() >= since)):
      out.append(r)
  return max(out, key=lambda r: release.version_key(r['version']),
             default=None)


def tasks(manifest: Dict, now: datetime.datetime, main: str, milestones: Dict,
          missing: Callable[[str], List[Dict]]) -> List[Task]:
  """What's due this week, and last week's that is still late. |missing| says
  which Chrome security releases a Chromium version lacks."""
  today = now.date()
  this_week = today - now.weekday() * DAY
  out = []

  def lacks(r: Optional[Dict]) -> str:
    found = missing(r['chromium']) if r else []
    return found[-1]['version'] if found else ''

  # Stable: last week's stays late until one is out.
  newest = _newest(manifest, 'stable')
  behind = lacks(newest)
  beta = _newest(manifest, 'beta')
  for monday in (this_week - 7 * DAY, this_week):
    due = monday + THURSDAY * DAY
    if due < FIRST_STABLE:
      continue
    done = _newest(manifest, 'stable', monday, now.tzinfo)
    if done:
      if monday == this_week:
        out.append(Task(due, 'Stable', 'done', done['version']))
      continue
    detail = ('it lacks Chrome %s\'s security fixes' % behind if behind else
              'no missing security fixes, so it can wait')
    if beta and release.version_key(beta['version']) > \
        release.version_key(newest['version'] if newest else '0.0'):
      detail += '; beta %s: tools/compass release promote %s' % (
          beta['version'], beta['version'])
    if today > due:
      if behind:
        out.append(Task(due, 'Stable', 'late', detail))
      elif monday == this_week:
        out.append(Task(due, 'Stable', 'optional', detail))
    elif monday == this_week:
      out.append(Task(due, 'Stable', 'due', detail))

  # Beta: Monday's can be skipped, Wednesday's has Chrome's fixes.
  this_beta = _newest(manifest, 'beta', this_week, now.tzinfo)
  if this_week >= FIRST_BETA:
    out.append(Task(this_week, 'Beta with the week\'s features',
                    'done' if this_beta else 'optional',
                    this_beta['version'] if this_beta else ''))
  due = this_week + WEDNESDAY * DAY
  if due >= FIRST_BETA:
    without = lacks(this_beta)
    good = this_beta and not without and (
        today >= due or release.reached(this_beta, 'beta').astimezone(
            now.tzinfo).date() >= due)
    out.append(Task(
        due, 'Beta with Chrome\'s fixes',
        'done' if good else 'late' if today > due else 'due',
        this_beta['version'] if good else
        '%s lacks Chrome %s\'s' % (this_beta['version'], without)
        if without else ''))

  # Next week's, as far as seven days ahead.
  for days, what, first in (
      (MONDAY, 'Beta with the week\'s features', FIRST_BETA),
      (WEDNESDAY, 'Beta with Chrome\'s fixes', FIRST_BETA),
      (THURSDAY, 'Stable', FIRST_STABLE)):
    ahead = this_week + (7 + days) * DAY
    if first <= ahead < today + 7 * DAY:
      out.append(Task(ahead, what, 'optional' if days == MONDAY else 'due'))

  # Chromium on main.
  behind = missing(main)
  if behind:
    out.append(Task(due, 'Chromium %s on main' % behind[-1]['version'],
                    'due' if today <= due else 'late',
                    'main has %s' % main))
  for number, stable in sorted(milestones.items()):
    move = stable - MOVE_BEFORE
    out.append(Task(move, 'main moves to Chromium %d' % number,
                    'late' if today > move else 'due',
                    'Chrome\'s stable is planned for %s' % day_text(stable)))
  return sorted(out, key=lambda t: t.due)


def day_text(day: datetime.date) -> str:
  return '%s %d %s' % (day.strftime('%a'), day.day, day.strftime('%b'))


def overview(manifest: Dict, zone: Optional[datetime.tzinfo],
             missing: Callable[[str], List[Dict]]) -> List[str]:
  lines = []
  for channel in release.CHANNELS:
    r = _newest(manifest, channel)
    if not r:
      continue
    lacks = missing(r['chromium'])
    lines.append('%-7s %s  Chromium %s  since %s%s' % (
        channel, r['version'], r['chromium'],
        day_text(release.reached(r, channel).astimezone(zone).date()),
        '  LACKS Chrome %s\'s fixes' % lacks[-1]['version'] if lacks else ''))
  return lines


def current(now: datetime.datetime, fetch: Optional[Callable] = None,
            main: Optional[str] = None) -> tuple:
  """(overview lines, tasks) from the update server and Chrome's feeds."""
  fetch = fetch or alarm.fetch_json
  main = main or CHROMIUM_VERSION_FILE.read_text().strip()
  try:
    manifest = fetch(alarm.RELEASES_URL)
    alarm.parse_releases(manifest)
  except alarm.FeedError as e:
    raise release.ReleaseError('releases.json can\'t be read (%s)' % e)
  known = {}
  pages = {}

  def once(url):
    if url not in pages:
      pages[url] = fetch(url)
    return pages[url]

  def missing(chromium):
    if chromium not in known:
      known[chromium] = lacking(chromium, ('mac', 'win'), now, once)
    return known[chromium]

  milestones = upcoming_milestones(main, now.date() + 7 * DAY, once)
  return (overview(manifest, now.tzinfo, missing),
          tasks(manifest, now, main, milestones, missing))


def describe(found: List[Task], today: datetime.date) -> List[str]:
  lines = []
  for t in found:
    word = {'done': 'done', 'late': 'LATE', 'optional': 'optional',
            'due': 'today' if t.due == today else 'due'}[t.state]
    lines.append('%-10s  %-8s  %s%s' % (day_text(t.due), word, t.what,
                                        ': ' + t.detail if t.detail else ''))
  return lines
