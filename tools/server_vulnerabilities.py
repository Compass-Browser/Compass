#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Runs govulncheck on the sync server, less what was reviewed.

  server_vulnerabilities.py

Lists the known holes (vuln.go.dev, public) in code the server reaches, in
Go and in its modules. govulncheck can't be told that one doesn't matter, so
those are in REVIEWED, with the reason. This repository is public: write
only what is already public, and never why something *is* reachable.

Exits with 1 when there's a hole that isn't in REVIEWED, and with 2 when
govulncheck couldn't run: that is never "none".
"""

import json
import subprocess
import sys
from pathlib import Path

SERVER = Path(__file__).resolve().parent.parent / 'server'
GOVULNCHECK = 'golang.org/x/vuln/cmd/govulncheck@v1.11.0'

REVIEWED = {
    # Also shown for programs without it: the entry names no functions.
    'GO-2026-4316': 'only in chi\'s RedirectSlashes, which the server and '
                    'bat-go, where chi v4 comes from, don\'t use',
}


class CannotRun(Exception):
  """govulncheck's output isn't a complete answer."""


def messages(text: str) -> list:
  decoder, at, found = json.JSONDecoder(), 0, []
  while text[at:].strip():
    at += len(text[at:]) - len(text[at:].lstrip())
    try:
      message, at = decoder.raw_decode(text, at)
    except ValueError as error:
      raise CannotRun('unexpected output: %s' % error) from None
    found.append(message)
  return found


def reached(text: str) -> dict:
  """{id: summary} of the holes in functions that the server calls."""
  found = messages(text)
  if not any('config' in m for m in found) or not any(
      'SBOM' in m or 'progress' in m for m in found):
    raise CannotRun('no answer from govulncheck')
  summaries = {m['osv']['id']: m['osv'].get('summary', '')
               for m in found if 'osv' in m}
  ids = {m['finding']['osv'] for m in found
         if 'finding' in m and 'function' in m['finding']['trace'][0]}
  return {i: summaries.get(i, '') for i in sorted(ids)}


def main() -> int:
  # In this format it exits with 0 whether or not it found anything.
  result = subprocess.run(['go', 'run', GOVULNCHECK, '-format', 'json',
                           './...'], cwd=SERVER, capture_output=True,
                          text=True)
  try:
    if result.returncode:
      raise CannotRun(result.stderr.strip()[-2000:])
    holes = reached(result.stdout)
  except CannotRun as error:
    print('govulncheck: %s' % error, file=sys.stderr)
    return 2
  new = {i: s for i, s in holes.items() if i not in REVIEWED}
  for vulnerability, summary in new.items():
    print('%s  %s\n    https://pkg.go.dev/vuln/%s' %
          (vulnerability, summary, vulnerability))
  for vulnerability in holes:
    if vulnerability in REVIEWED:
      print('%s  reviewed: %s' % (vulnerability, REVIEWED[vulnerability]))
  print('%d known holes in code the server reaches.' % len(new))
  return 1 if new else 0


if __name__ == '__main__':
  sys.exit(main())
