#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Compass's mirror of Chromium's spellcheck dictionaries.

  mirror_dictionaries.py --src DIR [--upload]

Linux, and Windows for languages it has no dictionary for, download a
language's dictionary (docs/design/privacy.md). Lists the ones this
Chromium asks for (GetVersionedFileName() in
components/spellcheck/common/spellcheck_common.cc), which its checkout holds
in third_party/hunspell_dictionaries, and fails if the mirror lacks any.

A file's name has its version, and a file is never replaced or removed, so
every Compass ever built finds its own. Run it with --upload before each
Chromium rebase ships.

  --src DIR   the Chromium checkout's src
  --upload    copy to the mirror the files it doesn't have yet (needs npx for
              wrangler, signed in to the account with the bucket)
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request

BUCKET = 'compass-assets'
PREFIX = 'spellcheck/'
MIRROR = 'https://assets.compassbrowser.org/' + PREFIX
COMMON = 'components/spellcheck/common/spellcheck_common.cc'
DICTIONARIES = 'third_party/hunspell_dictionaries'


def file_names(source):
  """The .bdic files spellcheck_common.cc's code can name."""
  languages, _, versions = source.partition('GetVersionedFileName(')
  regions = re.findall(r'\{"[\w-]+", "([\w-]+)"\}', languages)
  special = dict(re.findall(r'\{"([\w-]+)", "(-\d+-\d+)"\}', versions))
  default = re.search(r'kDefaultVersionString\[\] = "(-\d+-\d+)"', versions)
  if not regions or not default:
    raise ValueError('%s has changed' % COMMON)
  return sorted({r + special.get(r, default.group(1)) + '.bdic'
                 for r in regions})


def mirrored(name, size):
  """Whether the mirror serves the file (by its size)."""
  # The browser asks for the name in lower case.
  request = urllib.request.Request(MIRROR + name.lower(), method='HEAD',
                                   headers={'User-Agent': 'compass-tools'})
  try:
    with urllib.request.urlopen(request, timeout=60) as response:
      return int(response.headers.get('Content-Length', -1)) == size
  except (urllib.error.URLError, OSError):
    return False


def upload(path, name):
  with tempfile.TemporaryDirectory() as temp:
    subprocess.run(
        ['npx', '--yes', 'wrangler@4', 'r2', 'object', 'put',
         '%s/%s%s' % (BUCKET, PREFIX, name.lower()), '--file', path,
         '--remote',
         '--content-type', 'application/octet-stream',
         '--cache-control', 'public, max-age=31536000, immutable'],
        # In the temporary folder: wrangler leaves a .wrangler cache behind.
        cwd=temp, check=True, stdout=subprocess.DEVNULL)


def main():
  parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
  parser.add_argument('--src', required=True)
  parser.add_argument('--upload', action='store_true')
  args = parser.parse_args()
  src = os.path.abspath(args.src)
  with open(os.path.join(src, COMMON), encoding='utf-8') as f:
    names = file_names(f.read())

  def handle(name):
    """Uploads the file if it should; returns whether the mirror has it."""
    path = os.path.join(src, DICTIONARIES, name)
    if mirrored(name, os.path.getsize(path)):
      return True
    if args.upload:
      upload(path, name)
      print('uploaded ' + name, flush=True)
    return args.upload

  with concurrent.futures.ThreadPoolExecutor(4) as pool:
    done = list(pool.map(handle, names))
  missing = [name for name, there in zip(names, done) if not there]
  if missing:
    sys.exit('Not on the mirror:\n' + '\n'.join(missing))
  print('%d dictionaries on the mirror' % len(names))


if __name__ == '__main__':
  main()
