# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

"""tools/website/discord_releases.py: release posts for the Discord server."""

import importlib.util
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]

_spec = importlib.util.spec_from_file_location(
    'discord_releases', ROOT / 'tools' / 'website' / 'discord_releases.py')
discord_releases = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(discord_releases)


def _release(version, channel, lead='Lead.', items=None):
  return {
      'version': version, 'channel': channel, 'date': '', 'chromium': '159.0',
      'lead': lead,
      'items': items if items is not None else [
          {'title': 'Page frame', 'text': 'Choose its width.',
           'glyph': 'settings'}],
  }


DESKTOP = _release('20261209.0030', 'canary')
CHANGELOGS = {
    'mac': {'releases': [DESKTOP, _release('20261201.1000', 'stable')]},
    'windows': {'releases': [DESKTOP]},
    'linux': {'releases': [DESKTOP]},
    'ios': {'releases': [_release('20261209.0030', 'canary', lead='iOS.')]},
    'android': {'releases': []},
}


class AnnouncementsTest(unittest.TestCase):

  def test_groups_platforms_with_the_same_notes(self):
    groups = discord_releases.announcements(CHANGELOGS, set())
    self.assertEqual(
        [(g['version'], g['platforms']) for g in groups],
        [('20261201.1000', ['mac']),
         ('20261209.0030', ['mac', 'windows', 'linux']),
         ('20261209.0030', ['ios'])])

  def test_skips_what_was_announced(self):
    announced = {'mac:20261201.1000:stable', 'mac:20261209.0030:canary',
                 'windows:20261209.0030:canary', 'ios:20261209.0030:canary'}
    groups = discord_releases.announcements(CHANGELOGS, announced)
    self.assertEqual([(g['version'], g['platforms']) for g in groups],
                     [('20261209.0030', ['linux'])])

  def test_promotion_to_stable_is_announced_again(self):
    promoted = dict(DESKTOP, channel='stable')
    groups = discord_releases.announcements(
        {'mac': {'releases': [promoted]}}, {'mac:20261209.0030:canary'})
    self.assertEqual([g['keys'] for g in groups],
                     [['mac:20261209.0030:stable']])


class MessageTest(unittest.TestCase):

  def test_embed(self):
    group = discord_releases.announcements(
        {'mac': {'releases': [DESKTOP]}, 'linux': {'releases': [DESKTOP]}},
        set())[0]
    payload = discord_releases.message(group)
    embed = payload['embeds'][0]
    self.assertEqual(embed['title'], 'Compass 20261209.0030 · Canary')
    self.assertEqual(embed['url'], 'https://compassbrowser.org/changelog/mac')
    self.assertEqual(embed['description'],
                     '**Mac, Linux**\n\nLead.\n\n'
                     '• **Page frame** — Choose its width.')
    self.assertEqual(embed['footer'], {'text': 'Chromium 159.0'})
    self.assertEqual(payload['allowed_mentions'], {'parse': []})

  def test_item_lines(self):
    line = discord_releases._item_line
    self.assertEqual(line({'title': '', 'text': 'Fixed: a crash.'}),
                     '• Fixed: a crash.')
    self.assertEqual(
        line({'title': 'Picture-in-picture',
              'text': 'Picture-in-picture, captions and more.'}),
        '• **Picture-in-picture**, captions and more.')
    self.assertEqual(line({'title': 'Page frame', 'text': '(Settings): x.'}),
                     '• **Page frame** (Settings): x.')

  def test_long_notes_are_cut(self):
    items = [{'title': '', 'text': 'x' * 500}] * 20
    group = discord_releases.announcements(
        {'mac': {'releases': [_release('20261209.0030', 'beta',
                                       items=items)]}}, set())[0]
    description = discord_releases.message(group)['embeds'][0]['description']
    self.assertLessEqual(len(description), 4096)
    self.assertTrue(description.endswith('…'))


class MainTest(unittest.TestCase):

  def setUp(self):
    self.dir = Path(tempfile.mkdtemp())
    self.state = self.dir / 'state.json'
    self.args = ['--state-file', str(self.state),
                 '--webhook-file', str(self.dir / 'webhook')]
    (self.dir / 'webhook').write_text(
        'https://discord.com/api/webhooks/1/secret\n')
    patcher = mock.patch.object(discord_releases, 'fetch_changelogs',
                                return_value=CHANGELOGS)
    patcher.start()
    self.addCleanup(patcher.stop)
    patcher = mock.patch.object(discord_releases.time, 'sleep')
    patcher.start()
    self.addCleanup(patcher.stop)

  def test_first_run_records_and_posts_nothing(self):
    with mock.patch.object(discord_releases, 'post') as post:
      discord_releases.main(self.args)
      post.assert_not_called()
      self.assertEqual(len(discord_releases.load_state(self.state)), 5)
      discord_releases.main(self.args)
      post.assert_not_called()

  def test_posts_new_releases_once(self):
    discord_releases.save_state(self.state, {'mac:20261201.1000:stable'})
    with mock.patch.dict('os.environ', clear=True), \
         mock.patch.object(discord_releases, 'post') as post:
      discord_releases.main(self.args)
      self.assertEqual(post.call_count, 2)
      self.assertEqual(post.call_args[0][0],
                       'https://discord.com/api/webhooks/1/secret')
      discord_releases.main(self.args)
      self.assertEqual(post.call_count, 2)

  def test_dry_run_posts_and_records_nothing(self):
    discord_releases.save_state(self.state, set())
    with mock.patch.object(discord_releases, 'post') as post:
      discord_releases.main(self.args + ['--dry-run'])
      post.assert_not_called()
    self.assertEqual(discord_releases.load_state(self.state), set())


if __name__ == '__main__':
  unittest.main()
