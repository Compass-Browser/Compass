# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

"""tools/website/help_bangs.py: the help center's list of bangs."""

import importlib.util
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

_spec = importlib.util.spec_from_file_location(
    'help_bangs', ROOT / 'tools' / 'website' / 'help_bangs.py')
help_bangs = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(help_bangs)

SOURCE = """
// Sorted by trigger.
constexpr Bang kBangs[] = {
    {"a", "Amazon", "https://www.amazon.com/s?k={q}"},
    {"amazon", "Amazon", "https://www.amazon.com/s?k={q}"},
    {"w", "Wikipedia",
     "https://en.wikipedia.org/wiki/Special:Search?search={q}"},
    {"ddg", "DuckDuckGo", "https://duckduckgo.com/?q={q}"},
    {"wa", "Wolfram|Alpha", "https://www.wolframalpha.com/input?i={q}"},
};
constexpr std::string_view kPlaceholder = "{q}";
"""


class HelpBangsTest(unittest.TestCase):

  def test_reads_the_table_wrapped_lines_too(self):
    self.assertEqual(
        [b[0] for b in help_bangs.read_bangs(SOURCE)],
        ['a', 'amazon', 'w', 'ddg', 'wa'])

  def test_a_row_per_site_by_name(self):
    page = help_bangs.render(help_bangs.read_bangs(SOURCE))
    rows = [l for l in page.splitlines() if l.startswith('| ') and
            not l.startswith('| Site')]
    self.assertEqual(rows, [
        '| Amazon | `!a`, `!amazon` | amazon.com |',
        '| DuckDuckGo | `!ddg` | duckduckgo.com |',
        '| Wikipedia | `!w` | en.wikipedia.org |',
        '| Wolfram\\|Alpha | `!wa` | wolframalpha.com |',
    ])
    self.assertIn('5 bangs for 4 sites.', page)

  def test_the_page_is_current(self):
    self.assertEqual(help_bangs.main(['--check']), 0,
                     'run python3 tools/website/help_bangs.py')


if __name__ == '__main__':
  unittest.main()
