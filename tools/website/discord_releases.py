#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Posts the releases the published changelog has gained to Discord.

Run it after publishing compassbrowser.org. It reads the changelog JSON the
live site serves (https://compassbrowser.org/changelog/<platform>.json,
written by tools/website/changelog_json.py), so a release is announced only
once its page is up, and posts each release not yet announced to the
Compass Discord server through a webhook: canary releases to
#canary-releases, beta releases to #beta-releases, stable ones to #releases.

A release is a version on a channel: the same version promoted from canary
to stable is announced again, as stable. Platforms with the same version,
channel and notes (a desktop canary on Mac, Windows and Linux) share one
message.

What has been announced is kept in a state file outside the repo. Without
one, the first run records everything the site has and posts nothing, so
the server isn't flooded with old releases.

Each channel's webhook URL is a secret (anyone with it can post as the
webhook): it's read from an environment variable, else from a file in
compass-ops (WEBHOOKS below; --webhook-file, --canary-webhook-file and
--beta-webhook-file name others). Never commit them.

  python3 tools/website/discord_releases.py --dry-run  # shows what it'd post
  python3 tools/website/discord_releases.py            # posts it
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

SITE = 'https://compassbrowser.org'
PLATFORMS = ('mac', 'windows', 'linux', 'ios', 'android')
PLATFORM_NAMES = {
    'mac': 'Mac',
    'windows': 'Windows',
    'linux': 'Linux',
    'ios': 'iPhone and iPad',
    'android': 'Android',
}
CHANNEL_COLORS = {'stable': 0x3BA55C, 'beta': 0x5865F2, 'canary': 0xF0B232}

OPS = Path.home() / 'Developer' / 'compass-ops'
DEFAULT_STATE_FILE = OPS / 'discord-announced.json'

# Where each release channel posts: (Discord channel, environment variable,
# default webhook file). Stable, and anything without a channel, posts to
# #releases.
WEBHOOKS = {
    'stable': ('#releases', 'COMPASS_DISCORD_RELEASES_WEBHOOK',
               OPS / 'discord-releases-webhook'),
    'beta': ('#beta-releases', 'COMPASS_DISCORD_BETA_WEBHOOK',
             OPS / 'discord-beta-releases-webhook'),
    'canary': ('#canary-releases', 'COMPASS_DISCORD_CANARY_WEBHOOK',
               OPS / 'discord-canary-releases-webhook'),
}
DEFAULT_WEBHOOK_FILE = WEBHOOKS['stable'][2]


def webhook_channel(channel):
  """The WEBHOOKS key a release on |channel| posts with."""
  return channel if channel in WEBHOOKS else 'stable'

USER_AGENT = 'CompassReleaseNotes (https://compassbrowser.org, 1)'

# Discord's limit for an embed's description is 4096 characters.
MAX_DESCRIPTION = 4000


def release_key(platform, release):
  return f'{platform}:{release["version"]}:{release["channel"]}'


def announcements(changelogs, announced):
  """The messages to post, oldest first.

  |changelogs| is {platform: its changelog JSON}, |announced| the keys
  already posted. Each message is a dict with the version, channel, the
  platforms in PLATFORMS order, the release (its notes) and the keys it
  covers.
  """
  groups = {}
  for platform in PLATFORMS:
    data = changelogs.get(platform)
    if not data:
      continue
    for release in data.get('releases', []):
      key = release_key(platform, release)
      if key in announced:
        continue
      notes = json.dumps([release.get('lead', ''), release.get('items', [])],
                         sort_keys=True)
      group = groups.setdefault(
          (release['version'], release['channel'], notes), {
              'version': release['version'],
              'channel': release['channel'],
              'release': release,
              'platforms': [],
              'keys': [],
          })
      group['platforms'].append(platform)
      group['keys'].append(key)
  return sorted(groups.values(),
                key=lambda g: (g['version'], PLATFORMS.index(g['platforms'][0])))


def _item_line(item):
  title = item.get('title', '')
  text = item.get('text', '')
  if not title:
    return f'• {text}'
  if text.startswith(title):
    # A title that opens a clause ("Picture-in-picture, captions ...").
    return f'• **{title}**{text[len(title):]}'
  if text.startswith(('(', ':')):
    return f'• **{title}** {text}'
  return f'• **{title}** — {text}'


def message(group, site=SITE):
  """The webhook payload for one announcement."""
  release = group['release']
  channel = group['channel'] or 'release'
  names = [PLATFORM_NAMES[p] for p in group['platforms']]
  lines = ['**' + ', '.join(names) + '**']
  if release.get('lead'):
    lines += ['', release['lead']]
  items = [_item_line(item) for item in release.get('items', [])]
  if items:
    lines.append('')
    lines += items
  description = '\n'.join(lines)
  if len(description) > MAX_DESCRIPTION:
    description = description[:MAX_DESCRIPTION - 1].rstrip() + '…'
  embed = {
      'title': f'Compass {group["version"]} · {channel.capitalize()}',
      'url': f'{site}/changelog/{group["platforms"][0]}',
      'description': description,
  }
  if group['channel'] in CHANNEL_COLORS:
    embed['color'] = CHANNEL_COLORS[group['channel']]
  if release.get('chromium'):
    embed['footer'] = {'text': f'Chromium {release["chromium"]}'}
  # No pings: allowed_mentions empty, whatever the notes say.
  return {'embeds': [embed], 'allowed_mentions': {'parse': []}}


