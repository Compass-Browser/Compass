// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';
import type {TemplateResult} from '//resources/lit/v3_0/lit.rollup.js';

import {glyph} from './glyphs.js';

// The pictures at the top of compass://whats-new's cards
// (docs/design/whats-new.md): a small animated scene for each glyph name
// (glyphs.ts), drawn with plain elements that app.css styles in the card's
// ink and tint (.scene-<name>). Decoration only: the cards' text says it
// all. A name without a scene shows its glyph, large.

// Repeats |count| copies of |part|, for bars, dots and rows.
function times(count: number, part: (index: number) => TemplateResult):
    TemplateResult[] {
  return Array.from({length: count}, (_, index) => part(index));
}

const SCENES: Record<string, () => TemplateResult> = {
  // An equalizer, bouncing.
  music: () => html`
    <div class="eq">
      ${times(14, i => html`<i style="--b: ${i}"></i>`)}
    </div>`,
  // A player: a picture, a play button and a progress bar that moves.
  video: () => html`
    <div class="player">
      <span class="play"></span>
      <span class="hd">HD</span>
      <span class="progress"><i></i></span>
    </div>`,
  // A page with a small window floating over it.
  pip: () => html`
    <div class="page">
      ${times(4, () => html`<i></i>`)}
      <span class="float"><i></i><i></i></span>
    </div>`,
  // Notices stacking in.
  bell: () => html`
    <div class="toasts">
      ${times(3, i => html`<span style="--t: ${i}"><b></b><i></i></span>`)}
    </div>`,
  // An arrow dropping into a tray, inside a filling ring.
  download: () => html`
    <div class="dl">
      <svg viewBox="0 0 80 80">
        <circle class="track" cx="40" cy="40" r="34"></circle>
        <circle class="fill" cx="40" cy="40" r="34"></circle>
      </svg>
      <span class="arrow"></span>
      <span class="tray"></span>
    </div>`,
  // Keycaps, pressed in turn.
  keyboard: () => html`
    <div class="keys">
      <kbd style="--k: 0">⌃</kbd><kbd style="--k: 1">⌘</kbd>
      <kbd style="--k: 2">P</kbd>
    </div>`,
  // A bubble of Latin letters turning into another script.
  translate: () => html`
    <div class="bubbles">
      <span class="from">Aa</span>
      <span class="to">文</span>
    </div>`,
  // A chat: a question, and an answer being typed.
  ai: () => html`
    <div class="chat">
      <span class="mine"><i></i><i></i></span>
      <span class="theirs">${glyph('sparkle')}<b></b><b></b><b></b></span>
    </div>`,
  // A laptop and a phone, with dots travelling between them.
  sync: () => html`
    <div class="devices">
      <span class="laptop"></span>
      <span class="wire">${times(3, i => html`<i style="--d: ${i}"></i>`)}</span>
      <span class="phone"></span>
    </div>`,
  // A search field over lines of text, one found.
  search: () => html`
    <div class="find">
      <span class="field">${glyph('search')}<i></i></span>
      <span class="lines">
        <i></i><i class="hit"></i><i></i>
      </span>
    </div>`,
  // A region being selected, its corners marked.
  camera: () => html`
    <div class="frame">
      <span class="sel"></span>
      ${times(4, i => html`<i class="c${i}"></i>`)}
    </div>`,
  // Swatches fanned out.
  palette: () => html`
    <div class="swatches">
      ${times(5, i => html`<i style="--w: ${i}"></i>`)}
    </div>`,
  // A shield, with rings going out.
  shield: () => html`
    <div class="guard">
      <span class="ring"></span><span class="ring late"></span>
      ${glyph('shield')}
    </div>`,
  // Tiles, the last one snapping into place.
  puzzle: () => html`
    <div class="tiles">${times(4, i => html`<i class="p${i}"></i>`)}</div>`,
  // Folders stacked.
  folder: () => html`
    <div class="stack">${times(3, i => html`<i style="--f: ${i}"></i>`)}</div>`,
  // A window with its sidebar, the selection moving down it.
  sidebar: () => html`
    <div class="window">
      <span class="side">
        ${times(4, () => html`<i></i>`)}
        <b class="sel"></b>
      </span>
      <span class="content"></span>
    </div>`,
  // Two panes, the divider sliding.
  split: () => html`
    <div class="panes"><i></i><b></b><i></i></div>`,
  // Settings: switches, one flipping.
  settings: () => html`
    <div class="switches">
      ${times(3, i => html`
        <span><i></i><b class="${i === 1 ? 'flip' : ''}"></b></span>`)}
    </div>`,
  // One point linked to three others.
  share: () => html`
    <div class="net">
      <svg viewBox="0 0 120 80">
        <path d="M60 40L20 18M60 40L100 18M60 40L60 72"></path>
      </svg>
      <i class="hub"></i><i class="n0"></i><i class="n1"></i>
      <i class="n2"></i>
    </div>`,
  // A bug, crossed out with a check.
  bug: () => html`
    <div class="fixed">${glyph('bug')}<span class="tick"></span></div>`,
  // Sparkles twinkling.
  sparkle: () => html`
    <div class="twinkle">
      ${times(5, i => html`<span style="--s: ${i}">${glyph('sparkle')}</span>`)}
    </div>`,
};

/** The scene for glyph |name|: its own, or the glyph alone, large. */
export function scene(name: string): TemplateResult {
  const make = SCENES[name];
  return make ? html`<div class="scene scene-${name}">${make()}</div>` :
                html`<div class="scene scene-glyph">${glyph(name)}</div>`;
}
