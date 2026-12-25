# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""The first space's name, in every language, is one sync knows.

A device joining sync drops its untouched first space, which it knows by the
name (docs/design/branding.md, "Stored in the user's language").
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# IDS_COMPASS_DEFAULT_SPACE_NAME, by grit's fingerprint of its English.
MESSAGE_ID = '655062862107011622'


def translations():
  names = {'Home'}
  for xtb in (ROOT / 'strings' / 'translations').glob('*.xtb'):
    found = re.search(rf'<translation id="{MESSAGE_ID}">(.*?)</translation>',
                      xtb.read_text(encoding='utf-8'), re.S)
    # No translation: it shows the English.
    if found:
      names.add(found.group(1))
  return names


def names_in(path, start, end):
  block = (ROOT / path).read_text(encoding='utf-8').split(start, 1)[1]
  block = re.sub(r'//.*', '', block.split(end, 1)[0])
  return {
      re.sub(r'\\u([0-9A-Fa-f]{4})', lambda m: chr(int(m[1], 16)), name)
      for name in re.findall(r'"([^"]*)"', block)
  }


class DefaultSpaceNameTest(unittest.TestCase):

  def setUp(self):
    self.desktop = names_in('browser/sidebar/space_list.cc', 'kNames[] = {',
                            '};')
    self.ios = names_in('ios/CompassKit/Sources/CompassModel/Space.swift',
                        'defaultNames: Set<String> = [', ']')

  def test_the_message_is_the_one_translated(self):
    italian = ROOT / 'strings/translations/compass_strings_it.xtb'
    self.assertIn(f'<translation id="{MESSAGE_ID}">Home</translation>',
                  italian.read_text(encoding='utf-8'))

  def test_every_translation_is_known(self):
    self.assertLessEqual(translations(), self.desktop)

  def test_ios_knows_the_same(self):
    self.assertEqual(self.ios, self.desktop)


if __name__ == '__main__':
  unittest.main()
