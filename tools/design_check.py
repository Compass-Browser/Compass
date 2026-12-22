#!/usr/bin/env python3
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
"""Checks the desktop design file against the source.

  design_check.py FILE.figcraft

Compares what both sides name:
  - the corner radii and space colors in Compass UI's tokens.json with the
    design's variables;
  - the sections and pages in the settings window (panes.ts, with their
    English names) with the design's "Window / Settings / ..." boards, each
    in light and dark.

It doesn't look inside the pages: a setting added to a page, or a color that
tokens.json doesn't have, isn't noticed. Exits with 1 if anything differs.
"""

import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOKENS = 'third_party/compass_ui/tokens/tokens.json'
PANES = 'resources/sidebar/settings_window/panes.ts'
STRINGS_CC = 'browser/ui/webui/localized_strings'
GRD = 'strings'
BOARD = 'Window / Settings / '
# Boards that show something other than a section's pages.
OTHER_BOARDS = {'Menus', 'Translucent'}


def read_design(path):
    with zipfile.ZipFile(path) as z:
        return json.loads(z.read('document.json'))


def design_variables(document):
    """The value of each variable that has one, by name without its group."""
    result = {}
    for variable in document['variables']['variables']:
        value = next(iter(variable['values'].values()))
        if value['type'] == 'number':
            result[variable['name'].split('/')[-1]] = value['value']
        elif value['type'] == 'color' and 'r' in value['value']:
            result[variable['name'].split('/')[-1]] = [
                round(value['value'][c] * 255) for c in 'rgb']
    return result


def check_tokens(tokens, variables):
    problems = []

    def compare(name, expected):
        actual = variables.get(name)
        if actual is None:
            problems.append(f'{name} is missing in the design')
        elif actual != expected:
            problems.append(
                f'{name} is {actual} in the design, {expected} in the source')

    for prefix, group in (('size.radius.', 'radius'),
                          ('palette.space.', 'spaceColor')):
        for key, token in tokens[group].items():
            if not key.startswith('$') and token['value'] is not None:
                compare(prefix + key, token['value'])
    return problems


def parse_sections(source, string):
    """[(section, [page, ...])] in panes.ts, without hidden pages.

    `string` gives the English text of an i18n() name.
    """
    start = source.index('export const SECTIONS')
    body = source[start:source.index('\n];', start)]
    sections = []
    for block in re.split(r'\n  \{\n', body)[1:]:
        label = re.search(r"\n    label: i18n\('(\w+)'\)", '\n' + block)
        pages = []
        # By their ids: a page may be in a condition (App icon, on the Mac).
        for page in re.split(r"\n        id: '", block)[1:]:
            name = re.search(r"\n        label: i18n\('(\w+)'\)", page)
            if not re.search(r'\n        hidden: true', page):
                pages.append(string(name.group(1)))
        sections.append((string(label.group(1)), pages))
    return sections


def english_strings(root):
    """A function from an i18n() name to its English text."""
    ids = {}
    folder = os.path.join(root, STRINGS_CC)
    for name in sorted(os.listdir(folder)):
        if name.endswith('.cc'):
            with open(os.path.join(folder, name), encoding='utf-8') as f:
                ids.update(re.findall(r'\{"(\w+)",\s*(IDS_\w+)\}', f.read()))
    messages = {}
    folder = os.path.join(root, GRD)
    for name in sorted(os.listdir(folder)):
        if name.endswith(('.grd', '.grdp')):
            for message in ET.parse(os.path.join(folder, name)).iter('message'):
                messages[message.get('name')] = (
                    ''.join(message.itertext()).strip())
    return lambda name: messages[ids[name]]


def design_pages(document):
    """{section: {'Light': [page, ...], 'Dark': [...]}} from the boards."""
    nodes = document['nodes']
    result = {}
    for node in nodes.values():
        name = node.get('name') or ''
        if (not name.startswith(BOARD) or node.get('type') != 'frame' or
                name[len(BOARD):] in OTHER_BOARDS):
            continue
        section = name[len(BOARD):]
        themes = result.setdefault(section, {'Light': [], 'Dark': []})
        for theme_id in node.get('children') or []:
            for page_id in nodes[str(theme_id)].get('children') or []:
                parts = (nodes[str(page_id)].get('name') or '').split(' / ')
                if parts[0] == section and parts[-1] in themes:
                    # "You / Light" is the section's only page.
                    themes[parts[-1]].append(
                        parts[1] if len(parts) > 2 else section)
    return result


def check_pages(sections, boards):
    problems = []
    for section, pages in sections:
        if section not in boards:
            problems.append(f'Settings: no board for {section}')
            continue
        for theme, drawn in boards[section].items():
            # A section with one page may show it in several states
            # (Profiles, one board for each profile).
            if len(pages) < 2:
                if not drawn:
                    problems.append(f'Settings: {section} has no {theme} board')
                continue
            for page in pages:
                if page not in drawn:
                    problems.append(
                        f'Settings: {section} / {page} has no {theme} board')
            for page in drawn:
                if page not in pages:
                    problems.append(f'Settings: {section} / {page} ({theme}) '
                                    'is in the design, not in the app')
    names = {section for section, _ in sections}
    for section in sorted(set(boards) - names):
        problems.append(
            f'Settings: {section} is in the design, not in the app')
    return problems


def main(argv=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument('design', help='the .figcraft file')
    args = parser.parse_args(argv)
    document = read_design(args.design)
    with open(os.path.join(ROOT, TOKENS), encoding='utf-8') as f:
        tokens = json.load(f)
    with open(os.path.join(ROOT, PANES), encoding='utf-8') as f:
        sections = parse_sections(f.read(), english_strings(ROOT))
    problems = (check_tokens(tokens, design_variables(document)) +
                check_pages(sections, design_pages(document)))
    for problem in problems:
        print(problem)
    pages = sum(len(pages) or 1 for _, pages in sections)
    print(f'{len(problems)} differences; {len(sections)} sections and '
          f'{pages} pages checked')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
