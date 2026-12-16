// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nF} from '../i18n.js';

import type {CompassSettingsLanguagesElement} from './languages.js';

export function getHtml(this: CompassSettingsLanguagesElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<button class="back" @click="${this.onBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${i18n('generalPaneLanguages')}
</button>

<section class="row-group">
  <h2 class="group-title">${i18n('generalPanePreferredLanguages')}</h2>
  <div class="group">
    ${this.preferred_.map((language, index) => html`
      <div class="row control-row" data-language="${language.code}">
        <span class="row-text">
          <span class="row-label">${this.getName_(language.code)}</span>
          <span class="row-detail">${this.getNativeName_(language.code)}</span>
        </span>
        <label class="inline-switch"
            ?hidden="${!this.supportsTranslate_(language.code)}">
          ${i18n('languagesTranslate')}
          <input type="checkbox" class="switch" data-code="${language.code}"
              aria-label="${i18nF('languagesOfferToTranslate',
                                    this.getName_(language.code))}"
              .checked="${language.translateOffered}"
              @change="${this.onTranslateChange_}">
        </label>
        <button class="pill small" data-code="${language.code}"
            aria-label="${i18nF('languagesMoveUp', this.getName_(language.code))}"
            ?disabled="${this.isFirst_(index)}" @click="${this.onMoveUpClick_}">
          ↑
        </button>
        <button class="pill small" data-code="${language.code}"
            aria-label="${i18nF('languagesMoveDown', this.getName_(language.code))}"
            ?disabled="${this.isLast_(index)}"
            @click="${this.onMoveDownClick_}">
          ↓
        </button>
        <button class="pill small" data-code="${language.code}"
            aria-label="${i18nF('languagesRemove', this.getName_(language.code))}"
            ?disabled="${!this.canRemove_()}" @click="${this.onRemoveClick_}">
          ${i18n('remove')}
        </button>
      </div>`)}
  </div>
</section>

<section class="row-group" id="translation">
  <h2 class="group-title">${i18n('languagesTranslationTitle')}</h2>
  <div class="group">
    <div class="row control-row">
      <span class="row-text">
        <span class="row-label">${i18n('languagesDownloadTranslations')}</span>
        <span class="row-detail">
          ${i18n('languagesDownloadTranslationsDetail')}
        </span>
      </span>
      <input type="checkbox" class="switch" id="downloadTranslations"
          aria-label="${i18n('languagesDownloadTranslations')}"
          .checked="${this.downloadsAllowed_}"
          @change="${this.onDownloadsChange_}">
    </div>
    ${this.packs_.map(pack => html`
      <div class="row control-row" data-pack-row="${pack.code}">
        <span class="row-text">
          <span class="row-label">${pack.name}</span>
          <span class="row-detail">${this.formatSize_(pack.sizeBytes)}</span>
        </span>
        <button class="pill small" data-pack="${pack.code}"
            aria-label="${i18nF('languagesRemove', pack.name)}"
            @click="${this.onRemovePackClick_}">
          ${i18n('remove')}
        </button>
      </div>`)}
    <div class="row" ?hidden="${this.packs_.length > 0}">
      <span class="row-detail">${i18n('languagesNoTranslationPacks')}</span>
    </div>
    <div class="row control-row" ?hidden="${this.packs_.length < 2}">
      <span class="row-text"></span>
      <button class="pill small" id="removeAllPacks"
          @click="${this.onRemoveAllPacksClick_}">
        ${i18n('languagesRemoveAllTranslationPacks')}
      </button>
    </div>
  </div>
</section>

<section class="row-group">
  <div class="group-header">
    <h2 class="group-title">${i18n('languagesAddLanguage')}</h2>
    <input class="field filter" type="search" placeholder="${i18n('settingsWindowFilter')}"
        aria-label="${i18n('languagesFilter')}" spellcheck="false"
        .value="${this.filter_}" @input="${this.onFilterInput_}">
  </div>
  <div class="group scrolling-group">
    ${this.getAddable_().map(language => html`
      <div class="row control-row">
        <span class="row-text">
          <span class="row-label">${language.name}</span>
          <span class="row-detail">${language.nativeName}</span>
        </span>
        <button class="pill small" data-code="${language.code}"
            aria-label="${i18nF('languagesAdd', language.name)}" @click="${this.onAddClick_}">
          ${i18n('add')}
        </button>
      </div>`)}
  </div>
</section>
<!--_html_template_end_-->`;
  // clang-format on
}
