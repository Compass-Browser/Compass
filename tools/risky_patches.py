#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Says when a change touches code that keeps web pages contained.

  risky_patches.py [BASE [HEAD]]      default: origin/main and HEAD

Looks at what changed since HEAD left BASE, in patches/ (what each patch
does to Chromium, not the context that moves with an update) and in our own
code, and names the files that touch the sandbox, IPC, permissions, CSP,
navigation, network security or extensions' privileges. It's a reminder to
review those files with that in mind, not a verdict: it prints the category
and the file, nothing about the change, because its output is public. Tests,
docs, translations and third-party code are left out.

In GitHub Actions it also writes the job's summary and one warning. Exits
with 0 whatever it finds, and with 2 when git can't give it the change.
"""

import os
import re
import subprocess
import sys

NO_COMMIT = re.compile(r'0+\Z')

# Matched against our files' paths and, for patches, Chromium's.
SKIPPED_PATHS = re.compile(
    r'(^|/)(tests?|testdata|javatests|junit|UITests|Tests|docs|'
    r'website|help|branding)/|^third_party/|(_|\b)(unit|browser|ui_)?tests?\.\w+$|'
    r'Tests?\.(java|kt|swift)$|_test_\w+\.\w+$|'
    r'\.(md|xtb|grdp?|xcstrings|png|svg|ico|icon|webp|sha1|pbxproj|resolved|'
    r'vec|css)$|^patches/tests\.json$|^tools/risky_patches\.py$')

# (category, pattern of the path or None, pattern of a changed line or None).
# Paths are Chromium's for a patch, the repository's for our own files.
RULES = (
    ('Sandbox',
     r'(^|/)(sandbox|seccomp)|sandbox(ed)?_|\.sb$',
     r'kNoSandbox|no-sandbox|disable-setuid-sandbox|sandbox::(mojom|policy)|'
     r'GetSandboxType|SandboxType::|WebSandboxFlags::|'
     r'com\.apple\.security\.app-sandbox|allow-same-origin'),
    ('IPC (mojom)',
     r'\.mojom$|interface_binders|browser_exposed_\w+_interfaces|'
     r'(^|/)native_messaging/',
     r'mojo::(PendingReceiver|PendingAssociatedReceiver|ReportBadMessage)|'
     r'RegisterWebUIControllerInterfaceBinder|ReceivedBadMessage|'
     r'bad_message::|addJavascriptInterface|WKScriptMessageHandler'),
    ('Permissions',
     r'(^|/)(components|browser|content)/(\w+/)*permissions/|'
     r'content_settings|AndroidManifest\.xml$|\.entitlements$',
     r'ContentSettingsType::|blink::PermissionType|PermissionStatus::|'
     r'RequestMediaAccessPermission|<uses-permission|android:exported|'
     r'NS\w+UsageDescription|permissions_policy|requestMediaCapturePermission'
     ),
    ('CSP',
     r'content_security_policy|(^|/)csp/|csp_\w+\.(cc|h)$',
     r'Content-?Security-?Policy|CSPDirectiveName|unsafe-(inline|eval)|'
     r'\b(script|worker|frame|object|connect|child)-src\b|'
     r'TrustedTypes|trusted-types|DisableTrustedTypesCSP|BypassCSP'),
    ('Navigation',
     r'navigation_(throttle|request|policy)|site_(instance|isolation)|'
     r'url_handler|child_process_security_policy|'
     r'content_browser_client|render_frame(_host)?_impl',
     r'NavigationThrottle|BrowserURLHandler|IsolateOrigins|'
     r'(Grant|Can)\w*(Scheme|Origin|RequestURL|CommitURL)\b|'
     r'is_renderer_initiated|initiator_origin|javascript:|'
     r'ShouldOverrideUrlLoading|decidePolicyFor|kJavaScriptScheme'),
    ('Network and certificates',
     r'(^|/)(net|services/network)/(cert|ssl|http|cookies)|cert_verif|'
     r'network_context|network_security_config|(^|/)proxy_config',
     r'CertVerif|CertStatus|SSLConfig|SSLHostState|ignore-certificate|'
     r'InsecureSkipVerify|NSAllowsArbitraryLoads|serverTrust|'
     r'usesCleartextTraffic|web_security_enabled|SetIsolationInfo|'
     r'trusted_params|SameSite|CorsPolicy|Access-Control-Allow'),
    ('Extension privileges',
     r'component_extensions_allowlist|_(permission|api|manifest|behavior)_'
     r'features\.json$|extensions/common/(permissions|api)/|'
     r'crx_(installer|verifier|util)|sandboxed_unpacker',
     r'APIPermission|mojom::APIPermissionID|PermissionsData|'
     r'externally_connectable|ManifestLocation::kComponent|'
     r'IsAllowlisted|ExtensionInstallPolicy|InstallVerif|'
     r'ExtensionsUIDeveloperMode'),
)
RULES = tuple((category, path and re.compile(path, re.I),
               line and re.compile(line)) for category, path, line in RULES)


def git(*args):
  result = subprocess.run(('git', '-c', 'core.quotePath=true') + args,
                          capture_output=True, text=True, encoding='utf-8',
                          errors='replace', check=False)
  if result.returncode:
    raise RuntimeError('git %s failed: %s' % (args[0], printable(
        result.stderr)))
  return result.stdout


def printable(text):
  """|text| on one line, without what a log or Markdown would interpret."""
  return re.sub(r'[^\w./ +@=,-]+', '?', text.strip())[:300]


def parse_diff(diff):
  """{file: its changed lines} from a `git diff -U0`."""
  files = {}
  lines = None
  in_hunk = False
  for line in diff.split('\n'):
    if line.startswith('diff --git '):
      # "a/x b/x"; the names below replace it, but a binary file or a change
      # of mode has only this.
      match = re.match(r'diff --git "?a/(.*?)"? "?b/(.*?)"?$', line)
      lines = files.setdefault(match.group(2) if match else line[11:], [])
      in_hunk = False
    elif lines is None:
      continue
    elif line.startswith('@@'):
      in_hunk = True
    elif in_hunk and line[:1] in ('+', '-'):
      lines.append(line[1:])
    elif not in_hunk and line.startswith('rename from '):
      files.setdefault(line[12:], [])
  return files


def subject(path, lines):
  """(the file a change is about, its changed lines).

  For patches/x.patch: the Chromium file, and only the lines whose + or -
  changed. What's left are the patch's context and positions, which an
  update of Chromium moves.
  """
  if not (path.startswith('patches/') and path.endswith('.patch')):
    return path, lines
  target = None
  for line in lines:
    match = re.match(r'(?:\+\+\+ b|--- a)/(\S+)', line)
    if match:
      target = match.group(1)
  changed = [line[1:] for line in lines
             if line[:1] in ('+', '-') and not line.startswith(('+++', '---'))]
  return target, changed


def patch_target(path):
  """The Chromium file of a patch, from the patch or else its name."""
  try:
    with open(path, encoding='utf-8', errors='replace') as f:
      match = re.search(r'^diff --git a/(\S+) b/', f.read(4000), re.M)
      if match:
        return match.group(1)
  except OSError:
    pass
  # Removed: the name has the path with - for /.
  return path[len('patches/'):-len('.patch')].replace('-', '/')


def categorize(files, target_of=patch_target):
  """{category: [file as shown]} for parse_diff's answer."""
  found = {}
  for path, all_lines in sorted(files.items()):
    target, lines = subject(path, all_lines)
    is_patch = target != path
    if is_patch:
      target = target or target_of(path)
      if not lines and not any(l.startswith(('new file', 'GIT binary'))
                               for l in all_lines):
        continue  # Only moved.
    # Chromium's own third_party/ (Blink) isn't ours to leave out.
    if SKIPPED_PATHS.search(target if not is_patch else
                            re.sub(r'^third_party/', '', target)):
      continue
    code = [l for l in lines if not re.match(r'\s*(//|#(?!include)|\*|/\*)',
                                             l)]
    for category, by_path, by_line in RULES:
      if (by_path and by_path.search(target)) or (
          by_line and any(by_line.search(line) for line in code)):
        found.setdefault(category, []).append(path)
  return found


