// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsYouCardElement} from './you_card.js';

export function getHtml(this: CompassSettingsYouCardElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div class="you-card" ?hidden="${!this.getProfile_()}">
  <compass-settings-icon class="you-card-art" name="compass">
  </compass-settings-icon>
  <span class="you-avatar">${this.getInitial_()}</span>
  <input class="you-name" id="youName" type="text" maxlength="100"
      spellcheck="false" autocomplete="name"
      aria-label="${i18n('settingsWindowYourName')}"
      .value="${this.getName_()}" @change="${this.onNameChange_}"
      @keydown="${this.onNameKeydown_}">
  <p class="you-about">${this.getAbout_()}</p>
  <div class="you-spaces">
    ${this.getOwnSpaces_().map(space => html`
      <span class="you-space" title="${space.name}"
          style="${this.getSpaceStyle_(space)}"></span>`)}
  </div>
</div>
<div class="you-actions">
  <button class="icon-button" id="youShare"
      title="${this.copied_ ? i18n('settingsWindowLinkCopied') :
                              i18n('settingsWindowShareCompass')}"
      aria-label="${i18n('settingsWindowShareCompass')}"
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
