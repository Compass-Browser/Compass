# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""A Linux release built on a Linux machine over SSH (`compass release
build-linux`, docs/building.md, "Linux releases").

Which machine, and how to get to its checkout, is in linux-builder.json in
the release folder (release.py), never in the repository:

  {"host": "user@server",
   "shell": "docker exec -i -u build <container> bash",
   "repository": "/work/compass",
   "lock": "/work/checkout.lock",
   "jobs": 18}

"shell" is what runs a script from its standard input there (default: bash).
"lock" is a file others who use the checkout flock too. "shell", "lock" and
"jobs" are optional.

The build doesn't end with the SSH connection: running the same command again
follows it.
"""

from __future__ import annotations

import hashlib
import json
import re
import shlex
import shutil
import subprocess
from pathlib import Path
from typing import Dict, List

from . import flatpak_remote, linux_package
from .process import CommandError
from .release import RELEASE_DIR

CONFIG = RELEASE_DIR / 'linux-builder.json'
# Where the packages are brought to (`compass monitor` looks there too).
BUILDS = Path.home() / 'Builds' / 'compass'
BUILD_CONFIG, CPU = 'portable', 'x64'
# flock's exit code when someone else has the lock.
LOCKED = 75

# Goes to the repository and finds the checkout's out directory.
ENTER = '''\
cd %(repository)s || exit 1
out=$(tools/compass info | sed -n 's/^chromium dir: *//p')/src/out
'''

JOB = '''\
set -e
if [ -n "$(git status --porcelain)" ]; then
  echo "$PWD has uncommitted changes"
  exit 1
fi
git fetch --quiet origin
commit=$(git rev-parse --quiet --verify origin/%(ref)s^{commit} ||
         git rev-parse --verify %(ref)s^{commit})
git checkout --quiet --detach "$commit"
git submodule --quiet update --init
echo "== Linux release %(version)s for the %(channel)s channel, from $(git log -1 --format='%%h %%s')"
tools/compass gen %(config)s --cpu %(cpu)s
tools/compass package -c %(config)s --cpu %(cpu)s --build --flatpak \\
  --channel %(channel)s --version %(version)s%(jobs)s
'''

START = ENTER + '''\
job="$out/linux-release/%(version)s-%(channel)s"
mkdir -p "$out/linux-release"
if ! grep -qs -- "$job" "/proc/$(cat "$job.pid" 2>/dev/null)/cmdline"; then
  rm -f "$job.status"
  cat > "$job.sh" <<'END_OF_JOB'
%(job)sEND_OF_JOB
  setsid nohup bash -c '%(lock)sbash "$1.sh"; echo $? > "$1.status"' \\
    job "$job" > "$job.log" 2>&1 < /dev/null &
  echo $! > "$job.pid"
fi
tail -n +1 -f --pid="$(cat "$job.pid")" "$job.log"
exit "$(cat "$job.status")"
'''

FETCH = ENTER + '''\
cd "$out/%(out_dir)s" && tar -cf - Compass-%(version)s-linux-x64.*
'''


def load(config: Path = CONFIG) -> Dict:
  try:
    data = json.loads(config.read_text())
  except FileNotFoundError:
    raise CommandError(
        'no Linux builder: write %s (docs/building.md, "Linux releases"), or '
        'build on Windows with `compass package`' % config)
  except ValueError as e:
    raise CommandError('%s: %s' % (config, e))
  for key in ('host', 'repository'):
    if not isinstance(data.get(key), str) or not data[key]:
      raise CommandError('%s: no "%s"' % (config, key))
  return data


def ssh(builder: Dict) -> List[str]:
  """Runs a script given on stdin on the builder. A dead connection ends in a
  few minutes instead of hanging."""
  return ['ssh', '-o', 'ServerAliveInterval=30', '-o', 'ServerAliveCountMax=6',
          builder['host'], builder.get('shell') or 'bash']


def start_script(builder: Dict, version: str, channel: str, ref: str) -> str:
  lock = ''
  if builder.get('lock'):
    # Not inherited (-o): something a build leaves running would keep it.
    lock = 'flock -n -o -E %d "%s" ' % (LOCKED, builder['lock'])
  job = JOB % {
      'ref': shlex.quote(ref), 'version': version,
      'channel': channel, 'config': BUILD_CONFIG, 'cpu': CPU,
      'jobs': ' -j %d' % builder['jobs'] if builder.get('jobs') else '',
  }
  return START % {'repository': shlex.quote(builder['repository']),
                  'version': version, 'channel': channel, 'job': job,
                  'lock': lock}


def fetch_script(builder: Dict, version: str) -> str:
  return FETCH % {'repository': shlex.quote(builder['repository']),
                  'version': version,
                  'out_dir': 'Portable-' + CPU}


def destination(version: str, channel: str, builds: Path) -> Path:
  """linux-<version>, or linux-<version>-<channel> when that one holds the
  release's packages for another channel (one built again to promote it)."""
  folder = builds / ('linux-' + version)
  sidecar = folder / linux_package.package_name(version, 'json')
  if sidecar.is_file() and \
      json.loads(sidecar.read_text()).get('channel') != channel:
    return folder.with_name(folder.name + '-' + channel)
  return folder


def check(folder: Path, version: str, channel: str) -> Path:
  """The tarball in |folder|, once everything `release publish-linux` needs
  is there and is this release's."""
  def name(ext: str) -> Path:
    return folder / linux_package.package_name(version, ext)

  for ext in ('json', 'tar.xz', 'flatpak'):
    if not name(ext).is_file() or not name(ext).stat().st_size:
      raise CommandError('the builder sent no %s' % name(ext).name)
  info = json.loads(name('json').read_text())
  if (info.get('version'), info.get('channel')) != (version, channel):
    raise CommandError('%s is for %s (%s)' % (
        name('json').name, info.get('version'), info.get('channel')))
  if str(info.get('commit', '')).endswith('-dirty'):
    raise CommandError('built with uncommitted changes (%s)' % info['commit'])
  try:
    image = flatpak_remote.Image(name('oci'), version)
  except (OSError, flatpak_remote.RemoteError) as e:
    raise CommandError('%s: %s' % (name('oci').name, e))
  if not image.ref.endswith(
      '/x86_64/' + flatpak_remote.FLATPAK_BRANCHES[channel]):
    raise CommandError('%s holds %s' % (name('oci').name, image.ref))
  for asset, blob in image.layers:
    digest = hashlib.sha256()
    with blob.open('rb') as f:
      for chunk in iter(lambda: f.read(1 << 20), b''):
        digest.update(chunk)
    if digest.hexdigest() != blob.name:
      raise CommandError('%s doesn\'t match its digest' % asset)
  return name('tar.xz')


def fetch(builder: Dict, version: str, folder: Path) -> None:
  partial = folder.with_name(folder.name + '.partial')
  shutil.rmtree(partial, ignore_errors=True)
  partial.mkdir(parents=True)
  with subprocess.Popen(ssh(builder), stdin=subprocess.PIPE,
                        stdout=subprocess.PIPE) as remote:
    remote.stdin.write(fetch_script(builder, version).encode())
    remote.stdin.close()
    unpacked = subprocess.run(['tar', '-xf', '-', '-C', str(partial)],
                              stdin=remote.stdout)
  if remote.returncode or unpacked.returncode:
    raise CommandError('could not copy the packages from %s' %
                       builder['host'])
  shutil.rmtree(folder, ignore_errors=True)
  partial.rename(folder)


def build(version: str, channel: str, ref: str, config: Path = CONFIG,
          builds: Path = BUILDS) -> Path:
  """Builds and packages |ref| on the builder, copies the packages here and
  checks them. Returns the tarball."""
  if not re.fullmatch(r'[\w.-]+', version):
    raise CommandError('not a version: ' + version)
  builder = load(config)
  print('building %s on %s; if this stops, the build goes on, and the same '
        'command with this version follows it' % (version, builder['host']),
        flush=True)
  code = subprocess.run(
      ssh(builder), text=True,
      input=start_script(builder, version, channel, ref)).returncode
  if code == LOCKED:
    raise CommandError('something else is using the checkout on %s (%s)' %
                       (builder['host'], builder['lock']))
  if code == 255:
    raise CommandError('lost the connection to %s; the build may still be '
                       'running: the same command with version %s follows it'
                       % (builder['host'], version))
  if code:
    raise CommandError('the build on %s failed (%d)' %
                       (builder['host'], code))
  folder = destination(version, channel, builds)
  fetch(builder, version, folder)
  return check(folder, version, channel)
