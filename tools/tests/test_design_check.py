# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))

import design_check  # noqa: E402

PANES = """
export const SECTIONS: SettingsSection[] = [
  {
    id: 'you',
    label: i18n('you'),
    pages: [
      {
        id: 'you',
        label: i18n('you'),
      },
      {
        id: 'sync',
        label: i18n('sync'),
        hidden: true,
      },
    ],
  },
  {
    id: 'design',
    label: i18n('design'),
    pages: [
      {
        id: 'sidebar',
        label: i18n('sidebar'),
      },
      {
        id: 'pages',
        label: i18n('pages'),
      },
      ...(isMac ? [{
        id: 'icon',
        label: i18n('icon'),
      }] : []),
    ],
  },
];
"""


def board(first_id, section, light, dark):
    nodes = {str(first_id): {'type': 'frame',
                             'name': f'Window / Settings / {section}',
                             'children': [first_id + 1, first_id + 2]}}
    next_id = first_id + 3
    for i, (theme, pages) in enumerate((('Light', light), ('Dark', dark))):
        children = []
        for page in pages:
            nodes[str(next_id)] = {'type': 'frame', 'name': f'{page} / {theme}'}
            children.append(next_id)
            next_id += 1
        nodes[str(first_id + 1 + i)] = {
            'type': 'frame', 'name': theme, 'children': children}
    return nodes


class DesignCheckTest(unittest.TestCase):

    def setUp(self):
        self.sections = design_check.parse_sections(PANES, str.capitalize)

    def test_sections_leave_out_hidden_pages(self):
        self.assertEqual(self.sections, [('You', ['You']),
                                         ('Design', ['Sidebar', 'Pages',
                                                     'Icon'])])

    def test_matching_boards_have_no_problems(self):
        both = ['Design / Sidebar', 'Design / Pages', 'Design / Icon']
        nodes = {**board(1, 'You', ['You'], ['You']),
                 **board(100, 'Design', both, both),
                 **board(200, 'Menus', ['Anything'], [])}
        self.assertEqual(design_check.check_pages(
            self.sections, design_check.design_pages({'nodes': nodes})), [])

    def test_missing_and_extra_pages_are_reported(self):
        nodes = board(100, 'Design',
                      ['Design / Sidebar', 'Design / Icon', 'Design / Old'],
                      ['Design / Sidebar', 'Design / Icon', 'Design / Pages'])
        self.assertEqual(
            design_check.check_pages(
                self.sections, design_check.design_pages({'nodes': nodes})),
            ['Settings: no board for You',
             'Settings: Design / Pages has no Light board',
             'Settings: Design / Old (Light) is in the design, not in the '
             'app'])

    def test_tokens(self):
        tokens = {'radius': {'$description': '', 'sm': {'value': 8},
                             'md': {'value': 12}},
                  'spaceColor': {'grey': {'value': None},
                                 'blue': {'value': [59, 130, 246]}}}
        blue = {'r': 0.23137255, 'g': 0.50980395, 'b': 0.9647059, 'a': 1}
        variables = design_check.design_variables({'variables': {'variables': [
            {'name': 'Tokens/size.radius.sm',
             'values': {'x': {'type': 'number', 'value': 6.0}}},
            {'name': 'Tokens/palette.space.blue',
             'values': {'x': {'type': 'color', 'value': blue}}}]}})
        self.assertEqual(
            design_check.check_tokens(tokens, variables),
            ['size.radius.sm is 6.0 in the design, 8 in the source',
             'size.radius.md is missing in the design'])


if __name__ == '__main__':
    unittest.main()
