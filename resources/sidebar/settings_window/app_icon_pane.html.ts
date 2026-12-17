// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassAppIconPaneElement} from './app_icon_pane.js';

export function getHtml(this: CompassAppIconPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.loadError_ ? html`
<p class="group-note" role="alert">
  ${i18n('settingsWindowAppIconLoadError')}
</p>` : html`
<div class="group" role="radiogroup"
    aria-label="${i18n('settingsWindowAppIcon')}">
  ${this.choices_.map(choice => html`
    <button class="row" role="radio"
        aria-checked="${this.selected_ === choice.id}"
        data-id="${choice.id}" ?disabled="${this.busy_}"
        @click="${this.onChoiceClick_}">
      <img class="app-icon" alt="" src="${choice.previewUrl}">
      <span class="row-text">
        <span class="row-label">${this.label_(choice.id)}</span>
        ${this.failedId_ === choice.id ? html`
          <span class="row-detail" role="alert">
            ${i18n('settingsWindowAppIconError')}
          </span>` : nothing}
      </span>
      ${this.selected_ === choice.id ? html`
        <compass-settings-icon class="row-icon" name="check">
        </compass-settings-icon>` : nothing}
    </button>`)}
</div>`}
<!--_html_template_end_-->`;
  // clang-format on
}
