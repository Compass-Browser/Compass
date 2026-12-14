#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Writes the help center's list of bangs from the built-in ones.

The bangs Compass knows are kBangs in components/omnibox/bangs.cc
(docs/design/command-bar.md, "Bangs"). This reads that table and writes
help/src/content/docs/guide/bangs.md: how bangs work, then every site with
its bangs. Run it after changing the list; tools/tests/test_help_bangs.py
fails while the page is behind it.

  python3 tools/website/help_bangs.py          # writes the page
  python3 tools/website/help_bangs.py --check  # exits 1 if it is stale
"""

import argparse
import re
import sys
from pathlib import Path
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'components' / 'omnibox' / 'bangs.cc'
PAGE = ROOT / 'help' / 'src' / 'content' / 'docs' / 'guide' / 'bangs.md'

ENTRY = re.compile(r'\{\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)"\s*\}')

INTRO = """\
---
title: Bangs
description: Type !yt, !w or another bang before or after your search to search that site directly, whatever your search engine.
sidebar:
  order: 5.5
---

<!-- Written by tools/website/help_bangs.py from components/omnibox/bangs.cc:
     change the list there, then run the script. -->

A bang searches one site directly, whatever your search engine. Type it
before or after what you're looking for, in the command bar or the address
bar:

- `!yt cute cats` or `cute cats !yt` searches YouTube for "cute cats".
- `!w` alone opens the site's front page, here Wikipedia's.

Bangs work in Compass on Mac, Windows, Linux and Android, not yet on iPhone
and iPad.

## Your own bangs

Any search engine or site search shortcut you have works as a bang too: its
shortcut is the bang. With a shortcut "wiki", `!wiki tea` searches with it.
On the desktop, add or change them in **Settings › General › Manage search
engines and site search**.

## Turn bangs off

On the desktop, in **Settings › General**, turn off **Bangs**. Typing `!yt cats` is then an
ordinary search.

## Every bang

"""


def read_bangs(source):
  """[(trigger, name, url)] from bangs.cc's kBangs table, in its order."""
  start = source.index('kBangs[] = {')
  end = source.index('};', start)
  return ENTRY.findall(source[start:end])


def site_of(url):
  host = urlsplit(url.replace('{q}', 'q')).hostname or ''
  return host.removeprefix('www.')


def render(bangs):
  """The page: the intro, then a table of sites by name with their bangs."""
  sites = {}
  for trigger, name, url in bangs:
    site = sites.setdefault(name, {'triggers': [], 'host': site_of(url)})
    site['triggers'].append(trigger)
  lines = [
      f'{len(bangs)} bangs for {len(sites)} sites.', '',
      '| Site | Bang | Searches |', '|---|---|---|'
  ]
  for name in sorted(sites, key=str.casefold):
    site = sites[name]
    triggers = ', '.join(f'`!{t}`' for t in sorted(site['triggers']))
    # A "|" would end the cell (Wolfram|Alpha).
    cell = name.replace('|', '\\|')
    lines.append(f'| {cell} | {triggers} | {site["host"]} |')
  return INTRO + '\n'.join(lines) + '\n'


def main(argv=None):
  parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
  parser.add_argument('--check', action='store_true',
                      help='exit 1 if the page is behind bangs.cc')
  args = parser.parse_args(argv)
  page = render(read_bangs(SOURCE.read_text(encoding='utf-8')))
  if args.check:
    if not PAGE.exists() or PAGE.read_text(encoding='utf-8') != page:
      print(f'{PAGE.relative_to(ROOT)} is stale: run {__file__}',
            file=sys.stderr)
      return 1
    return 0
  PAGE.write_text(page, encoding='utf-8', newline='\n')
  print(f'wrote {PAGE.relative_to(ROOT)}')
  return 0


if __name__ == '__main__':
  sys.exit(main())
