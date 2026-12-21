// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsYouCardElement} from './you_card.js';

export function getHtml(this: CompassSettingsYouCardElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div class="you-card" ?hidden="${!this.getProfile_()}"
    style="${this.getCardStyle_()}">
  <button class="you-arc" title="${i18n('settingsWindowYouShuffle')}"
      aria-label="${i18n('settingsWindowYouShuffle')}"
      @click="${this.onShuffleClick_}">
  </button>
  <input class="you-name" id="youName" type="text" maxlength="100"
      spellcheck="false" autocomplete="name"
      aria-label="${i18n('settingsWindowYourName')}"
      .value="${this.getName_()}" @change="${this.onNameChange_}"
      @keydown="${this.onNameKeydown_}">
  <p class="you-about">${this.getAbout_()}</p>
  <div class="you-stamps">
    ${this.getStamps_().map(stamp => html`
      <span class="you-stamp" ?data-next="${stamp.next}"
          style="${this.getStampStyle_(stamp)}"
          title="${this.getStampTitle_(stamp)}">
        <span class="you-stamp-count">${stamp.years}</span>
        <span class="you-stamp-label">${this.getStampLabel_(stamp)}</span>
      </span>`)}
  </div>
  <div class="you-card-foot">
    <span class="you-since" ?hidden="${!this.getSince_()}"
        title="${this.getSinceTitle_()}">
      <span class="you-since-brand">Compass</span>
      <span class="you-since-date">${this.getSince_()}</span>
    </span>
    <span class="you-card-mark"></span>
  </div>
</div>
<div class="you-actions">
  <button class="icon-button" id="youShare"
      title="${this.copied_ ? i18n('settingsWindowCardCopied') :
                              i18n('settingsWindowShareCard')}"
      aria-label="${i18n('settingsWindowShareCard')}"
      @click="${this.onShareClick_}">
    <compass-settings-icon name="share"></compass-settings-icon>
  </button>
  <button class="icon-button" title="${i18n('spacesPaneExportSpaces')}"
      aria-label="${i18n('spacesPaneExportSpaces')}"
      @click="${this.onExportClick_}">
    <compass-settings-icon name="download"></compass-settings-icon>
  </button>
  <button class="icon-button" title="${i18n('settingsWindowImport')}"
      aria-label="${i18n('settingsWindowImport')}"
      @click="${this.onImportClick_}">
    <compass-settings-icon name="doc"></compass-settings-icon>
  </button>
</div><!--_html_template_end_-->`;
  // clang-format on
}
