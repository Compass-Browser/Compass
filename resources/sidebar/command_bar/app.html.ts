// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import type {Result} from '../command_bar.mojom-webui.js';

import {i18n} from '../i18n.js';

import type {CompassCommandBarAppElement} from './app.js';

export function getHtml(this: CompassCommandBarAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="field">
  <compass-icon class="search" name="search"></compass-icon>
  ${this.site_ ? html`
    <span id="siteChip">${this.site_.name}</span>` : nothing}
  <div id="edit">
    <input id="input" type="text" spellcheck="false" autocomplete="off"
        aria-label="${i18n('commandBarTitle')}" aria-controls="results"
        placeholder="${this.getPlaceholder_()}"
        @input="${this.onInput_}" @keydown="${this.onKeydown_}"
        @selectionchange="${this.onSelectionchange_}">
    ${this.ghost_ ? html`
      <div id="ghost" aria-hidden="true"><span class="typed">${
          this.ghostTyped_}</span><span class="completion">${
          this.ghost_}</span></div>` : nothing}
  </div>
  ${this.getSiteHint_() ? html`
    <span id="siteHint">${this.getSiteHint_()}
      <span class="key" aria-hidden="true">${i18n('commandBarTabKey')}</span>
    </span>` : nothing}
</div>
${this.isAsking_() ? html`
  <div id="answer" role="region" aria-live="polite" aria-label="${i18n('commandBarAnswer')}">
    <div class="answer-text" ?pending="${!this.answer_ && !this.answerDone_}">
      ${this.getAnswerText_()}
    </div>
    ${this.answerError_ ? html`
      <div class="answer-error">${this.answerError_}</div>` : nothing}
    <div class="answer-actions">
      <span class="hint">${i18n('commandBarEscToClose')}</span>
      <button id="continueInChat" class="continue"
          ?disabled="${!this.answerDone_ && !this.answer_}"
          @click="${this.onContinueClick_}">${i18n('commandBarContinueInChat')}
        <span class="key" aria-hidden="true">↵</span></button>
    </div>
  </div>` : html`${this.results_.length ? html`
  <div id="results" role="listbox"
      @pointermove="${this.onResultPointermove_}"
      @click="${this.onResultClick_}">
    ${this.results_.map((result: Result, index: number) => html`
      <div class="result" role="option" data-index="${index}"
          ?selected="${this.isSelected_(index)}"
          aria-selected="${this.isSelected_(index)}">
        ${this.hasFavicon_(result) ? html`
          <img class="icon" src="${this.getFaviconUrl_(result)}" alt="">` :
          html`${this.getSpaceSymbol_(result) ? html`
          <compass-icon class="icon space-symbol"
              name="${this.getSpaceSymbol_(result)!.icon}"></compass-icon>` :
          html`${this.getCommandIcon_(result) ? html`
          <compass-icon class="icon command-symbol"
              name="${this.getCommandIcon_(result)!}"></compass-icon>` :
          html`${this.isSearch_(result) ? html`
          <compass-icon class="icon search search-result" name="search">
          </compass-icon>` : html`${result.spaceEmoji ? html`
          <span class="icon space-emoji" aria-hidden="true">
            ${result.spaceEmoji}</span>` : html`
          <compass-icon class="icon glyph" name="${this.getGlyph_(result)}">
          </compass-icon>`}`}`}`}`}
        <span class="title">${result.title}</span>
        ${result.subtitle ? html`
          <span class="subtitle">${result.subtitle}</span>` : nothing}
        ${this.hasAboutPage_(result) ? html`
          <button class="about" ?on="${this.aboutPage_}"
              aria-pressed="${this.aboutPage_}"
              title="${this.getAboutTitle_(result)}">
            ${i18n('commandBarAboutPage')}
          </button>` :
          nothing}
        ${result.action ? html`
          <span class="action">${result.action}</span>` : nothing}
      </div>`)}
  </div>` : nothing}`}
<!--_html_template_end_-->`;
  // clang-format on
}
