// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import type {PaletteColor} from '../colors.js';
import {emojiPickerLabels} from '../emoji_picker_labels.js';
import {i18n} from '../i18n.js';
import type {SpaceGlyph} from '../space_glyphs.js';

import type {CompassNodeLookAppElement} from './app.js';

export function getHtml(this: CompassNodeLookAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.node_ ? html`${this.view_ !== 'main' ? html`
<header>
  <button id="back" class="back" title="${i18n('back')}"
      aria-label="${i18n('back')}" @click="${this.onBackClick_}">
    <compass-icon name="back"></compass-icon>
  </button>
  <h1>${this.view_ === 'emoji' ? i18n('spaceEditorEmoji') :
                                  i18n('glyphPickerTitle')}</h1>
</header>
<main>
  <div class="card">
    ${this.view_ === 'emoji' ? html`
      <compass-emoji-picker .selected="${this.getEmoji_()}"
          .labels="${emojiPickerLabels()}" @emoji-pick="${this.onEmojiPick_}">
      </compass-emoji-picker>` : html`
      <compass-glyph-picker .selected="${this.getSymbol_()}"
          @glyph-pick="${this.onGlyphPick_}">
      </compass-glyph-picker>`}
  </div>
</main>` : html`
<header>
  <h1 id="title">${this.getTitle_()}</h1>
  <button id="close" title="${i18n('close')}" aria-label="${i18n('close')}"
      @click="${this.onCloseClick_}">
    <compass-icon name="close"></compass-icon>
  </button>
</header>
<main>
  <div class="caption">${i18n('nodeLookColor')}</div>
  <div class="card">
    <div id="colors" role="group" aria-label="${i18n('nodeLookColor')}">
      <button id="noColor" class="swatch" title="${i18n('nodeLookNoColor')}"
          aria-label="${i18n('nodeLookNoColor')}"
          aria-pressed="${this.isColor_(null)}"
          ?selected="${this.isColor_(null)}" @click="${this.onNoColorClick_}">
      </button>
      ${this.colors_.map((entry: PaletteColor, index: number) => html`
        <button class="swatch" data-index="${index}" title="${entry.name}"
            aria-label="${entry.name}"
            aria-pressed="${this.isColor_(entry.color)}"
            ?selected="${this.isColor_(entry.color)}"
            style="${this.getColorStyle_(entry.color)}"
            @click="${this.onColorClick_}">
        </button>`)}
      <label id="customColor" class="swatch"
          title="${i18n('themeEditorAnyColor')}"
          ?selected="${this.isCustomColor_()}"
          style="${this.getCustomStyle_()}">
        <compass-icon name="add"></compass-icon>
        <input type="color" aria-label="${i18n('themeEditorAnyColor')}"
            .value="${this.getCustomHex_()}"
            @input="${this.onCustomColorInput_}">
      </label>
    </div>
  </div>

  <div class="caption">${i18n('spaceEditorIcon')}</div>
  <div class="card">
    <div id="icons" role="radiogroup" aria-label="${i18n('spaceEditorIcon')}"
        style="${this.getIconStyle_()}">
      <button class="icon-choice" role="radio" data-symbol=""
          title="${this.getNoIconLabel_()}"
          aria-label="${this.getNoIconLabel_()}"
          aria-checked="${this.isIcon_('')}" ?selected="${this.isIcon_('')}"
          @click="${this.onSymbolClick_}">
        ${this.node_.divider ? html`<span class="no-icon"></span>` : html`
          <compass-icon name="space-folder"
              ?filled="${this.isIcon_('')}"></compass-icon>`}
      </button>
      ${this.quickGlyphs_.map((glyph: SpaceGlyph) => html`
        <button class="icon-choice" role="radio" data-symbol="${glyph.name}"
            title="${this.getGlyphLabel_(glyph)}"
            aria-label="${this.getGlyphLabel_(glyph)}"
            aria-checked="${this.isIcon_(glyph.name)}"
            ?selected="${this.isIcon_(glyph.name)}"
            @click="${this.onSymbolClick_}">
          <compass-icon name="${glyph.icon}"
              ?filled="${this.isIcon_(glyph.name)}"></compass-icon>
        </button>`)}
      <button id="glyphButton" class="icon-choice"
          title="${this.getOtherGlyph_() ?
              this.getGlyphLabel_(this.getOtherGlyph_()!) :
              i18n('glyphPickerMore')}"
          aria-label="${i18n('glyphPickerMore')}" aria-haspopup="dialog"
          ?selected="${!!this.getOtherGlyph_()}"
          @click="${this.onGlyphClick_}">
        <compass-icon name="${this.getOtherGlyph_()?.icon ?? 'add'}"
            ?filled="${!!this.getOtherGlyph_()}"></compass-icon>
      </button>
      <button id="emojiButton" class="icon-choice"
          title="${i18n('spaceEditorEmoji')}"
          aria-label="${i18n('spaceEditorEmoji')}" aria-haspopup="dialog"
          ?selected="${!!this.getEmoji_()}" @click="${this.onEmojiClick_}">
        ${this.getEmoji_() || html`
          <compass-icon name="emoji"></compass-icon>`}
      </button>
    </div>
  </div>
</main>`}` : ''}
<!--_html_template_end_-->`;
  // clang-format on
}
