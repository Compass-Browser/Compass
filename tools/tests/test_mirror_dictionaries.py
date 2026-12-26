# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Tests for tools/spellcheck/mirror_dictionaries.py."""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))), 'spellcheck'))

import mirror_dictionaries  # noqa: E402

SOURCE = '''
    {"en", "en-US"},
    {"en-US", "en-US"},
    {"it", "it-IT"},
base::FilePath GetVersionedFileName(std::string_view input_language,
  static const char kDefaultVersionString[] = "-3-0";
      {"en-US", "-10-2"},
'''


class FileNamesTest(unittest.TestCase):

  def test_versions(self):
    self.assertEqual(mirror_dictionaries.file_names(SOURCE),
                     ['en-US-10-2.bdic', 'it-IT-3-0.bdic'])

  def test_changed_source(self):
    with self.assertRaises(ValueError):
      mirror_dictionaries.file_names('something else')


if __name__ == '__main__':
  unittest.main()
