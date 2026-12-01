// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';
import type {TemplateResult} from '//resources/lit/v3_0/lit.rollup.js';

// The icons of compass://whats-new's cards (docs/design/whats-new.md), by
// the names tools/website/changelog_json.py gives items (GLYPHS there):
// a 24 × 24 <svg> each, stroked in the card's ink (app.css).
export const GLYPHS: Record<string, TemplateResult> = {
  ai: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M4 5h16v11H10l-5 4v-4H4z"></path>
    <path d="M12 7.5l.9 2.1 2.1.9-2.1.9-.9 2.1-.9-2.1-2.1-.9 2.1-.9z"></path>
  </svg>`,
  bell: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M6 16v-5a6 6 0 0 1 12 0v5l1.5 2h-15z"></path>
    <path d="M10 20.5a2 2 0 0 0 4 0"></path>
  </svg>`,
  bug: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M8 11a4 4 0 0 1 8 0v4a4 4 0 0 1-8 0z"></path>
    <path d="M4 13h4M16 13h4M5 8l3 2M19 8l-3 2M5 19l3-2M19 19l-3-2"></path>
    <path d="M10 7.5L9 5M14 7.5L15 5"></path>
  </svg>`,
  camera: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M4 8h3l2-3h6l2 3h3v11H4z"></path>
    <circle cx="12" cy="13" r="3.5"></circle>
  </svg>`,
  download: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M12 4v11M7 10l5 5 5-5M5 20h14"></path>
  </svg>`,
  folder: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M3 6h6l2 2h10v11H3z"></path>
    <path d="M3 11h18"></path>
  </svg>`,
  keyboard: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="6" width="18" height="12" rx="2"></rect>
    <path d="M7 10h.01M10.5 10h.01M14 10h.01M17.5 10h.01M8 14h8"></path>
  </svg>`,
  music: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M9 17V6l10-2v11"></path>
    <circle cx="7" cy="17" r="2"></circle>
    <circle cx="17" cy="15" r="2"></circle>
  </svg>`,
  palette: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M12 3a9 9 0 1 0 0 18c1.4 0 2-.9 2-1.8 0-1.4-1.2-1.7-.3-2.7.4-.4
        1-.5 1.6-.5H17a4 4 0 0 0 4-4c0-5-4-9-9-9z"></path>
    <path d="M7.5 11h.01M10 7.5h.01M14.5 7.5h.01"></path>
  </svg>`,
  pip: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="5" width="18" height="14" rx="2"></rect>
    <rect x="12" y="11.5" width="6.5" height="5" rx="1"></rect>
  </svg>`,
  puzzle: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M5 8h3.5a2.5 2.5 0 1 1 5 0H17v3.5a2.5 2.5 0 1 1 0 5V20H5z"></path>
  </svg>`,
  search: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <circle cx="11" cy="11" r="6"></circle>
    <path d="M15.5 15.5L20 20"></path>
  </svg>`,
  settings: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="7" width="18" height="10" rx="5"></rect>
    <circle cx="16" cy="12" r="2.5"></circle>
  </svg>`,
  share: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M12 15V4M8 8l4-4 4 4"></path>
    <path d="M7 11H5v9h14v-9h-2"></path>
  </svg>`,
  shield: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M12 3l7 3v5c0 5-3 8-7 10-4-2-7-5-7-10V6z"></path>
    <path d="M9 12l2 2 4-4"></path>
  </svg>`,
  sidebar: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="5" width="18" height="14" rx="2"></rect>
    <path d="M9 5v14M5.5 9h1.5M5.5 12h1.5"></path>
  </svg>`,
  sparkle: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M12 3l1.9 5.6L19.5 10.5l-5.6 1.9L12 18l-1.9-5.6-5.6-1.9
        5.6-1.9z"></path>
    <path d="M18.5 16.5l.6 1.4 1.4.6-1.4.6-.6 1.4-.6-1.4-1.4-.6 1.4-.6z">
    </path>
  </svg>`,
  split: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="5" width="18" height="14" rx="2"></rect>
    <path d="M12 5v14"></path>
  </svg>`,
  sync: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M4.5 11a7.5 7.5 0 0 1 13.4-3.9L20 9M20 4v5h-5"></path>
    <path d="M19.5 13a7.5 7.5 0 0 1-13.4 3.9L4 15M4 20v-5h5"></path>
  </svg>`,
  translate: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <path d="M3 6h10M8 4v2M11 6c-1 4-3.5 6.5-7 8M6 10c1.4 1.8 3 3 5 4"></path>
    <path d="M13 20l4-9 4 9M14.4 17h5.2"></path>
  </svg>`,
  video: html`<svg viewBox="0 0 24 24" aria-hidden="true">
    <rect x="3" y="6" width="13" height="12" rx="2"></rect>
    <path d="M16 10l5-3v10l-5-3"></path>
  </svg>`,
};

/** The glyph called |name|, or the sparkle for one this page doesn't know. */
export function glyph(name: string): TemplateResult {
  return GLYPHS[name] ?? GLYPHS['sparkle']!;
}
