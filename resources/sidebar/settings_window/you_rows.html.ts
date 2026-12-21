// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {CompassSettingsYouRowsElement} from './you_rows.js';

export function getHtml(this: CompassSettingsYouRowsElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
<section class="row-group">
  <h2 class="group-title">${i18n('settingsWindowSync')}</h2>
  <div class="group">
    <button class="row" data-row="youSync" @click="${this.onSyncClick_}">
      <span class="tile" data-color="blue">
        <compass-settings-icon name="sync"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowSync')}</span>
        <span class="row-detail">${i18n('settingsWindowYouSyncDetail')}</span>
      </span>
      <span class="row-value">${this.getSyncDetail_()}</span>
      <compass-settings-icon class="row-trail" name="chevron">
      </compass-settings-icon>
    </button>
    ${this.isSyncOff_() ? html`
      <div class="row control-row" data-row="youJoin">
        <span class="tile" data-color="indigo">
          <compass-settings-icon name="link"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${i18n('syncPageHaveAnotherDevice')}</span>
          <span class="row-detail">${i18n('settingsWindowYouJoinDetail')}</span>
        </span>
        <button class="pill" @click="${this.onJoinClick_}">
          ${i18n('settingsWindowYouJoin')}
        </button>
      </div>` : nothing}
  </div>
</section>
<section class="row-group">
  <h2 class="group-title">${i18n('settingsWindowYourData')}</h2>
  <div class="group">
    <div class="row control-row" data-row="youImport">
      <span class="tile" data-color="green">
        <compass-settings-icon name="import"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowImport')}</span>
        <span class="row-detail">${this.getImportDetail_()}</span>
      </span>
      <button class="pill" @click="${this.onImportClick_}">
        ${i18n('settingsWindowYouImport')}
      </button>
    </div>
    <div class="row control-row" data-row="youExport">
      <span class="tile" data-color="teal">
        <compass-settings-icon name="download"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('spacesPaneExportSpaces')}</span>
        <span class="row-detail">${i18n('spacesPaneExportSpacesDetail')}</span>
      </span>
      <button class="pill" @click="${this.onExportClick_}">
        ${i18n('spacesPaneExportEllipsis')}
      </button>
    </div>
  </div>
</section>
<section class="row-group">
  <div class="group">
    <div class="row control-row" data-row="youShare">
      <span class="tile" data-color="pink">
        <compass-settings-icon name="star"></compass-settings-icon>
      </span>
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowShareCompass')}</span>
      </span>
      <button class="pill" id="copyLink" @click="${this.onCopyLinkClick_}">
        ${this.copied_ ? i18n('settingsWindowLinkCopied') :
                         i18n('settingsWindowCopyLink')}
      </button>
    </div>
  </div>
</section><!--_html_template_end_-->`;
  // clang-format on
}
