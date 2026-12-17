// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import {renderLayout} from '/compass_ui/layout.js';
import type {CompassSettingsPrivacyPaneElement} from './privacy_pane.js';
import {getRows, getViews} from './privacy_pane_rows.js';

export function getHtml(this: CompassSettingsPrivacyPaneElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.isView_('main') ? html`
${renderLayout(this.getLayout_(), getRows.bind(this)())}` : nothing}

${!this.isView_('main') ? html`
<button class="back" @click="${this.onBackClick_}">
  <compass-settings-icon name="back"></compass-settings-icon>
  ${this.getBackLabel_()}
</button>` : nothing}

${this.isView_('safety') ? getViews.bind(this)().safety() : nothing}

${this.isView_('adblock') ? getViews.bind(this)().adblock() : nothing}

${this.isView_('clear') ? getViews.bind(this)().clear() : nothing}

${this.isView_('permissions') ? getViews.bind(this)().permissions() : nothing}

${this.isView_('sites') ? getViews.bind(this)().sites() : nothing}

${this.isView_('site') ? html`
<section class="row-group">
  <h2 class="group-title">${this.siteName_}</h2>
  <div class="group">
    ${this.sitePermissions_.map(permission => html`
      <div class="row control-row" data-row="${permission.type}">
        <span class="row-text">
          <span class="row-label">
            ${this.getPermissionLabel_(permission.type)}
          </span>
        </span>
        <select class="popup"
            aria-label="${this.getPermissionLabel_(permission.type)}"
            data-type="${permission.type}" ?disabled="${permission.managed}"
            @change="${this.onSitePermissionChange_}">
          ${this.getSiteChoices_(permission).map(value => html`
            <option value="${value}" ?selected="${value === permission.value}">
              ${this.getSiteValueLabel_(permission, value)}
            </option>`)}
        </select>
      </div>`)}
  </div>
  <div class="actions">
    <button class="pill" @click="${this.onResetSiteClick_}">
      ${i18n('privacyPaneResetPermissions')}
    </button>
    <button class="pill" ?disabled="${this.siteDataCleared_}"
        @click="${this.onClearSiteDataClick_}">
      ${this.getSiteDataButtonText_()}
    </button>
  </div>
</section>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