def fetch_changelogs(site=SITE):
  changelogs = {}
  for platform in PLATFORMS:
    request = urllib.request.Request(
        f'{site}/changelog/{platform}.json',
        headers={'User-Agent': USER_AGENT, 'Cache-Control': 'no-cache'})
    with urllib.request.urlopen(request, timeout=30) as response:
      changelogs[platform] = json.load(response)
  return changelogs


def post(webhook, payload):
  """Posts |payload|, waiting out Discord's rate limit if it says so."""
  body = json.dumps(payload).encode()
  for _ in range(5):
    request = urllib.request.Request(
        webhook, data=body, method='POST',
        headers={'Content-Type': 'application/json',
                 'User-Agent': USER_AGENT})
    try:
      with urllib.request.urlopen(request, timeout=30):
        return
    except urllib.error.HTTPError as error:
      if error.code != 429:
        raise RuntimeError(f'Discord answered {error.code}: '
                           f'{error.read().decode(errors="replace")}')
      retry_after = json.load(error).get('retry_after', 1)
      time.sleep(float(retry_after) + 0.5)
  raise RuntimeError('Discord kept rate-limiting the webhook')


def read_webhook(path, channel='stable'):
  discord_channel, env, _ = WEBHOOKS[channel]
  url = os.environ.get(env, '').strip()
  if not url and path.exists():
    url = path.read_text(encoding='utf-8').strip()
  if not url.startswith('https://discord.com/api/webhooks/'):
    raise SystemExit(
        f'No Discord webhook for {discord_channel}: set ${env} or put the URL '
        f'in {path} ({discord_channel} > Edit Channel > Integrations > '
        'Webhooks > New Webhook > Copy Webhook URL).')
  return url


def load_state(path):
  if not path.exists():
    return None
  return set(json.loads(path.read_text(encoding='utf-8'))['announced'])


def save_state(path, announced):
  path.parent.mkdir(parents=True, exist_ok=True)
  tmp = path.with_suffix('.tmp')
  tmp.write_text(json.dumps({'announced': sorted(announced)}, indent=1) + '\n',
                 encoding='utf-8')
  tmp.replace(path)


def main(argv=None):
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  parser.add_argument('--dry-run', action='store_true',
                      help='print the messages instead of posting them')
  parser.add_argument('--webhook-file', type=Path,
                      default=WEBHOOKS['stable'][2],
                      help="#releases' webhook (stable releases)")
  parser.add_argument('--beta-webhook-file', type=Path,
                      default=WEBHOOKS['beta'][2])
  parser.add_argument('--canary-webhook-file', type=Path,
                      default=WEBHOOKS['canary'][2])
  parser.add_argument('--state-file', type=Path, default=DEFAULT_STATE_FILE)
  parser.add_argument('--site', default=SITE)
  args = parser.parse_args(argv)

  changelogs = fetch_changelogs(args.site)
  announced = load_state(args.state_file)
  if announced is None:
    everything = {key for group in announcements(changelogs, set())
                  for key in group['keys']}
    if args.dry_run:
      print(f'No {args.state_file}: a real run would record '
            f'{len(everything)} releases as announced and post nothing.')
    else:
      save_state(args.state_file, everything)
      print(f'Recorded {len(everything)} releases in {args.state_file}; '
            'nothing posted. Releases published from now on will be.')
    return 0

  groups = announcements(changelogs, announced)
  if not groups:
    print('Nothing new to announce.')
    return 0
  files = {'stable': args.webhook_file, 'beta': args.beta_webhook_file,
           'canary': args.canary_webhook_file}
  # Every webhook needed, before anything is posted.
  webhooks = {}
  if not args.dry_run:
    for group in groups:
      channel = webhook_channel(group['channel'])
      if channel not in webhooks:
        webhooks[channel] = read_webhook(files[channel], channel)
  for group in groups:
    payload = message(group, args.site)
    channel = webhook_channel(group['channel'])
    label = (f'{group["version"]} {group["channel"]} '
             f'({", ".join(group["platforms"])}) to {WEBHOOKS[channel][0]}')
    if args.dry_run:
      print(f'Would post {label}:')
      print(json.dumps(payload, ensure_ascii=False, indent=1))
      continue
    post(webhooks[channel], payload)
    announced.update(group['keys'])
    save_state(args.state_file, announced)
    print(f'Posted {label}')
    time.sleep(1)
  return 0


if __name__ == '__main__':
  sys.exit(main())
