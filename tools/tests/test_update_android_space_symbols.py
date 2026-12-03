# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import os
import re
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import update_android_space_symbols as update  # noqa: E402


class UpdateAndroidSpaceSymbolsTest(unittest.TestCase):

  def setUp(self):
    with open(update.SOURCE, encoding='utf-8') as f:
      self.symbols = update.ENTRY.findall(f.read())

  def test_reads_every_desktop_symbol(self):
    with open(update.SOURCE, encoding='utf-8') as f:
      names = re.findall(r"name: '([a-z0-9-]+)'", f.read())
    self.assertEqual([name for name, _, _ in self.symbols], names)

  def test_resource_names(self):
    self.assertEqual(update.resource('travel'), 'compass_space_travel')
    self.assertEqual(update.resource('a-b'), 'compass_space_a_b')
    self.assertEqual(update.snake('Home'), 'home')
    self.assertEqual(update.snake('NewSpace'), 'new_space')

  def test_shipped_files_are_current(self):
    # Run the script after changing space_icons.ts (its docstring).
    with open(update.KOTLIN, encoding='utf-8') as f:
      kotlin = f.read()
    for name, label, path in self.symbols:
      row = 'Symbol("%s", R.drawable.%s, R.string.compass_space_icon_%s)' % (
          name, update.resource(name), update.snake(label))
      self.assertIn(row, kotlin)
      with open(os.path.join(update.DRAWABLES, update.resource(name) + '.xml'),
                encoding='utf-8') as f:
        self.assertEqual(f.read(), update.DRAWABLE % path)


if __name__ == '__main__':
  unittest.main()
