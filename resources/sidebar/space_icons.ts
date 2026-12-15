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

// Whether the page is in Italian: its <html lang> (every page sets it from
// loadTimeData's "language").
export function isItalianPage(): boolean {
  return document.documentElement.lang.toLowerCase().split('-')[0] === 'it';
}

// |label| in the page's language: Italian, or English for any other.
export function glyphLabel(label: SpaceGlyphLabel): string {
  return isItalianPage() ? label.it : label.en;
}
