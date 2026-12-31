#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Checks the dependencies Dependabot can't see for known security holes.

  dependency_pins.py [--brief]

These are pinned in our own scripts, READMEs and manifests instead of a
lockfile (PINS below). For each, reads the pin from the repository and looks
it up in its project's published GitHub advisories and in OSV
(https://osv.dev). It also says when there's a newer release, or when
Firefox moved to another Bergamot: that alone isn't a failure.

Exits with 1 when an advisory covers a pin, and with 2 when a pin or a feed
can't be read or no longer looks as expected: that is never "up to date".

An advisory that was looked at and doesn't reach Compass goes in REVIEWED,
with the reason. This repository is public: write only what is already
public, and never why something *is* reachable.

--brief, which is always on in GitHub Actions because its logs are public,
prints counts only. Run it without on your own machine for the details.
$GITHUB_TOKEN, if set, goes to api.github.com alone (for its rate limit).

Not covered: what Dependabot and `npm audit` see (.github/dependabot.yml),
what comes with Chromium (chrome_release_alarm.py), Marian's copies of
CLI11, spdlog, Pathie, phf, mio, cnpy and half_float, whose versions aren't
recorded, the Flatpak runtime, and data (icons, fonts, translation models).
"""

import argparse
import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GITHUB = 'https://api.github.com/'
OSV_URL = 'https://api.osv.dev/v1/query'
NPM_URL = 'https://registry.npmjs.org/%s/latest'
BORINGSSL_URL = ('https://raw.githubusercontent.com/apple/swift-crypto/%s/'
                 'Sources/CCryptoBoringSSL/hash.txt')
FIREFOX_BERGAMOT_URL = (
    'https://raw.githubusercontent.com/mozilla-firefox/firefox/main/toolkit/'
    'components/translations/bergamot-translator/moz.yaml')

MAX_BYTES = 20 * 1024 * 1024
MAX_PAGES = 10

BERGAMOT_SCRIPT = 'tools/translation/update_bergamot.py'
SHA = r'[0-9a-f]{40}'
# Not a digit that belongs to a name: "pcre2-10.50" is 10.50, "v1.2" is 1.2.
VERSION = re.compile(r'(?<![\d.a-uw-z])(\d+(?:\.\d+)*)'
                     r'(?:-?(alpha|beta|rc|pre)[.-]?(\d*))?', re.I)
ADVISORY_ID = re.compile(r'[A-Z][A-Za-z]*-[\w-]{4,60}\Z', re.ASCII)
SEVERITIES = ('critical', 'high', 'medium', 'moderate', 'low')


def _bergamot(name):
  return (BERGAMOT_SCRIPT, r"'%s': \('[^']+',\s*'(%s)'\)" % (name, SHA))


# name: where the pin is written (a file and a pattern whose first group is
# it), and where to look it up:
#   version  the file and pattern of its version, when the pin is a commit
#   github   its repository there: published advisories
#   releases whether that repository's latest release is worth a line
#   osv      its package in OSV, looked up by version
#   commit   whether to look the pin up in OSV as a commit
#   npm      its npm package
PINS = {
    'Sparkle': {
        'pin': ('tools/compass_tool/sparkle.py', r"^VERSION = '([\d.]+)'"),
        'github': 'sparkle-project/Sparkle',
        'releases': True,
        'osv': ('SwiftURL', 'github.com/sparkle-project/Sparkle'),
    },
    'swift-crypto': {
        'pin': ('ios/scripts/fetch_boringssl.sh',
                r'^SWIFT_CRYPTO_TAG=([\d.]+)$'),
        'github': 'apple/swift-crypto',
        'releases': True,
        'osv': ('SwiftURL', 'github.com/apple/swift-crypto'),
    },
    # A new version also needs Sources/SyncProto generated again with the same
    # protoc-gen-swift.
    'swift-protobuf': {
        'pin': ('ios/CompassKit/Package.swift',
                r'apple/swift-protobuf\.git", exact: "([\d.]+)"'),
        'github': 'apple/swift-protobuf',
        'releases': True,
        'osv': ('SwiftURL', 'github.com/apple/swift-protobuf'),
    },
    # swift-crypto's copy: its revision comes from that release (boringssl).
    'BoringSSL (iOS)': {
        'pin': ('ios/scripts/fetch_boringssl.sh',
                r'^SWIFT_CRYPTO_TAG=([\d.]+)$'),
        'boringssl': True,
        'github': 'google/boringssl',
        'commit': True,
    },
    'Bergamot and Marian': {
        'pin': _bergamot('translations'),
        'github': 'mozilla/translations',
        'commit': True,
        'firefox': True,
    },
    'PCRE2': {
        'pin': _bergamot('pcre2'),
        'version': (BERGAMOT_SCRIPT, r'# pcre2-([\d.]+)$'),
        'github': 'PCRE2Project/pcre2',
        'releases': True,
        'commit': True,
    },
    'ssplit-cpp': {
        'pin': _bergamot('ssplit'),
        'github': 'browsermt/ssplit-cpp',
        'commit': True,
    },
    'intgemm': {
        'pin': _bergamot('intgemm'),
        'github': 'kpu/intgemm',
        'commit': True,
    },
    'onnxjs': {
        'pin': _bergamot('onnxjs'),
        'github': 'browsermt/onnxjs',
        'commit': True,
    },
    'simd_utils': {
        'pin': _bergamot('simd_utils'),
        'github': 'browsermt/simd_utils',
        'commit': True,
    },
    # Marian's copy says no version. 20 of its 28 source files are those of
    # 0.6.0 to 0.6.2, no other release has more.
    'yaml-cpp (in Marian)': {
        'pin': _bergamot('translations'),
        'fixed_version': '0.6.2',
        'github': 'jbeder/yaml-cpp',
        'osv': ('GIT', 'https://github.com/jbeder/yaml-cpp'),
    },
    'Readability': {
        'pin': ('common/reader/README.md', r'^- Version: \*\*([\d.]+)\*\*'),
        'github': 'mozilla/readability',
        'osv': ('npm', '@mozilla/readability'),
        'npm': '@mozilla/readability',
    },
    'Solar icons package': {
        'pin': ('third_party/solar/README.md',
                r'`@iconify-json/solar` ([\d.]+) '),
        'osv': ('npm', '@iconify-json/solar'),
    },
    'zypak (Flatpak)': {
        'pin': ('installer/linux/flatpak/io.github.Compass_Browser.Compass.yml',
                r'refi64/zypak\n\s+tag: v([\d.]+)$'),
        'github': 'refi64/zypak',
        'releases': True,
        'osv': ('GIT', 'https://github.com/refi64/zypak'),
    },
    # The Widevine helper's Electron and the tool that names its program.
    'castlabs Electron': {
        'pin': ('tools/widevine_helper.py', r"^ECS_VERSION = '([\d.]+)'"),
        'github': 'castlabs/electron-releases',
        'releases': True,
        'osv': ('npm', 'electron'),
    },
    'rcedit': {
        'pin': ('tools/widevine_helper.py', r"^RCEDIT_VERSION = '([\d.]+)'"),
        'github': 'electron/rcedit',
        'osv': ('npm', 'rcedit'),
    },
}

# pin name: {advisory id: why it doesn't reach Compass}.
REVIEWED = {
    # Saving compiled patterns, which nothing here does.
    'PCRE2': ('GHSA-q7rw-r7qq-2hx6',),
    # Crashes on YAML made for it. Marian reads the settings Compass writes
    # and the ones inside a translation model, whose SHA-256 is checked
    # against the list Compass ships before it's installed.
    'yaml-cpp (in Marian)': (
        'CVE-2018-20573',
        'CVE-2018-20574',
        'CVE-2019-6285',
        'CVE-2019-6292',
    ),
}


class FeedError(Exception):
  """A feed or a pin that can't be read or doesn't look as expected."""


# --- Downloading


class _NoRedirect(urllib.request.HTTPRedirectHandler):

  def redirect_request(self, *args, **kwargs):
    return None


def _open(request, timeout=30):
  # A redirect could carry the token to another host.
  return urllib.request.build_opener(_NoRedirect).open(request,
                                                       timeout=timeout)


def download(url, body=None, missing_ok=False, attempts=3):
  """The bytes at |url| and the next page's address, if it names one.

  With |missing_ok|, (None, None) for a 404.
  """
  token = (os.environ.get('GITHUB_TOKEN')
           if url.startswith(GITHUB) else None)
  data = json.dumps(body).encode() if body is not None else None
  error = ''
  for attempt in range(attempts):
    if attempt:
      time.sleep(3 * attempt)
    headers = {'User-Agent': 'compass-tools'}
    if data:
      headers['Content-Type'] = 'application/json'
    if token:
      headers['Authorization'] = 'Bearer ' + token
    try:
      with _open(urllib.request.Request(url, data, headers)) as response:
        content = response.read(MAX_BYTES + 1)
        link = response.headers.get('Link') or ''
      if len(content) > MAX_BYTES:
        raise FeedError('larger than %d bytes' % MAX_BYTES)
      following = re.search(r'<([^<>]+)>;\s*rel="next"', link)
      return content, following and following.group(1)
    except urllib.error.HTTPError as e:
      if e.code == 404 and missing_ok:
        return None, None
      error = 'HTTP %d' % e.code
      if e.code in (401, 403):
        # A workflow's token may be refused where nobody's isn't.
        token = None
    except OSError as e:
      error = type(e).__name__
  raise FeedError('no answer after %d attempts (%s)' % (attempts, error))


def get_json(url, body=None, missing_ok=False):
  content, following = download(url, body, missing_ok)
  if content is None:
    return None, None
  try:
    return json.loads(content.decode('utf-8')), following
  except ValueError:
    raise FeedError('the answer is not JSON') from None


# --- Versions


def version_key(text):
  """A version as a tuple that sorts, or None. A prerelease sorts before."""
  match = VERSION.search(text if isinstance(text, str) else '')
  if not match:
    return None
  numbers = [int(n) for n in match.group(1).split('.')]
  while numbers and numbers[-1] == 0:
    numbers.pop()
  stage = {'alpha': 0, 'pre': 0, 'beta': 1, 'rc': 2}.get(
      (match.group(2) or '').lower(), 3)
  return (tuple(numbers), stage, int(match.group(3) or 0))


def in_range(version, text):
  """Whether |version| is in an advisory's range, or None if it can't tell.

  People write these by hand: ">= 1.2, < 1.4", "<=1.4", "1.0 - 1.4", "All"
  (which says nothing: it stays when a fix is out).
  """
  text = (text or '').strip()
  key = version_key(version)
  between = re.match(r'v?(\d[\w.-]*)\s+(?:-|to)\s+v?(\d[\w.-]*)\Z', text)
  if between:
    return version_key(between.group(1)) <= key <= version_key(
        between.group(2))
  # "||" joins ranges, commas join the bounds of one.
  answers = []
  for part in re.split(r'\|\|', text):
    inside = True
    for bound in re.split(r',|\s+(?=[<>=])', part.strip()):
      bound = bound.strip()
      if not bound:
        continue
      match = re.match(r'(<=|>=|<|>|==?)?\s*v?(\d+(?:\.\d+)*'
                       r'(?:-?(?:alpha|beta|rc|pre)[.-]?\d*)?)\Z', bound,
                       re.I)
      if not match:
        return None
      limit = version_key(match.group(2))
      inside = inside and {
          '<': key < limit, '<=': key <= limit, '>': key > limit,
          '>=': key >= limit}.get(match.group(1), key == limit)
    answers.append(inside)
  return any(answers) if text else None


# --- Reading the pins


def read_pattern(root, where):
  path, pattern = where
  try:
    text = (root / path).read_text(encoding='utf-8')
  except OSError:
    raise FeedError('%s is missing' % path) from None
  found = set(re.findall(pattern, text, re.M))
  if len(found) != 1:
    raise FeedError('%s has %s' % (path, 'no pin where it was'
                                   if not found else 'more than one pin'))
  return found.pop()


def clean(text, limit=110):
  """Someone else's text on one line of plain characters."""
  text = re.sub(r'[^\x20-\x7e]+', ' ', text if isinstance(text, str) else '')
  return text[:limit].strip()


# --- The feeds. Each advisory: {'ids': set, 'severity', 'title', 'unsure'}.


def github_advisories(repository, version):
  """The repository's advisories that cover |version|.

  With no version (the pin is a commit of a project without releases), all.
  """
  url = GITHUB + 'repos/%s/security-advisories?state=published&per_page=100' % (
      repository)
  found = []
  for _ in range(MAX_PAGES):
    page, url = get_json(url)
    if not isinstance(page, list):
      raise FeedError("GitHub's advisories have an unexpected form")
    for item in page:
      try:
        ids = {item['ghsa_id']} | ({item['cve_id']} - {None})
        ranges = item['vulnerabilities'] or []
        if item['state'] != 'published' or item.get('withdrawn_at'):
          continue
        covered, unsure = _covers(version, ranges)
        severity = item['severity']
        title = item['summary']
      except (KeyError, TypeError):
        raise FeedError(
            "GitHub's advisories have an unexpected form") from None
      if covered:
        found.append({'ids': ids, 'severity': severity, 'title': title,
                      'unsure': unsure})
    if not url:
      return found
    if not url.startswith(GITHUB):
      raise FeedError("GitHub's next page is elsewhere")
  raise FeedError('more than %d pages of advisories' % MAX_PAGES)


def _covers(version, ranges):
  """(covered, unsure) for an advisory's list of ranges."""
  if version is None or not ranges:
    return True, True
  unsure = False
  for entry in ranges:
    inside = in_range(version, entry.get('vulnerable_version_range'))
    if inside:
      return True, False
    if inside is None:
      # Unreadable: covered, unless we have the versions that fixed it.
      patched = [version_key(m.group(0)) for m in VERSION.finditer(
          entry.get('patched_versions') or '')]
      if not patched:
        unsure = True
      elif version_key(version) < max(patched):
        return True, False
  return unsure, unsure


def osv_advisories(query):
  found = []
  body = dict(query)
  for _ in range(MAX_PAGES):
    answer, _ = get_json(OSV_URL, body)
    if not isinstance(answer, dict) or not isinstance(
        answer.get('vulns', []), list):
      raise FeedError("OSV's answer has an unexpected form")
    for item in answer.get('vulns', []):
      if not isinstance(item, dict) or not isinstance(item.get('id'), str):
        raise FeedError("OSV's answer has an unexpected form")
      if item.get('withdrawn'):
        continue
      specific = item.get('database_specific')
      severity = specific.get('severity') if isinstance(specific,
                                                        dict) else None
      found.append({'ids': {item['id']} | set(item.get('aliases') or []),
                    'severity': severity,
                    'title': item.get('summary') or item.get('details'),
                    'unsure': False})
    if not answer.get('next_page_token'):
      return found
    body['page_token'] = answer['next_page_token']
  raise FeedError('more than %d pages from OSV' % MAX_PAGES)


def merge(advisories):
  """One entry for each hole, whatever the feeds call it."""
  merged = []
  for advisory in advisories:
    advisory = dict(advisory, ids=set(advisory['ids']))
    for other in [m for m in merged if m['ids'] & advisory['ids']]:
      merged.remove(other)
      advisory['ids'] |= other['ids']
      advisory['unsure'] = advisory['unsure'] and other['unsure']
      advisory['severity'] = other['severity'] or advisory['severity']
      advisory['title'] = other['title'] or advisory['title']
    merged.append(advisory)
  return merged


def latest_release(repository):
  release, _ = get_json(GITHUB + 'repos/%s/releases/latest' % repository)
  tag = release.get('tag_name') if isinstance(release, dict) else None
  if version_key(tag) is None:
    raise FeedError('its latest release has no version')
  return VERSION.search(tag).group(0)


def latest_npm(package):
  answer, _ = get_json(NPM_URL % urllib.parse.quote(package, safe='@'))
  version = answer.get('version') if isinstance(answer, dict) else None
  if version_key(version) is None:
    raise FeedError("npm's answer has no version")
  return VERSION.search(version).group(0)


def find_revision(url, pattern, what):
  content, _ = download(url)
  match = re.search(pattern, content.decode('utf-8', 'replace'), re.M)
  if not match:
    raise FeedError('%s names no revision' % what)
  return match.group(1)


# --- The check


def check(name, spec, root):
  """{'pin', 'advisories', 'notes', 'errors'} for one dependency."""
  result = {'pin': '?', 'advisories': [], 'notes': [], 'errors': []}
  try:
    pin = read_pattern(root, spec['pin'])
    if spec.get('boringssl'):
      pin = find_revision(BORINGSSL_URL % pin, r'at revision (%s)\b' % SHA,
                          "swift-crypto's hash.txt")
    version = spec.get('fixed_version') or (
        read_pattern(root, spec['version']) if 'version' in spec else
        None if re.match(SHA + r'\Z', pin) else pin)
  except FeedError as e:
    result['errors'].append(str(e))
    return result
  result['pin'] = version or pin[:12]

  advisories = []

  def attempt(what, function, *args):
    try:
      return function(*args)
    except FeedError as e:
      result['errors'].append('%s: %s' % (what, e))
      return None

  if 'github' in spec:
    advisories += attempt('GitHub advisories', github_advisories,
                          spec['github'], version) or []
  if 'osv' in spec:
    ecosystem, package = spec['osv']
    advisories += attempt('OSV', osv_advisories, {
        'version': version,
        'package': {'ecosystem': ecosystem, 'name': package}}) or []
  if spec.get('commit'):
    advisories += attempt('OSV', osv_advisories, {'commit': pin}) or []
  reviewed = REVIEWED.get(name, {})
  for advisory in merge(advisories):
    if advisory['ids'] & set(reviewed):
      continue
    ids = sorted((i for i in advisory['ids'] if ADVISORY_ID.match(str(i))),
                 key=lambda i: (not i.startswith('GHSA'), i))
    severity = str(advisory['severity']).lower()
    result['advisories'].append({
        'id': ids[0] if ids else '(unreadable id)',
        'severity': severity if severity in SEVERITIES else 'unrated',
        'title': clean(advisory['title']), 'unsure': advisory['unsure']})
  order = {s: i for i, s in enumerate(SEVERITIES)}
  result['advisories'].sort(key=lambda a: (order.get(a['severity'], 9),
                                           a['id']))

  newest = None
  if spec.get('releases'):
    newest = attempt('latest release', latest_release, spec['github'])
  elif 'npm' in spec:
    newest = attempt('latest release', latest_npm, spec['npm'])
  if newest and version_key(newest) > version_key(version):
    result['notes'].append('%s is out' % newest)
  if spec.get('firefox'):
    theirs = attempt("Firefox's pin", find_revision, FIREFOX_BERGAMOT_URL,
                     r'^\s+revision: (%s)$' % SHA, "Firefox's moz.yaml")
    if theirs and theirs != pin:
      result['notes'].append('Firefox moved to %s' % theirs[:12])
  return result


def report(results, brief):
  """The text to print and the exit code."""
  affected = [n for n, r in results.items() if r['advisories']]
  failed = [n for n, r in results.items() if r['errors']]
  behind = [n for n, r in results.items() if r['notes']]
  lines = []
  if not brief:
    for name, result in results.items():
      state = ('%d known holes' % len(result['advisories'])
               if len(result['advisories']) != 1 else '1 known hole')
      if not result['advisories']:
        state = 'not checked' if result['errors'] else 'none known'
      lines.append('%-22s %-14s %s' % (
          name, result['pin'], ', '.join([state] + result['notes'])))
      for a in result['advisories']:
        lines.append('    %-9s %s  %s%s' % (
            a['severity'], a['id'], a['title'],
            '  (range unclear: check by hand)' if a['unsure'] else ''))
      for error in result['errors']:
        lines.append('    ERROR     %s' % error)
    lines.append('')
  lines.append('%d pins: %d with known holes, %d with a newer version, %d '
               'not fully checked.' % (len(results), len(affected),
                                       len(behind), len(failed)))
  if brief and (affected or failed):
    lines.append('For which ones, run tools/dependency_pins.py on your own '
                 'machine.')
  return '\n'.join(lines), 2 if failed else 1 if affected else 0


def main(argv=None):
  parser = argparse.ArgumentParser(
      description=__doc__.splitlines()[0],
      formatter_class=argparse.RawDescriptionHelpFormatter)
  parser.add_argument('--brief', action='store_true',
                      help='counts only, for public logs')
  args = parser.parse_args(argv)
  brief = args.brief or os.environ.get('GITHUB_ACTIONS') == 'true'
  results = {name: check(name, spec, ROOT) for name, spec in PINS.items()}
  text, code = report(results, brief)
  print(text)
  return code


if __name__ == '__main__':
  sys.exit(main())
