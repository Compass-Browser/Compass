// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsGeneralPaneElement} from './general_pane.js';
import {PREF_MINIMUM_FONT_SIZE} from './general_pane.js';
import {renderLayout} from '/compass_ui/layout.js';
import {getRows} from './general_pane_rows.js';

export function getHtml(this: CompassSettingsGeneralPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.isView_('engines') ? html`
  <compass-settings-search-engines @close="${this.onEnginesClose_}">
  </compass-settings-search-engines>` : nothing}
${this.isView_('languages') ? html`
  <compass-settings-languages @close="${this.onLanguagesClose_}">
  </compass-settings-languages>` : nothing}
${this.isView_('fonts') ? html`
<button class="back" @click="${this.onFontsBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('settingsWindowPagePages')}
</button>
<h2 class="subpage-title">${i18n('generalPaneFonts')}</h2>
<section class="row-group">
  <div class="group">
    ${this.fontPrefs.map(font => html`
      <div class="row control-row" data-row="${font.pref}">
        <span class="tile" data-color="purple">
          <compass-settings-icon name="font"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${font.label}</span>
        </span>
        <select class="popup" aria-label="${font.label}"
            data-pref="${font.pref}"
            ?disabled="${this.isEnforced_(font.pref)}"
            @change="${this.onFontChange_}">
          ${this.getFontsFor_(font.pref).map(entry => html`
            <option value="${entry[0]}"
                ?selected="${entry[0] === this.getString_(font.pref)}">
              ${entry[1]}
            </option>`)}
        </select>
      </div>`)}
    <div class="row control-row" data-row="minimumFontSize">
      <span class="tile" data-color="purple">
        <compass-settings-icon name="textsize"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('generalPaneMinimumFontSize')}</span>
      </span>
      <select class="popup" aria-label="${i18n('generalPaneMinimumFontSize')}"
          data-pref="${PREF_MINIMUM_FONT_SIZE}"
          ?disabled="${this.isEnforced_(PREF_MINIMUM_FONT_SIZE)}"
          @change="${this.onNumberSelectChange_}">
        ${this.minimumFontSizes.map(size => html`
          <option value="${size.value}" ?selected="${
              size.value === this.getNumber_(PREF_MINIMUM_FONT_SIZE)}">
            ${size.label}
          </option>`)}
      </select>
    </div>
  </div>
</section>

` : nothing}
<div ?hidden="${!this.isView_('main')}">
  ${renderLayout(this.getLayout_(), getRows.bind(this)())}
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
