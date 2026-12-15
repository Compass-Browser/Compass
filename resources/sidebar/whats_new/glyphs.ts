// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';
import type {TemplateResult} from '//resources/lit/v3_0/lit.rollup.js';

import '../compass_icon.js';
import type {IconName} from '../compass_icon.js';

// The icons of compass://whats-new's cards (docs/design/whats-new.md), by
// the names tools/website/changelog_json.py gives items (GLYPHS there):
// the Solar icon (ui/solar_icons/webui.json) each one draws, in the card's
// ink (app.css).
export const GLYPHS: Record<string, IconName> = {
  ai: 'ai',
  bell: 'bell',
  bug: 'bug',
  camera: 'camera',
  download: 'download',
  folder: 'folder',
  keyboard: 'keyboard',
  music: 'music',
  palette: 'palette',
  pip: 'pip',
  puzzle: 'extension',
  search: 'search',
  settings: 'general',
  share: 'share',
  shield: 'privacy',
  sidebar: 'sidebar',
  sparkle: 'sparkle',
  split: 'split',
  sync: 'sync',
  translate: 'translate',
  video: 'video',
};

/** The glyph called |name|, or the sparkle for one this page doesn't know. */
export function glyph(name: string): TemplateResult {
  const icon = Object.hasOwn(GLYPHS, name) ? GLYPHS[name]! : 'sparkle';
  return html`<compass-icon name="${icon}"></compass-icon>`;
}
