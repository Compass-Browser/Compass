#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Says when a beta, a stable release or a Chromium update is late
(docs/release-schedule.md).

  release_reminder.py [--send | --test]

Prints what's due this week. With --send it posts what's late to the Discord
webhook in $CHROME_ALARM_WEBHOOK, the release alarm's. The daily workflow
(.github/workflows/release-reminder.yml) runs it, so what stays late is said
once a day. Days are UTC's, and something is late from the day after it was
due. --test posts one message that says it's a test, and nothing else.

Exits with 1 when a feed can't be read or the message wasn't taken: silence
must never mean "nothing is late" by mistake.
"""

import argparse
import datetime
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import chrome_release_alarm as alarm  # noqa: E402
from compass_tool import release, schedule  # noqa: E402


def message(late):
  """The Discord message for the |late| tasks, or ''."""
  if not late:
    return ''
  lines = ['**Late on the release schedule**']
  for t in late:
    lines.append('- %s, due %s%s' % (
        alarm.escape(t.what), schedule.day_text(t.due),
        ': ' + alarm.escape(t.detail) if t.detail else ''))
  return '\n'.join(lines)[:2000]


def send_test(post=alarm.post_to_discord):
  webhook = os.environ.get(alarm.WEBHOOK_VARIABLE, '').strip()
  if not webhook:
    print('$%s is not set' % alarm.WEBHOOK_VARIABLE)
    return 1
  if not post(webhook, 'Test: Compass\'s release reminder and Chrome release '
              'alarm can post here. Nothing is wrong.'):
    return 1
  print('Sent a test message.')
  return 0


def run(send, now, fetch=alarm.fetch_json, post=alarm.post_to_discord,
        main=None):
  try:
    overview, tasks = schedule.current(now, fetch, main)
  except release.ReleaseError as e:
    print('PROBLEM: %s' % e)
    return 1
  print('\n'.join(overview + [''] + schedule.describe(tasks, now.date())))
  text = message([t for t in tasks if t.state == 'late'])
  if not text:
    print('\nNothing is late.')
    return 0
  webhook = os.environ.get(alarm.WEBHOOK_VARIABLE, '').strip() if send else ''
  if not webhook:
    print('\nNot sent (%s). The message:\n\n%s' % (
        '$%s is not set' % alarm.WEBHOOK_VARIABLE if send else 'dry run',
        text))
    return 0
  if not post(webhook, text):
    return 1
  print('\nSent.')
  return 0


def main():
  parser = argparse.ArgumentParser(
      description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
  which = parser.add_mutually_exclusive_group()
  which.add_argument('--send', action='store_true',
                     help='post what\'s late to the Discord webhook in $%s' %
                     alarm.WEBHOOK_VARIABLE)
  which.add_argument('--test', action='store_true',
                     help='post one test message there instead')
  args = parser.parse_args()
  if args.test:
    return send_test()
  return run(args.send, datetime.datetime.now(datetime.timezone.utc))


if __name__ == '__main__':
  sys.exit(main())
