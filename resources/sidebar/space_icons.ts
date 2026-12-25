// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The glyphs a space can have as its icon (docs/design/spaces.md, "Space
// icons"): space_glyphs.ts, generated from ui/space_glyphs/space_glyphs.json,
// by the name compass::SpaceIcon saves ("symbol:<name>"). A name this
// build doesn't know (from a later version, on another device) shows no
// icon.
//
// The pages draw each with a Solar icon (compass_icon.ts): "space-<name>",
// Linear, and its Bold twin for the active space and the chosen glyph (the
// filled attribute of <compass-icon>). Native menus draw them from
// browser/ui/views/sidebar/space_glyphs_table.h.

import {loadTimeData} from '//resources/js/load_time_data.js';

import {SPACE_GLYPHS} from './space_glyphs.js';
import type {SpaceGlyph, SpaceGlyphLabel} from './space_glyphs.js';

// The glyphs offered in a row beside the picker's button: the first ones,
// the symbols spaces had before the catalog.
export const QUICK_SPACE_GLYPHS: SpaceGlyph[] = SPACE_GLYPHS.slice(0, 28);

let glyphsByName: Map<string, SpaceGlyph>|null = null;

export function findSpaceGlyph(name: string): SpaceGlyph|null {
  glyphsByName ??= new Map(SPACE_GLYPHS.map(glyph => [glyph.name, glyph]));
  return glyphsByName.get(name) ?? null;
}

// The UI's language among the labels' (common_strings.cc's "uiLocale":
// <html lang> has no region): English for one Compass isn't in.
export function glyphLanguage(): keyof SpaceGlyphLabel {
  const lang = loadTimeData.valueExists('uiLocale') ?
      loadTimeData.getString('uiLocale').toLowerCase() :
      'en';
  switch (lang.split('-')[0]) {
    case 'it':
      return 'it';
    case 'es':
      return 'es';
    case 'fr':
      return 'fr';
    case 'pt':
      return 'pt-BR';
    case 'zh':
      if (lang === 'zh-tw' || lang === 'zh-hk') {
        return 'zh-TW';
      }
      return lang === 'zh-cn' ? 'zh-CN' : 'en';
    default:
      return 'en';
  }
}

// |label| in the UI's language.
export function glyphLabel(label: SpaceGlyphLabel): string {
  return label[glyphLanguage()];
}
