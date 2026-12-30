#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Packages the Widevine helper for Windows (docs/design/widevine-helper.md).

  widevine_helper.py OUT [--icon ICO] [--cache DIR]

Run it on Windows (rcedit is a Windows program). OUT, which must not exist,
becomes castlabs' Electron with the helper's files, its program named
compass_widevine_helper.exe with Compass's name and icon: the Windows volume
mixer shows them while it plays.

Then, in this order: the Windows code signature, and last the VMP signature,
which covers the program as it is and is lost with any change to it:

  python -m castlabs_evs.vmp sign-pkg OUT

The downloads are pinned by SHA-256 and kept in the cache.
"""

import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / 'media/webkit/widevine_helper'
# Not its tests.
APP_FILES = ('main.js', 'package.json', 'player.html', 'player.js',
             'preload.js')
# The repository is src/compass in the Chromium checkout.
ICON = ROOT.parent / 'chrome/app/theme/chromium/win/chromium.ico'
PROGRAM = 'compass_widevine_helper.exe'

ECS_VERSION = '45.5.0'
ECS_URL = ('https://github.com/castlabs/electron-releases/releases/download/'
           f'v{ECS_VERSION}%2Bwvcus/'
           f'electron-v{ECS_VERSION}%2Bwvcus-win32-x64.zip')
ECS_SHA256 = '395da63f026e8327dee5dde28f493290ffd8ef6fa7b428dc46fbcd5ab9913dc5'
RCEDIT_VERSION = '2.0.0'
RCEDIT_URL = ('https://github.com/electron/rcedit/releases/download/'
              f'v{RCEDIT_VERSION}/rcedit-x64.exe')
RCEDIT_SHA256 = (
    '3e7801db1a5edbec91b49a24a094aad776cb4515488ea5a4ca2289c400eade2a')

# What Windows shows for the program.
STRINGS = {
    'FileDescription': 'Compass',
    'ProductName': 'Compass',
    'CompanyName': 'The Compass Authors',
    'InternalName': 'compass_widevine_helper',
    'OriginalFilename': PROGRAM,
}


def sha256(path):
  with open(path, 'rb') as file:
    return hashlib.file_digest(file, 'sha256').hexdigest()


def fetch(url, digest, cache):
  """The cached download of `url`, checked against `digest` every time."""
  path = Path(cache) / f'{digest[:16]}-{url.rsplit("/", 1)[1]}'
  if not path.exists():
    path.parent.mkdir(parents=True, exist_ok=True)
    part = path.with_name(path.name + '.part')
    with urllib.request.urlopen(url, timeout=60) as response, \
        open(part, 'wb') as file:
      shutil.copyfileobj(response, file)
    part.replace(path)
  if sha256(path) != digest:
    path.unlink()
    raise SystemExit(f'{url}: not the pinned file; removed')
  return path


def rcedit_command(rcedit, program, icon):
  command = [str(rcedit), str(program), '--set-icon', str(icon)]
  for name, value in STRINGS.items():
    command += ['--set-version-string', name, value]
  return command


def package(out, icon, ecs_zip, rcedit, run=subprocess.run):
  out = Path(out)
  if out.exists():
    raise SystemExit(f'{out} exists')
  with zipfile.ZipFile(ecs_zip) as archive:
    archive.extractall(out)
  program = out / PROGRAM
  (out / 'electron.exe').rename(program)
  app = out / 'resources/app'
  app.mkdir()
  for name in APP_FILES:
    shutil.copyfile(APP / name, app / name)
  run(rcedit_command(rcedit, program, icon), check=True)
  return program


def main(argv=None):
  parser = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
  parser.add_argument('out')
  parser.add_argument('--icon', default=ICON, type=Path)
  parser.add_argument('--cache', type=Path,
                      default=Path(tempfile.gettempdir()) /
                      'compass-widevine-helper')
  args = parser.parse_args(argv)
  if sys.platform != 'win32':
    parser.error('rcedit needs Windows')
  if not args.icon.is_file():
    parser.error(f'no icon at {args.icon}')
  program = package(args.out, args.icon,
                    fetch(ECS_URL, ECS_SHA256, args.cache),
                    fetch(RCEDIT_URL, RCEDIT_SHA256, args.cache))
  print(f'{program}: ready to sign')


if __name__ == '__main__':
  main()