def changed_files(base, head):
  if NO_COMMIT.match(base):
    base = 'origin/main'  # A new branch: GitHub names no commit before.
  for name in (base, head):
    if name.startswith('-'):
      raise RuntimeError('not a commit: %s' % printable(name))
  # From where they parted, so that what others did meanwhile isn't ours.
  try:
    start = git('merge-base', base, head).strip()
  except RuntimeError:
    start = git('merge-base', 'origin/main', head).strip()  # Rewritten.
  return parse_diff(git('diff', '-U0', '--no-color', '--no-ext-diff',
                        '--no-textconv', '-M', start, head, '--'))


def summary(found):
  if not found:
    return 'No change to sandbox, IPC, permissions, CSP, navigation, ' \
           'network security or extension privileges.'
  lines = ['### Security review', '',
           'These files touch code that keeps web pages contained. Review '
           'them with that in mind.', '', '| Category | File |', '|---|---|']
  for category, _, _ in RULES:
    for path in found.get(category, []):
      lines.append('| %s | `%s` |' % (category, printable(path)))
  return '\n'.join(lines)


def main(argv=None):
  argv = sys.argv[1:] if argv is None else argv
  if len(argv) > 2 or '-h' in argv or '--help' in argv:
    print(__doc__.strip())
    return 0 if len(argv) <= 2 else 2
  try:
    found = categorize(changed_files(*(argv + ['origin/main', 'HEAD'][len(
        argv):])))
  except RuntimeError as e:
    print('risky_patches: %s' % e, file=sys.stderr)
    return 2
  text = summary(found)
  print(text)
  if os.environ.get('GITHUB_STEP_SUMMARY'):
    with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as f:
      f.write(text + '\n')
  if found and os.environ.get('GITHUB_ACTIONS') == 'true':
    print('::warning title=Security review::This change touches: %s. The '
          "files are in the job's summary." % ', '.join(
              c for c, _, _ in RULES if c in found))
  return 0


if __name__ == '__main__':
  sys.exit(main())
