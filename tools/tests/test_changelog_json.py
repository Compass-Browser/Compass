# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

"""tools/website/changelog_json.py: the release notes What's new reads."""

import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

_spec = importlib.util.spec_from_file_location(
    'changelog_json', ROOT / 'tools' / 'website' / 'changelog_json.py')
changelog_json = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(changelog_json)

PAGE = """
<main>
<header><p class="intro">Canary builds come first.</p></header>
<article>
<h2>20261130.2258 <span class="badge stable">Stable</span></h2>
<p class="meta">30 November 2026 · Chromium 159.0.8154.34</p>
<p class="lead">Disney+ with Apple&#8217;s FairPlay.</p>
<ul>
  <li><strong>Disney+</strong> plays with WebKit, at 720p.</li>
  <li><strong>Notices</strong>: short notices such as <code>Link copied</code>
      slide in.</li>
  <li data-glyph="music"><strong>Spaces that don't sync:</strong> in a space's menu.</li>
  <li><strong>Picture-in-picture</strong>, <strong>captions</strong> and more.</li>
  <li>Fixed: menus closed as soon as they opened.</li>
</ul>
</article>
<article>
<h2>20261201.0953 <span class="badge">Beta</span></h2>
<p class="meta">1 December 2026 · Chromium 159.0.8154.34</p>
<ul><li>No lead here.</li></ul>
</article>
<article><h2>How channels work</h2><p>Not a release.</p></article>
</main>
"""


class ChangelogJsonTest(unittest.TestCase):

  def test_parses_releases_newest_first(self):
    releases = changelog_json.parse_changelog(PAGE)
    self.assertEqual(['20261201.0953', '20261130.2258'],
                     [release['version'] for release in releases])
    newest, older = releases
    self.assertEqual('beta', newest['channel'])
    self.assertEqual('', newest['lead'])
    self.assertEqual('2026-12-01', newest['date'])
    self.assertEqual('stable', older['channel'])
    self.assertEqual('2026-11-30', older['date'])
    self.assertEqual('159.0.8154.34', older['chromium'])
    self.assertEqual('Disney+ with Apple’s FairPlay.', older['lead'])

  def test_items(self):
    items = changelog_json.parse_changelog(PAGE)[1]['items']
    self.assertEqual([
        {'title': 'Disney+', 'text': 'Plays with WebKit, at 720p.',
         'glyph': 'video'},
        {'title': 'Notices',
         'text': 'Short notices such as Link copied slide in.',
         'glyph': 'bell'},
        {'title': "Spaces that don't sync", 'text': "In a space's menu.",
         'glyph': 'music'},
        {'title': 'Picture-in-picture',
         'text': 'Picture-in-picture, captions and more.', 'glyph': 'pip'},
        {'title': '', 'text': 'Fixed: menus closed as soon as they opened.',
         'glyph': 'bug'},
    ], items)

  def test_glyphs(self):
    glyph_for = changelog_json.glyph_for
    # The title first, then the text; words match at their start.
    self.assertEqual('music', glyph_for('Spotify', 'Plays full tracks.'))
    self.assertEqual('download',
                     glyph_for('Something new', 'Your downloads, grouped.'))
    self.assertEqual('translate', glyph_for('Translate pages', ''))
    self.assertEqual('sparkle', glyph_for('Something', 'Unrelated words.'))
    # Not inside a word: "maintain" isn't "ai", "unfixed" isn't "fixed".
    self.assertEqual('sparkle', glyph_for('Maintained', 'Unfixed things.'))
    # data-glyph wins, when the page knows it.
    self.assertEqual('bell', glyph_for('Spotify', '', 'bell'))
    self.assertEqual('music', glyph_for('Spotify', '', 'nonsense'))
    for glyph, _ in changelog_json.GLYPH_RULES:
      self.assertIn(glyph, changelog_json.GLYPHS)

  def test_committed_files_are_current(self):
    for path, content in changelog_json.expected_files().items():
      with self.subTest(path=path.name):
        self.assertTrue(path.exists(), f'{path} is missing')
        self.assertEqual(
            content, path.read_text(encoding='utf-8'),
            f'{path.name} is behind its page: run '
            'tools/website/changelog_json.py')


if __name__ == '__main__':
  unittest.main()
