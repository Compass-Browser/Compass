# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

import json
import os
import sys
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))

import solar_icons  # noqa: E402

LINEAR = ('<g fill="none" stroke="currentColor" stroke-linecap="round" '
          'stroke-width="1.5"><circle cx="12" cy="12" r="3"/>'
          '<path d="M20 12H4m6 6l-6-6l6-6"/></g>')
BOLD = ('<path fill="currentColor" fill-rule="evenodd" '
        'd="M2 2h20v20H2z" clip-rule="evenodd"/>')


class PathTest(unittest.TestCase):

    def test_relative_and_shorthand_commands_become_absolute(self):
        self.assertEqual(
            solar_icons.parse_path_data(
                'M1 2l3 4h1v1c1 1 2 2 3 3s1 1 2 2q1 1 2 2t3 3'),
            [('M', 1, 2), ('L', 4, 6), ('L', 5, 6), ('L', 5, 7),
             ('C', 6, 8, 7, 9, 8, 10), ('C', 9, 11, 9, 11, 10, 12),
             ('Q', 11, 13, 12, 14), ('Q', 13, 15, 15, 17)])

    def test_arc_flags_may_run_together(self):
        self.assertEqual(
            solar_icons.parse_path_data('M0 0a1 1 0 011 1'),
            [('M', 0, 0), ('A', 1, 1, 0, 0, 1, 1, 1)])

    def test_moves_after_a_close_start_from_the_subpath(self):
        self.assertEqual(
            solar_icons.parse_path_data('M2 2l2 0zm1 1 1 1'),
            [('M', 2, 2), ('L', 4, 2), ('Z',), ('M', 3, 3), ('L', 4, 4)])


class FormatTest(unittest.TestCase):

    def test_scale_shrinks_about_the_center_and_keeps_the_line(self):
        body = ('<circle cx="12" cy="5" r="2" fill="none" '
                'stroke="currentColor" stroke-width="1.5"/>')
        text = solar_icons.chromium_icon('more_vert', 'x-linear', body, 'm',
                                         scale=0.75)
        rep = text.split('CANVAS_DIMENSIONS, 24,')[1].split('CANVAS')[0]
        self.assertIn('STROKE, 1.5f,', rep)
        self.assertIn('MOVE_TO, 10.5f, 6.75f,', rep)
        self.assertIn('ARC_TO, 1.5f, 1.5f,', rep)

    def test_slash_flips_and_size(self):
        text = solar_icons.chromium_icon('usb_off', 'x-linear', LINEAR, 'm',
                                         slash=True)
        rep = text.split('CANVAS_DIMENSIONS, 24,')[1].split('CANVAS')[0]
        self.assertTrue(rep.rstrip().endswith(
            'NEW_PATH,\nSTROKE, 1.5f,\nMOVE_TO, 2, 2,\nLINE_TO, 22, 22,'))

        text = solar_icons.chromium_icon('launch', 'x-linear', LINEAR, 'm',
                                         flips=True)
        self.assertEqual(text.count('FLIPS_IN_RTL,'), 3)
        self.assertIn('CANVAS_DIMENSIONS, 24,\nFLIPS_IN_RTL,', text)

        # The smallest, last representation is the icon's default size.
        def sizes(body, size):
            text = solar_icons.chromium_icon('x', 'x', body, 'm', size=size)
            return [int(line.split()[1].rstrip(','))
                    for line in text.splitlines()
                    if line.startswith('CANVAS_DIMENSIONS')]
        self.assertEqual(sizes(LINEAR, 20), [24, 20])
        self.assertEqual(sizes(LINEAR, 18), [24, 20, 18])
        self.assertEqual(sizes(LINEAR, 8), [24, 20, 16, 8])
        self.assertEqual(sizes(BOLD, 20), [24, 20])

    def test_linear_icons_are_stroked_at_every_size(self):
        text = solar_icons.chromium_icon('arrow_back', 'x-linear', LINEAR,
                                         'map.json')
        for size, width in ((24, '1.5f'), (20, '1.5f'), (16, '1.35f')):
            self.assertIn(f'CANVAS_DIMENSIONS, {size},', text)
            self.assertIn(f'STROKE, {width},', text)
        # The circle, then the arrow, as two paths per size.
        self.assertEqual(text.count('NEW_PATH,'), 3)
        self.assertIn('ARC_TO, 3, 3, 0, 1, 0, 15, 12,', text)
        self.assertIn('MOVE_TO, 20, 12,', text)
        self.assertIn('MOVE_TO, 13.333f, 8,', text)

    def test_bold_icons_are_filled_once(self):
        text = solar_icons.chromium_icon('x', 'x-bold', BOLD, 'map.json')
        self.assertEqual(text.count('CANVAS_DIMENSIONS'), 1)
        self.assertNotIn('STROKE', text)
        # Even-odd is Chromium's default.
        self.assertNotIn('FILL_RULE_NONZERO', text)

    def test_android_keeps_the_drawable_options(self):
        text = solar_icons.android_drawable(
            'ic_back', {'solar': 'x-linear', 'size': 20, 'tint': '?attr/t',
                        'autoMirrored': True}, LINEAR, 'map.json')
        root = ET.fromstring(text.split('\n', 1)[1])
        android = '{http://schemas.android.com/apk/res/android}'
        self.assertEqual(root.get(android + 'width'), '20dp')
        self.assertEqual(root.get(android + 'tint'), '?attr/t')
        self.assertEqual(root.get(android + 'autoMirrored'), 'true')
        paths = root.findall('path')
        self.assertEqual(len(paths), 2)
        self.assertEqual(paths[0].get(android + 'strokeLineCap'), 'round')
        self.assertEqual(paths[0].get(android + 'strokeWidth'), '1.5')

    def test_ios_svg_is_black_for_template_rendering(self):
        svg = solar_icons.ios_svg(LINEAR)
        self.assertNotIn('currentColor', svg)
        self.assertIn('viewBox="0 0 24 24"', svg)

    def test_unsupported_svg_is_refused(self):
        with self.assertRaises(solar_icons.IconError):
            solar_icons.shapes_for('<mask id="a"><path d="M0 0h1"/></mask>')
        with self.assertRaises(solar_icons.IconError):
            solar_icons.shapes_for('<path transform="scale(2)" d="M0 0h1"/>')


