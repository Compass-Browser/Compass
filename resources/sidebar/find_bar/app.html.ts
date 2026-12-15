// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassFindBarAppElement} from './app.js';

export function getHtml(this: CompassFindBarAppElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<div id="bar" role="search">
  <compass-icon class="search" name="search"></compass-icon>
  <input id="input" type="text" spellcheck="false" autocomplete="off"
      aria-label="${i18n('findBarFindInPage')}"
      placeholder="${i18n('findBarFindInPage')}"
      aria-describedby="count"
      @input="${this.onInput_}" @keydown="${this.onKeydown_}"
      @compositionend="${this.onCompositionend_}">
  <span id="count" role="status" ?no-match="${this.isNoMatch_()}"
      aria-live="polite">${this.getCountText_()}</span>
  <span class="divider" aria-hidden="true"></span>
  <button id="previous" class="icon" title="${i18n('findBarPreviousTooltip')}"
      aria-label="${i18n('findBarPrevious')}" ?disabled="${!this.hasMatches_()}"
      @click="${this.onPreviousClick_}">
    <compass-icon name="previous-match"></compass-icon>
  </button>
  <button id="next" class="icon" title="${i18n('findBarNextTooltip')}"
      aria-label="${i18n('findBarNext')}" ?disabled="${!this.hasMatches_()}"
      @click="${this.onNextClick_}">
    <compass-icon name="next-match"></compass-icon>
  </button>
  <button id="close" class="icon" title="${i18n('findBarCloseTooltip')}"
      aria-label="${i18n('close')}"
      @click="${this.onCloseClick_}">
    <compass-icon name="close"></compass-icon>
  </button>
</div>
<!--_html_template_end_-->`;
  // clang-format on
}
