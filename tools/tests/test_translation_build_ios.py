# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""The iOS translation engine is built again when its sources change."""

import importlib.util
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location(
    'build_ios', ROOT / 'tools' / 'translation' / 'build_ios.py')
build_ios = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(build_ios)


class BuildIosTest(unittest.TestCase):

  def test_current_only_for_the_same_sources(self):
    with tempfile.TemporaryDirectory() as tmp:
      root = Path(tmp)
      engine = root / 'engine'
      (engine / 'src').mkdir(parents=True)
      (engine / 'src' / 'a.c').write_text('1')
      version = root / 'VERSION'
      version.write_text('159')
      framework, stamp = root / 'Kit.xcframework', root / 'Kit.sources'
      sources = [str(engine), str(version)]

      def current():
        return build_ios.is_current(str(framework), str(stamp), sources)

      self.assertFalse(current())
      framework.mkdir()
      # Made before there was a stamp.
      self.assertFalse(current())
      stamp.write_text(build_ios.sources_hash(sources) + '\n')
      self.assertTrue(current())
      (engine / 'src' / '.DS_Store').write_text('Finder')
      self.assertTrue(current())

      (engine / 'src' / 'a.c').write_text('2')
      self.assertFalse(current())
      (engine / 'src' / 'a.c').write_text('1')
      self.assertTrue(current())
      (engine / 'src' / 'a.c').rename(engine / 'src' / 'b.c')
      self.assertFalse(current())
      (engine / 'src' / 'b.c').rename(engine / 'src' / 'a.c')
      version.write_text('160')
      self.assertFalse(current())


if __name__ == '__main__':
  unittest.main()
