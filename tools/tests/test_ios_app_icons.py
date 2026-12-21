# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.

"""Keep the iOS picker, Xcode build settings and Mac icon list in sync."""

import json
from pathlib import Path
import re
import struct
import unittest

ROOT = Path(__file__).resolve().parents[2]
IOS = ROOT / 'ios'
CATALOG = IOS / 'App/Assets.xcassets/AppIcons'
DOCK = ROOT / 'assets/mac/dock-icons'
CLASSIC = DOCK / 'classic'
IDS = sorted(p.name for p in CLASSIC.iterdir() if p.is_dir())
NAMES = ['Compass-' + icon for icon in IDS]


class AppIconsTest(unittest.TestCase):

    def test_dock_icons(self):
        self.assertTrue(IDS)
        build = (DOCK / 'BUILD.gn').read_text(encoding='utf-8')
        icon_ids = re.search(r'\bicon_ids\s*=\s*\[([^\]]*)\]', build)
        self.assertIsNotNone(icon_ids)
        self.assertCountEqual(re.findall(r'"([\w-]+)"', icon_ids.group(1)), IDS)
        for key in IDS:
            with self.subTest(icon=key):
                self.assertTrue((CLASSIC / key / f'{key}.svg').is_file())

    def test_build_settings(self):
        spec = (IOS / 'project.yml').read_text(encoding='utf-8')
        self.assertCountEqual(re.findall(r'- (Compass-[\w-]+)\s*$', spec, re.M),
                              NAMES)
        project = (IOS / 'Compass.xcodeproj/project.pbxproj').read_text(encoding='utf-8')
        settings = re.findall(
            r'ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES = \((.*?)\);',
            project, re.S)
        self.assertEqual(len(settings), 2)  # Debug and Release
        for setting in settings:
            self.assertCountEqual(re.findall(r'"([^"]+)"', setting), NAMES)

    def test_picker(self):
        picker = (IOS / 'App/Views/AppIconPicker.swift').read_text(encoding='utf-8')
        choices = re.findall(r'id: "([\w-]+)", title: "([^"]+)"', picker)
        self.assertCountEqual([key for key, _ in choices], ['default', *IDS])
        strings = json.loads((IOS / 'App/Localizable.xcstrings').read_text(
            encoding='utf-8'))['strings']
        for key, title in choices:
            with self.subTest(icon=key):
                self.assertTrue(strings[title]['localizations']['it']
                                ['stringUnit']['value'])
                self.check_image(f'preview-{key}.imageset', 240)

    def test_system_icons(self):
        self.assertCountEqual([p.stem for p in CATALOG.glob('*.appiconset')],
                              NAMES)
        for name in NAMES:
            with self.subTest(icon=name):
                image = self.check_image(name + '.appiconset', 1024)
                self.assertEqual(image['platform'], 'ios')
                self.assertEqual(image['size'], '1024x1024')

    def check_image(self, folder, size):
        directory = CATALOG / folder
        contents = json.loads((directory / 'Contents.json').read_text(encoding='utf-8'))
        image, = contents['images']
        self.assertEqual(image['idiom'], 'universal')
        with (directory / image['filename']).open('rb') as png:
            self.assertEqual(png.read(8), b'\x89PNG\r\n\x1a\n')
            png.seek(16)  # IHDR: width, height, bit depth, color type (RGB).
            self.assertEqual(struct.unpack('>IIBB', png.read(10)),
                             (size, size, 8, 2))
        return image
