#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Packages the Widevine helper for Windows (docs/design/widevine-helper.md).

  widevine_helper.py make FOLDER [--icon ICO] [--cache DIR]
  widevine_helper.py sign FOLDER
  widevine_helper.py pack FOLDER ZIP

`make` runs on Windows (rcedit is a Windows program). FOLDER, which must not
exist, becomes castlabs' Electron with the helper's files, its program named
compass_widevine_helper.exe with Compass's name and icon: the Windows volume
mixer shows them while it plays. The downloads are pinned by SHA-256 and kept
in the cache.

`sign`, on Windows too, gives its programs and libraries Compass's signature,
with the release builds' environment (docs/design/updates.md). Last comes the
VMP signature, which covers the program as it is and is lost with any change
to it:

  python -m castlabs_evs.vmp sign-pkg FOLDER

`pack`, anywhere, makes the archive Compass downloads and writes its size and
hash in media/webkit/browser/widevine_helper.json, which is built into
Compass: raise "version" there first, and "min_version" too if the new helper
and an older Compass, or the other way around, don't understand each other.
Upload the archive to its "url" before that Compass is released, and never
change or remove one that was: older versions of Compass still download it.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'build'))
import win_sign  # noqa: E402

APP = ROOT / 'media/webkit/widevine_helper'
# Not its tests.
APP_FILES = ('main.js', 'package.json', 'player.html', 'player.js',
             'preload.js')
# The repository is src/compass in the Chromium checkout.
ICON = ROOT.parent / 'chrome/app/theme/chromium/win/chromium.ico'
PROGRAM = 'compass_widevine_helper.exe'
PIN = ROOT / 'media/webkit/browser/widevine_helper.json'
URL = 'https://assets.compassbrowser.org/widevine-helper/%s-win-x64.zip'
# The helper shows no text: Chromium only needs one language.
LOCALE = 'en-US.pak'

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
  for locale in (out / 'locales').iterdir():
    if locale.name != LOCALE:
      locale.unlink()
  program = out / PROGRAM
  (out / 'electron.exe').rename(program)
  app = out / 'resources/app'
  app.mkdir()
  for name in APP_FILES:
    shutil.copyfile(APP / name, app / name)
  run(rcedit_command(rcedit, program, icon), check=True)
  return program


def sign(folder, environ=os.environ, sign_tree=win_sign.sign_tree):
  """Compass's Windows signature on every program and library without one."""
  folder = Path(folder)
  signature = folder / (PROGRAM + '.sig')
  if signature.exists():
    raise SystemExit(f'{signature}: the VMP signature goes last; make the '
                     'folder again')
  try:
    dlib, metadata = (environ['COMPASS_WIN_SIGN_DLIB'],
                      environ['COMPASS_WIN_SIGN_METADATA'])
  except KeyError as missing:
    raise SystemExit(f'{missing} is unset (docs/design/updates.md)')
  sign_tree(str(folder), dlib, metadata)
  return f'{folder}: ready for the VMP signature'


def pack(folder, archive, pin=PIN):
  """The same folder always gives the same archive, so the same hash."""
  folder = Path(folder)
  for name in (PROGRAM, PROGRAM + '.sig'):
    if not (folder / name).is_file():
      raise SystemExit(f'{folder} has no {name}: is it signed?')
  files = sorted((p.relative_to(folder).as_posix(), p)
                 for p in folder.rglob('*') if p.is_file())
  with zipfile.ZipFile(archive, 'x', zipfile.ZIP_DEFLATED,
                       compresslevel=9) as out:
    for name, path in files:
      info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
      info.compress_type = zipfile.ZIP_DEFLATED
      out.writestr(info, path.read_bytes())
  values = json.loads(pin.read_text(encoding='utf-8'))
  values['url'] = URL % values['version']
  values['size'] = Path(archive).stat().st_size
  values['sha256'] = sha256(archive)
  pin.write_text(json.dumps(values, indent=2) + '\n', encoding='utf-8')
  return values


def main(argv=None):
  parser = argparse.ArgumentParser(description=__doc__.split('\n', 1)[0])
  commands = parser.add_subparsers(dest='command', required=True)
  make = commands.add_parser('make')
  make.add_argument('folder')
  make.add_argument('--icon', default=ICON, type=Path)
  make.add_argument('--cache', type=Path,
                    default=Path(tempfile.gettempdir()) /
                    'compass-widevine-helper')
  signing = commands.add_parser('sign')
  signing.add_argument('folder')
  packing = commands.add_parser('pack')
  packing.add_argument('folder')
  packing.add_argument('archive')
  args = parser.parse_args(argv)
  if args.command == 'pack':
    values = pack(args.folder, args.archive)
    print(f'{args.archive}: upload it to {values["url"]}')
    return
  if sys.platform != 'win32':
    parser.error('rcedit and signtool need Windows')
  if args.command == 'sign':
    print(sign(args.folder))
    return
  if not args.icon.is_file():
    parser.error(f'no icon at {args.icon}')
  program = package(args.folder, args.icon,
                    fetch(ECS_URL, ECS_SHA256, args.cache),
                    fetch(RCEDIT_URL, RCEDIT_SHA256, args.cache))
  print(f'{program}: ready to sign')


if __name__ == '__main__':
  main()
