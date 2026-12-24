# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Checks for security updates and for mistakes in Compass's own code
(docs/security-checks.md)."""

import os
import stat
from pathlib import Path


class PrivateDirError(Exception):
  """A directory that findings must not go into."""


def private_dir(path) -> Path:
  """Creates |path| for findings that must not become public, readable by
  this user alone. Refuses one inside a git repository, where a commit could
  publish it, and one other users can already read."""
  path = Path(path).expanduser().resolve()
  for parent in (path, *path.parents):
    if (parent / '.git').exists():
      raise PrivateDirError('%s is inside the git repository %s: findings '
                            'stay out of repositories' % (path, parent))
  if path.exists() and not path.is_dir():
    raise PrivateDirError('%s is not a directory' % path)
  existed = path.is_dir()
  for missing in reversed([p for p in (path, *path.parents)
                           if not p.exists()]):
    missing.mkdir(mode=0o700)
  if os.name == 'posix' and stat.S_IMODE(path.stat().st_mode) & 0o077:
    if existed and any(path.iterdir()):
      raise PrivateDirError('%s is open to other users (chmod 700 it if it '
                            'is only for findings)' % path)
    path.chmod(0o700)
  return path


def write_private(path: Path, text: str) -> None:
  """Replaces |path| in one step, readable by this user alone."""
  temporary = path.with_name(path.name + '.tmp')
  if temporary.exists():
    temporary.unlink()
  descriptor = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
  with os.fdopen(descriptor, 'w', encoding='utf-8') as file:
    file.write(text)
  os.replace(temporary, path)
