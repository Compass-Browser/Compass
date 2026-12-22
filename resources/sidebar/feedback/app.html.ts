// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassFeedbackAppElement} from './app.js';

export function getHtml(this: CompassFeedbackAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.finished_ ? html`
<main class="card">
  <h1>${this.status_ === 'sent' ? i18n('feedbackSentTitle') :
                                  i18n('feedbackFailedTitle')}</h1>
  <p>${this.status_ === 'sent' ? i18n('feedbackSentText') :
                                 i18n('feedbackFailedText')}</p>
  <footer>
    <span></span>
    <button class="primary" id="close" @click="${this.onCloseClick_}">
      ${i18n('feedbackClose')}
    </button>
  </footer>
</main>` : html`
<main class="card">
  ${this.crashesMode_ ? html`
    <h1>${i18n('feedbackCrashTitle')}</h1>
    <p>${i18n('feedbackCrashText')}</p>
    <div class="crashes" role="group"
        aria-label="${i18n('feedbackCrashTitle')}">
      ${this.state_?.crashes.map(crash => html`
        <label class="check">
          <input type="checkbox" data-id="${crash.id}"
              .checked="${this.isChosen_(crash)}"
              @change="${this.onCrashChange_}">
          <span>${this.processLabel_(crash.process)}
            <span class="muted">· ${this.crashTime_(crash)}</span></span>
        </label>`)}
    </div>
    <textarea id="note" rows="3" maxlength="2000"
        placeholder="${i18n('feedbackCrashNote')}"
        aria-label="${i18n('feedbackCrashNote')}"
        .value="${this.note_}" @input="${this.onNoteInput_}"></textarea>
    <p class="note">${i18n('feedbackCrashMemoryNote')}</p>` : html`
    <h1>${i18n('feedbackTitle')}</h1>
    <div class="kinds" role="radiogroup"
        aria-label="${i18n('feedbackKind')}">
      <button class="kind" role="radio" data-kind="bug"
          aria-checked="${this.kind_ === 'bug'}"
          @click="${this.onKindClick_}">${i18n('feedbackBug')}</button>
      <button class="kind" role="radio" data-kind="idea"
          aria-checked="${this.kind_ === 'idea'}"
          @click="${this.onKindClick_}">${i18n('feedbackIdea')}</button>
    </div>
    <textarea id="text" rows="6" maxlength="5000"
        placeholder="${this.kind_ === 'bug' ? i18n('feedbackBugPlaceholder') :
                                              i18n('feedbackIdeaPlaceholder')}"
        aria-label="${i18n('feedbackTitle')}"
        .value="${this.text_}" @input="${this.onTextInput_}"></textarea>
    <input id="contact" type="text" maxlength="200" autocomplete="email"
        placeholder="${i18n('feedbackContact')}"
        aria-label="${i18n('feedbackContact')}"
        .value="${this.contact_}" @input="${this.onContactInput_}">
    ${this.state_?.screenshot ? html`
      <label class="check">
        <input id="screenshot" type="checkbox" .checked="${this.screenshot_}"
            @change="${this.onScreenshotChange_}">
        <span>${i18n('feedbackScreenshot')}</span>
      </label>
      ${this.screenshot_ ? html`
        <img class="shot" src="${this.state_.screenshot}"
            alt="${i18n('feedbackScreenshot')}">` : nothing}` : nothing}
    ${this.images_.length ? html`
      <div class="images">
        ${this.images_.map((image, index) => html`
          <div class="image">
            <img src="${image}" alt="">
            <button class="remove" data-index="${index}"
                title="${i18n('feedbackRemoveImage')}"
                aria-label="${i18n('feedbackRemoveImage')}"
                @click="${this.onRemoveImageClick_}">×</button>
          </div>`)}
      </div>` : nothing}
    ${this.canAddImages_ ? html`
      <button class="add-images" id="addImages"
          @click="${this.onAddImagesClick_}">
        ${i18n('feedbackAddImages')}
      </button>` : nothing}
    <input id="imageFiles" type="file" accept="image/*" multiple hidden
        @change="${this.onImageFilesChange_}">
    ${this.imageFailed_ ? html`
      <p class="note" id="imageFailed" role="alert">
        ${i18n('feedbackImageFailed')}
      </p>` : nothing}
    <label class="check">
      <input id="system" type="checkbox" .checked="${this.system_}"
          @change="${this.onSystemChange_}">
      <span>${i18n('feedbackSystem')}</span>
    </label>
    <p class="note">${i18n('feedbackPrivacyNote')}</p>`}
  <details class="whats-sent" @toggle="${this.onPreviewToggle_}">
    <summary>${i18n('welcomeAnalyticsWhatsSent')}</summary>
    <pre id="preview">${this.preview_}</pre>
  </details>
  <footer>
    <button class="link" id="cancel" @click="${this.onCloseClick_}">
      ${this.crashesMode_ ? i18n('feedbackDontSend') : i18n('feedbackCancel')}
    </button>
    <button class="primary" id="send" ?disabled="${!this.canSend_}"
        @click="${this.onSendClick_}">
      ${this.status_ === 'sending' ? i18n('feedbackSending') :
                                     i18n('feedbackSend')}
    </button>
  </footer>
</main>`}
<!--_html_template_end_-->`;
  // clang-format on
}
