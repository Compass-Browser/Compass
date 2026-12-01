#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Writes the changelogs' release notes as JSON, for What's new.

website/changelog/<platform>.html is written by hand for each release. This
reads its <article>s and writes website/changelog/<platform>.json beside it,
which Compass fetches after an update for its "Compass updated" card and
compass://whats-new, or on iOS its What's New sheet
(docs/design/whats-new.md). Run it after editing a changelog;
tools/tests/test_changelog_json.py fails while a JSON file is behind its
page.

  python3 tools/website/changelog_json.py          # writes them
  python3 tools/website/changelog_json.py --check  # exits 1 if one is stale

Each release: its version, channel, ISO date, Chromium version, lead (the
<p class="lead">, empty when it has none: such a release gets no card) and
items. An item with a <strong> title at its start is {title, text}, the text
being what follows the title, capitalized: "<strong>Disney+</strong> plays
..." is "Disney+" and "Plays ...", "<strong>Downloads</strong>: the list..."
"Downloads" and "The list...". Other items have no title.

Each item also gets a glyph, the icon compass://whats-new draws on its card:
<li data-glyph="music"> names one, else its words pick one (GLYPH_RULES:
the title first, then the text), else "sparkle". The page knows GLYPHS
(resources/sidebar/whats_new/glyphs.ts).
"""

import argparse
import datetime
import html.parser
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CHANGELOG_DIR = ROOT / 'website' / 'changelog'
# Android has no What's new yet.
PLATFORMS = ('mac', 'windows', 'linux', 'ios')

# Enough for anyone a few weeks behind, small enough to fetch at startup.
MAX_RELEASES = 40

_VERSION = re.compile(r'\b(\d{8}\.\d{4})\b')
_CHROMIUM = re.compile(r'Chromium\s+([\d.]+)')
_SPACES = re.compile(r'\s+')

# The glyphs the page draws (resources/sidebar/whats_new/glyphs.ts).
GLYPHS = ('ai', 'bell', 'bug', 'camera', 'download', 'folder', 'keyboard',
          'music', 'palette', 'pip', 'puzzle', 'search', 'settings', 'share',
          'shield', 'sidebar', 'sparkle', 'split', 'sync', 'translate',
          'video')

# The first rule with a word in an item's title (then its text) picks its
# glyph. Words match at the start of a word, in any case.
GLYPH_RULES = (
    ('pip', ('picture-in-picture', 'picture in picture')),
    ('translate', ('translat', 'language')),
    ('music', ('spotify', 'apple music', 'deezer', 'tidal', 'music', 'audio',
               'podcast', 'dolby')),
    ('settings', ('choice', 'setting', 'turn on', 'turn off', 'turns it',
                  'toggle', 'switch')),
    ('video', ('netflix', 'prime video', 'disney', 'apple tv', 'youtube',
               'video')),
    ('download', ('download',)),
    ('camera', ('screenshot', 'capture')),
    ('keyboard', ('shortcut', '\u2318', '\u2303', 'ctrl+', 'keyboard',
                  'keys')),
    ('ai', ('claude', 'ai ', 'gpt', 'gemini', 'ask ', 'answer')),
    ('puzzle', ('extension',)),
    ('shield', ('privacy', 'private', 'ad block', 'tracker', 'security',
                'password', 'safe')),
    ('bell', ('notice', 'notification', 'toast', 'alert')),
    ('search', ('find', 'search', 'command bar')),
    ('sync', ('sync', 'devices', 'send to')),
    ('split', ('split',)),
    ('share', ('share', 'qr code', 'copy link', 'link')),
    ('folder', ('folder', 'pinned', 'archive', 'favorite', 'boost')),
    ('palette', ('look', 'theme', 'color', 'appearance', 'translucent',
                 'style', 'icon')),
    ('sidebar', ('sidebar', 'tab', 'space', 'window')),
    ('bug', ('fixed', 'fix ', 'crash')),
)


def _clean(text):
  return _SPACES.sub(' ', text).strip()


class _ChangelogParser(html.parser.HTMLParser):
  """Collects each <article>'s parts as text."""

  def __init__(self):
    super().__init__(convert_charrefs=True)
    self.articles = []
    self._article = None
    # What the text goes to: 'h2', 'badge', 'meta', 'lead', 'li', or None.
    self._field = None
    self._li = None
    self._in_strong = False

  def handle_starttag(self, tag, attrs):
    attrs = dict(attrs)
    classes = (attrs.get('class') or '').split()
    if tag == 'article':
      self._article = {
          'h2': '', 'badge': '', 'badge_class': '', 'meta': '', 'lead': '',
          'items': []
      }
      return
    if self._article is None:
      return
    if tag == 'h2':
      self._field = 'h2'
    elif tag == 'span' and 'badge' in classes and self._field == 'h2':
      self._field = 'badge'
      self._article['badge_class'] = ' '.join(c for c in classes
                                              if c != 'badge')
    elif tag == 'p' and 'meta' in classes:
      self._field = 'meta'
    elif tag == 'p' and 'lead' in classes:
      self._field = 'lead'
    elif tag == 'li':
      self._field = 'li'
      self._li = {'title': '', 'rest': '', 'started': False,
                  'glyph': attrs.get('data-glyph') or ''}
    elif tag == 'strong' and self._field == 'li':
      # Only a <strong> that opens the item is its title.
      if not self._li['started']:
        self._in_strong = True

  def handle_endtag(self, tag):
    if self._article is None:
      return
    if tag == 'article':
      self.articles.append(self._article)
      self._article = None
      self._field = None
    elif tag == 'span' and self._field == 'badge':
      self._field = 'h2'
    elif tag in ('h2', 'p'):
      self._field = None
    elif tag == 'strong' and self._in_strong:
      self._in_strong = False
    elif tag == 'li' and self._li is not None:
      self._article['items'].append(self._li)
      self._li = None
      self._field = None

  def handle_data(self, data):
    if self._article is None or self._field is None:
      return
    if self._field == 'li':
      if self._in_strong:
        self._li['title'] += data
      else:
        self._li['rest'] += data
      if data.strip():
        self._li['started'] = True
      return
    self._article[self._field] += data