class RepositoryTest(unittest.TestCase):

    def test_generated_icons_are_up_to_date(self):
        # The maps, third_party/solar/icons.json and what they generate
        # agree: run `tools/solar_icons.py generate` after editing a map.
        self.assertEqual(solar_icons.generate(write=False), [])

    def test_maps_use_linear_and_bold_only(self):
        for name, data in solar_icons.load_maps().items():
            for icon, value in data['icons'].items():
                solar = solar_icons.entry(value)['solar']
                self.assertTrue(
                    solar.endswith('-linear') or solar.endswith('-bold'),
                    f'{name}: {icon} is {solar}')

    def test_the_subset_has_only_what_the_maps_use(self):
        with open(solar_icons.SUBSET, encoding='utf-8') as f:
            subset = json.load(f)
        self.assertEqual(set(subset['icons']),
                         solar_icons.used_names(solar_icons.load_maps()))
        self.assertEqual(subset['version'], solar_icons.VERSION)


class SpaceGlyphTest(unittest.TestCase):

    def setUp(self):
        self.catalog = solar_icons.load_glyphs()

    def test_names_and_labels_are_unique_and_translated(self):
        glyphs = self.catalog['glyphs']
        names = [g['name'] for g in glyphs]
        self.assertEqual(len(names), len(set(names)))
        for g in glyphs:
            self.assertRegex(g['name'], r'^[a-z][a-z0-9_]*$')
            self.assertEqual(
                set(g['label']), set(solar_icons.GLYPH_LANGUAGES), g['name'])
            self.assertTrue(all(g['label'].values()), g['name'])
        for c in self.catalog['categories']:
            self.assertEqual(
                set(c['label']), set(solar_icons.GLYPH_LANGUAGES), c['id'])
        for language in solar_icons.GLYPH_LANGUAGES:
            labels = [g['label'][language] for g in glyphs]
            self.assertEqual(len(labels), len(set(labels)), language)

    def test_the_old_symbols_keep_their_names_first(self):
        # Spaces saved "symbol:<name>" before the catalog: never renamed.
        self.assertEqual(
            [g['name'] for g in self.catalog['glyphs'][:28]],
            ['home', 'work', 'person', 'code', 'database', 'build',
             'graduation', 'book', 'lightbulb', 'palette', 'image', 'music',
             'mic', 'video', 'game', 'travel', 'globe', 'compass', 'car',
             'shopping', 'wallet', 'finance', 'science', 'gavel', 'shield',
             'lock', 'celebration', 'bolt'])

    def test_every_glyph_has_a_category_and_both_styles(self):
        categories = {c['id'] for c in self.catalog['categories']}
        with open(solar_icons.SUBSET, encoding='utf-8') as f:
            subset = json.load(f)['icons']
        for g in self.catalog['glyphs']:
            self.assertIn(g['category'], categories, g['name'])
            for style in ('linear', 'bold'):
                self.assertIn(f'{g["solar"]}-{style}', subset, g['name'])

    def test_tables_name_every_glyph(self):
        files = solar_icons.outputs(solar_icons.load_maps(),
                                    solar_icons.load_bodies())
        tables = {k: v for k, v in files.items()
                  if k.endswith(('space_glyphs.ts', 'SpaceSymbols.kt',
                                 'SpaceGlyphs.swift',
                                 'space_glyphs_table.h'))}
        self.assertEqual(len(tables), 4)
        for path, text in tables.items():
            for g in self.catalog['glyphs']:
                self.assertIn(f'"{g["name"]}"' if not path.endswith('.ts')
                              else f"'{g['name']}'", text, path)


if __name__ == '__main__':
    unittest.main()
