// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {CompassGlyphPickerElement, GlyphSection} from './glyph_picker.js';
import {i18n} from './i18n.js';
import type {SpaceGlyph} from './space_glyphs.js';

export function getHtml(this: CompassGlyphPickerElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<input id="search" type="search" aria-label="${i18n('glyphPickerSearch')}"
    placeholder="${i18n('glyphPickerSearch')}" spellcheck="false" autocomplete="off"
    aria-controls="list"
    @input="${this.onSearchInput_}" @keydown="${this.onSearchKeydown_}">
<div id="list" role="radiogroup" aria-label="${i18n('glyphPickerTitle')}"
    @keydown="${this.onListKeydown_}">
  ${this.sections_.map((section: GlyphSection) => html`
    <section role="group" aria-labelledby="category-${section.category.id}">
      <h2 id="category-${section.category.id}">${section.label}</h2>
      <div class="grid">
        ${section.glyphs.map((glyph: SpaceGlyph) => html`
          <button class="glyph" role="radio" data-glyph="${glyph.name}"
              title="${this.getLabel_(glyph)}"
              aria-label="${this.getLabel_(glyph)}"
              aria-checked="${this.isSelected_(glyph)}"
              ?selected="${this.isSelected_(glyph)}"
              tabindex="${this.getTabIndex_(glyph)}"
              @click="${this.onGlyphClick_}">
            <compass-icon name="${glyph.icon}"
                ?filled="${this.isSelected_(glyph)}"></compass-icon>
          </button>`)}
      </div>
    </section>`)}
  ${this.isEmpty_() ? html`
    <div id="empty" role="status">${i18n('glyphPickerNoResults')}</div>` :
    nothing}
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