def glyph_for(title, text, named=''):
  """The glyph of an item: |named| (data-glyph) if the page knows it, else
  the first rule whose words are in the title, then the text."""
  if named in GLYPHS:
    return named
  for part in (title, text):
    words = ' ' + part.lower() + ' '
    for glyph, keys in GLYPH_RULES:
      if any(re.search(r'(?<![a-z0-9])' + re.escape(key), words)
             for key in keys):
        return glyph
  return 'sparkle'


def _item(li):
  title = _clean(li['title'])
  rest = _clean(li['rest'])
  if not title:
    return {'title': '', 'text': rest, 'glyph': glyph_for('', rest,
                                                           li['glyph'])}
  if title.endswith(':'):
    title = title[:-1].rstrip()
    rest = ':' + (' ' + rest if rest else '')
  if rest[:1] in (',', '.', ';', ')'):
    # The title is the start of a clause; the rest can't stand alone.
    text = title + rest
  else:
    rest = rest.lstrip(':').lstrip()
    text = rest[:1].upper() + rest[1:]
  return {'title': title, 'text': text,
          'glyph': glyph_for(title, text, li['glyph'])}


def _channel(article):
  name = article['badge_class'] or _clean(article['badge']).lower()
  return name if name in ('stable', 'beta', 'canary') else ''


def _date(meta):
  first = _clean(meta.split('·')[0])
  try:
    return datetime.datetime.strptime(first, '%d %B %Y').date().isoformat()
  except ValueError:
    return ''


def parse_changelog(text):
  """The releases in a changelog page, newest first, as JSON-ready dicts."""
  parser = _ChangelogParser()
  parser.feed(text)
  parser.close()
  releases = []
  for article in parser.articles:
    version = _VERSION.search(article['h2'])
    if not version:
      continue  # The page's cards (how channels work), not a release.
    chromium = _CHROMIUM.search(article['meta'])
    releases.append({
        'version': version.group(1),
        'channel': _channel(article),
        'date': _date(article['meta']),
        'chromium': chromium.group(1) if chromium else '',
        'lead': _clean(article['lead']),
        'items': [_item(li) for li in article['items']],
    })
  releases.sort(key=lambda release: release['version'], reverse=True)
  return releases


def render(platform, releases):
  data = {'platform': platform, 'releases': releases[:MAX_RELEASES]}
  return json.dumps(data, ensure_ascii=False, indent=1) + '\n'


def expected_files(changelog_dir=CHANGELOG_DIR):
  """{json path: its content} for every platform in PLATFORMS."""
  files = {}
  for platform in PLATFORMS:
    page = (changelog_dir / f'{platform}.html').read_text(encoding='utf-8')
    files[changelog_dir / f'{platform}.json'] = render(platform,
                                                       parse_changelog(page))
  return files


def main(argv=None):
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  parser.add_argument('--check', action='store_true',
                      help='only check that the JSON files are up to date')
  args = parser.parse_args(argv)
  stale = []
  for path, content in expected_files().items():
    current = path.read_text(encoding='utf-8') if path.exists() else None
    if current == content:
      continue
    if args.check:
      stale.append(path)
    else:
      path.write_text(content, encoding='utf-8')
      print(f'wrote {path.relative_to(ROOT)}')
  if stale:
    for path in stale:
      print(f'{path.relative_to(ROOT)} is out of date: run '
            'tools/website/changelog_json.py', file=sys.stderr)
    return 1
  return 0


if __name__ == '__main__':
  sys.exit(main())
