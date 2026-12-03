# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Which test proves that each patch and override still works.

A Chromium update can apply every patch cleanly and still break what one of
them does: the hook moved, the function it wraps is no longer called, a
default changed. patches/tests.json names, for every patch and every
chromium_src override, how we know it still works:

  "build"                    compiling proves it (a dependency, a constant,
                             an icon);
  {"tests": ["Suite.Name"]}  these gtests exercise it (wildcards allowed; a
                             "binary:" prefix names an upstream test binary);
  {"manual": "what to do"}   a person checks it (DRM playback, the
                             installer, window frames);
  {"gap": "what to test"}    nothing proves it yet, and a test could.

`compass patches tests` checks the map and prints the gtest filters to run
after `compass update-chromium`; tools/tests checks the map on every pull
request, so a new patch without an entry fails there.
"""

from __future__ import annotations

import fnmatch
import json
import re
from pathlib import Path
from typing import Dict, Iterable, List, Set, Tuple

MAP = Path('patches') / 'tests.json'
UNIT_TESTS = 'compass_unittests'
BROWSER_TESTS = 'compass_browsertests'
KINDS = ('build', 'tests', 'manual', 'gap')

# Where Compass's C++ tests live; ios/ and server/ have their own runners.
_SKIPPED_DIRS = {'third_party', 'ios', 'server', 'android', 'website',
                 'node_modules', '.git', 'patches', 'out'}
_TEST_RE = re.compile(
    r'^\s*(IN_PROC_BROWSER_TEST_[FP]|TEST_F|TEST_P|TEST)\(\s*(\w+)\s*,\s*'
    r'(\w+)\s*\)', re.MULTILINE)


def targets(root: Path) -> Set[str]:
  """Every patch and override, as the map's keys spell them."""
  keys = set()
  patches_dir = root / 'patches'
  if patches_dir.is_dir():
    keys |= {'patches/' + p.relative_to(patches_dir).as_posix()
             for p in patches_dir.rglob('*.patch')}
  overrides_dir = root / 'chromium_src'
  if overrides_dir.is_dir():
    keys |= {'chromium_src/' + p.relative_to(overrides_dir).as_posix()
             for p in overrides_dir.rglob('*')
             if p.is_file() and p.name not in ('README.md', '.DS_Store')}
  return keys


def load(root: Path) -> Dict[str, object]:
  path = root / MAP
  if not path.is_file():
    return {}
  return json.loads(path.read_text(encoding='utf-8'))


def _source_files(root: Path) -> Iterable[Path]:
  for path in root.iterdir():
    if path.is_dir():
      if path.name in _SKIPPED_DIRS or path.name.startswith('.'):
        continue
      for f in path.rglob('*'):
        if f.suffix in ('.cc', '.mm') and f.is_file() and not any(
            part in _SKIPPED_DIRS for part in f.relative_to(root).parts):
          yield f


def test_index(root: Path) -> Dict[str, str]:
  """Compass's gtests, "Suite.Name" -> the binary that runs them.

  Browser tests run in compass_browsertests, the rest in compass_unittests.
  PRE_ steps are left out: the launcher runs them before their test.
  """
  index = {}
  for path in _source_files(root):
    text = path.read_text(encoding='utf-8', errors='replace')
    for macro, suite, name in _TEST_RE.findall(text):
      if name.startswith('PRE_'):
        continue
      binary = BROWSER_TESTS if macro.startswith('IN_PROC') else UNIT_TESTS
      index['%s.%s' % (suite, name)] = binary
  return index


def kind(entry: object) -> str:
  if entry == 'build':
    return 'build'
  if isinstance(entry, dict) and len(entry) == 1:
    (key, value), = entry.items()
    if key == 'tests' and isinstance(value, list) and value and all(
        isinstance(v, str) and v for v in value):
      return 'tests'
    if key in ('manual', 'gap') and isinstance(value, str) and value:
      return key
  return ''


def _split(pattern: str) -> Tuple[str, str]:
  """"unit_tests:Foo.*" -> ("unit_tests", "Foo.*"); no prefix -> ("", ...)."""
  binary, sep, name = pattern.partition(':')
  return (binary, name) if sep else ('', pattern)


def _matches(pattern: str, index: Dict[str, str]) -> List[str]:
  return [name for name in index if fnmatch.fnmatchcase(name, pattern)]


def problems(root: Path, index: Dict[str, str] | None = None) -> List[str]:
  """What's wrong with the map: missing or stale entries, entries that
  aren't one of the four kinds, and test names no test has."""
  if index is None:
    index = test_index(root)
  entries = load(root)
  found = targets(root)
  out = ['%s: no entry in %s' % (key, MAP.as_posix())
         for key in sorted(found - set(entries))]
  out += ['%s: in %s, but there is no such patch or override' %
          (key, MAP.as_posix()) for key in sorted(set(entries) - found)]
  for key, entry in sorted(entries.items()):
    k = kind(entry)
    if not k:
      out.append('%s: expected "build", {"tests": [...]}, {"manual": "..."} '
                 'or {"gap": "..."}' % key)
      continue
    if k != 'tests':
      continue
    for pattern in entry['tests']:
      binary, name = _split(pattern)
      if binary:
        if binary in (UNIT_TESTS, BROWSER_TESTS):
          out.append('%s: %s needs no prefix' % (key, pattern))
        continue  # An upstream binary: its tests aren't indexed.
      if not _matches(name, index):
        out.append('%s: no test matches %s' % (key, pattern))
  return out


def filters(root: Path,
            index: Dict[str, str] | None = None) -> Dict[str, List[str]]:
  """The gtest patterns to run, by binary, for every "tests" entry."""
  if index is None:
    index = test_index(root)
  out: Dict[str, Set[str]] = {}
  for entry in load(root).values():
    if kind(entry) != 'tests':
      continue
    for pattern in entry['tests']:
      binary, name = _split(pattern)
      if binary:
        out.setdefault(binary, set()).add(name)
        continue
      for b in {index[n] for n in _matches(name, index)}:
        out.setdefault(b, set()).add(name)
  return {b: sorted(p) for b, p in sorted(out.items())}


def by_kind(root: Path, wanted: str) -> Dict[str, str]:
  """Entries of one kind, key -> their note ("" for build and tests)."""
  out = {}
  for key, entry in sorted(load(root).items()):
    if kind(entry) == wanted:
      out[key] = entry[wanted] if wanted in ('manual', 'gap') else ''
  return out
