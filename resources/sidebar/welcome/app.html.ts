// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassWelcomeAppElement} from './app.js';

export function getHtml(this: CompassWelcomeAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div class="aurora" aria-hidden="true">
  <span class="blob one"></span>
  <span class="blob two"></span>
</div>
<main class="card" aria-live="polite">
  <div class="progress" aria-hidden="true">
    <span style="width: ${this.progressFraction_ * 100}%"></span>
  </div>
  ${this.progress_ ?
      html`<div class="eyebrow">${this.progress_}</div>` : nothing}
  ${this.step_ === 'welcome' ? html`
    <h1>${i18n('welcomeTitle')}</h1>
    <p>${i18n('welcomeLead')}</p>
    <input id="user-name" type="text" maxlength="100" autocomplete="name"
        placeholder="${i18n('welcomeYourName')}"
        aria-label="${i18n('welcomeYourName')}"
        aria-describedby="name-note"
        .value="${this.userName_}"
        @input="${this.onUserNameInput_}"
        @keydown="${this.onUserNameKeydown_}">
    <p class="note" id="name-note">${i18n('welcomeNameNote')}</p>` :
    nothing}
  ${this.step_ === 'import' ? html`
    <h1>${i18n('welcomeImportTitle')}</h1>
    <p>${i18n('welcomeImportText')}</p>
    <button class="pill" id="import" @click="${this.onImportClick_}">
      ${i18n('welcomeImportButton')}
    </button>` : nothing}
  ${this.step_ === 'defaultBrowser' ? html`
    <h1>${i18n('welcomeDefaultTitle')}</h1>
    <p>${i18n('welcomeDefaultText')}</p>
    ${this.isDefault_ ? html`
      <p class="done" id="is-default">${i18n('welcomeDefaultDone')}</p>` :
    html`
      <button class="pill" id="make-default"
          ?disabled="${this.settingDefault_}"
          @click="${this.onMakeDefaultClick_}">
        ${i18n('welcomeDefaultButton')}
      </button>`}` : nothing}
  ${this.step_ === 'space' ? html`
    <h1>${i18n('welcomeSpaceTitle')}</h1>
    <p>${i18n('welcomeSpaceText')}</p>
    <input id="space-name" type="text" maxlength="100"
        aria-label="${i18n('welcomeSpaceName')}"
        .value="${this.spaceName_}"
        @input="${this.onSpaceNameInput_}"
        @keydown="${this.onSpaceNameKeydown_}">
    <div class="swatches" role="radiogroup"
        aria-label="${i18n('welcomeSpaceColor')}">
      ${this.colors_.map((c, index) => html`
        <button class="swatch ${c.color ? '' : 'grey'}" role="radio"
            title="${c.name}" aria-label="${c.name}" data-index="${index}"
            aria-checked="${this.isSelectedColor_(c.color)}"
            style="${this.swatchStyle_(c.color)}"
            @click="${this.onColorClick_}">
        </button>`)}
    </div>
    <div class="icons" role="radiogroup"
        aria-label="${i18n('welcomeSpaceIcon')}">
      <button class="icon-choice" role="radio" data-symbol=""
          title="${i18n('spaceEditorNoIcon')}"
          aria-label="${i18n('spaceEditorNoIcon')}"
          aria-checked="${this.isIcon_('')}"
          @click="${this.onSymbolClick_}">
        <span class="none" aria-hidden="true"></span>
      </button>
      ${this.symbols_.map(symbol => html`
        <button class="icon-choice" role="radio" data-symbol="${symbol.name}"
            title="${this.getGlyphLabel_(symbol)}"
            aria-label="${this.getGlyphLabel_(symbol)}"
            aria-checked="${this.isIcon_(symbol.name)}"
            @click="${this.onSymbolClick_}">
          <compass-icon name="${symbol.icon}"
              ?filled="${this.isIcon_(symbol.name)}"></compass-icon>
        </button>`)}
      <button id="glyphButton" class="icon-choice"
          title="${this.getOtherGlyph_() ?
              this.getGlyphLabel_(this.getOtherGlyph_()!) :
              i18n('glyphPickerMore')}"
          aria-label="${i18n('glyphPickerMore')}"
          aria-expanded="${this.glyphOpen_}"
          ?selected="${!!this.getOtherGlyph_()}"
          @click="${this.onGlyphButtonClick_}">
        <compass-icon name="${this.getOtherGlyph_()?.icon ?? 'add'}"
            ?filled="${!!this.getOtherGlyph_()}"></compass-icon>
      </button>
    </div>
    ${this.glyphOpen_ ? html`
      <compass-glyph-picker .selected="${this.spaceIcon_?.symbol ?? ''}"
          @glyph-pick="${this.onGlyphPick_}"
          @keydown="${this.onGlyphKeydown_}">
      </compass-glyph-picker>` : nothing}` : nothing}
  ${this.step_ === 'sync' ? html`
    <h1>${i18n('welcomeSyncTitle')}</h1>
    <p>${i18n('welcomeSyncText')}</p>
    <button class="pill" id="sync" @click="${this.onSyncClick_}">
      ${i18n('welcomeSyncButton')}
    </button>` : nothing}
  ${this.step_ === 'adBlock' ? html`
    <h1>${i18n('welcomeAdBlockTitle')}</h1>
    <p>${i18n('welcomeAdBlockText')}</p>
    <label class="toggle">
      <input id="ad-block" type="checkbox" .checked="${this.adBlock_}"
          @change="${this.onAdBlockChange_}">
      <span>${i18n('welcomeAdBlockToggle')}</span>
    </label>` : nothing}
  ${this.step_ === 'analytics' ? html`
    <h1>${i18n('welcomeAnalyticsTitle')}</h1>
    <p>${i18n('welcomeAnalyticsText')}</p>
    <label class="toggle">
      <input id="analytics" type="checkbox" .checked="${this.analytics_}"
          @change="${this.onAnalyticsChange_}">
      <span>${i18n('welcomeAnalyticsToggle')}</span>
    </label>
    <details class="whats-sent" @toggle="${this.onAnalyticsDetailsToggle_}">
      <summary>${i18n('welcomeAnalyticsWhatsSent')}</summary>
      <p class="note">${i18n('welcomeAnalyticsWhatsSentNote')}</p>
      <pre id="analytics-preview">${this.analyticsPreview_}</pre>
    </details>
    <p class="note">${i18n('welcomeAnalyticsNote')}</p>` : nothing}
  ${this.step_ === 'ai' ? html`
    <h1>${i18n('welcomeAiTitle')}</h1>
    <p>${i18n('welcomeAiText')}</p>
    <button class="pill" id="ai" @click="${this.onAiClick_}">
      ${i18n('welcomeAiButton')}
    </button>` : nothing}
  ${this.step_ === 'done' ? html`
    <h1>${i18n('welcomeDoneTitle')}</h1>
    <p>${i18n('welcomeDoneText')}</p>` : nothing}
  <footer>
    ${this.canGoBack_ ? html`
      <button class="link" id="back" @click="${this.onBackClick_}">
        ${i18n('welcomeBack')}
      </button>` : html`<span></span>`}
    ${this.step_ === 'done' || this.analyticsLast_ ? html`
      <button class="primary" id="finish" @click="${this.onFinishClick_}">
        ${this.analyticsLast_ ? i18n('welcomeAnalyticsDone') :
                                i18n('welcomeDoneButton')}
      </button>` : html`
      <button class="primary" id="next" ?disabled="${!this.state_}"
          @click="${this.onNextClick_}">
        ${this.nextLabel_}
      </button>`}
  </footer>
</main>
${this.step_ !== 'done' && !this.analyticsLast_ ? html`
  <button class="skip-setup" id="skip-setup"
      @click="${this.onSkipSetupClick_}">
    ${i18n('welcomeSkipSetup')}
  </button>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
