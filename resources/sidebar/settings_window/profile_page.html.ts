// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nF} from '../i18n.js';

import type {CompassSettingsProfilePageElement} from './profile_page.js';

export function getHtml(this: CompassSettingsProfilePageElement) {
  // clang-format off
  return html`<!--_html_template_start_-->
${this.profile_ ? html`
<section class="row-group">
  <h2 class="group-title">${i18n('settingsWindowProfileGroup')}</h2>
  <div class="group">
    <div class="row control-row"
        data-row="${this.profile_.current ? 'profileName' : nothing}">
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowName')}</span>
      </span>
      <input class="field profile-name" type="text"
          aria-label="${i18nF('profileSectionNameOf', this.profile_.name)}"
          data-profile-id="${this.profile_.id}"
          maxlength="${this.maxNameLength}" spellcheck="false"
          .value="${this.profile_.name}" @change="${this.onNameChange_}"
          @keydown="${this.onNameKeydown_}">
    </div>
    ${this.profile_.current ? html`
      <button class="row" data-row="profileSync" data-page="you/sync"
          @click="${this.onOpenClick_}">
        <span class="row-text">
          <span class="row-label">${i18n('settingsWindowSync')}</span>
          <span class="row-detail">${this.getSyncDetail_()}</span>
        </span>
        <compass-settings-icon class="row-trail" name="chevron">
        </compass-settings-icon>
      </button>` : nothing}
  </div>
</section>
${this.profile_.current ? html`
  <section class="row-group">
    <h2 class="group-title">${i18n('settingsWindowDataGroup')}</h2>
    <div class="group">
      <button class="row" data-row="profilePasswords" data-page="passwords"
          @click="${this.onOpenClick_}">
        <span class="tile" data-color="green">
          <compass-settings-icon name="passwords"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${i18n('settingsWindowPanePasswords')}</span>
          <span class="row-detail">
            ${i18n('settingsWindowProfilePasswordsDetail')}
          </span>
        </span>
        <compass-settings-icon class="row-trail" name="chevron">
        </compass-settings-icon>
      </button>
      <button class="row" data-row="profilePrivacy" data-page="privacy"
          @click="${this.onOpenClick_}">
        <span class="tile" data-color="blue">
          <compass-settings-icon name="privacy"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${i18n('settingsWindowPanePrivacy')}</span>
          <span class="row-detail">
            ${i18n('settingsWindowProfilePrivacyDetail')}
          </span>
        </span>
        <compass-settings-icon class="row-trail" name="chevron">
        </compass-settings-icon>
      </button>
      <button class="row" data-row="profileClearData"
          data-page="privacy/browsingData" @click="${this.onOpenClick_}">
        <span class="tile" data-color="red">
          <compass-settings-icon name="trash"></compass-settings-icon>
        </span>
        <span class="row-text">
          <span class="row-label">${i18n('privacyPaneClearBrowsingData')}</span>
          <span class="row-detail">
            ${i18n('settingsWindowProfileClearDetail')}
          </span>
        </span>
        <compass-settings-icon class="row-trail" name="chevron">
        </compass-settings-icon>
      </button>
    </div>
  </section>` : nothing}
<section class="row-group">
  <div class="group">
    <div class="row control-row" data-row="deleteProfile"
        ?hidden="${this.isConfirmingDelete_(this.profile_)}">
      <span class="row-text">
        <span class="row-label">${i18n('settingsWindowDeleteProfile')}</span>
        <span class="row-detail">
          ${i18n('settingsWindowDeleteProfileDetail')}
        </span>
      </span>
      <button class="pill danger" data-key="${this.getKey_(this.profile_)}"
          aria-label="${i18nF('profileSectionDeleteProfile', this.profile_.name)}"
          ?disabled="${!this.canDelete_()}"
          @click="${this.onDeleteClick_}">
        ${i18n('profileSectionDeleteEllipsis')}
      </button>
    </div>
    <div class="row control-row confirm-row"
        ?hidden="${!this.isConfirmingDelete_(this.profile_)}">
      <span class="row-text">
        <span class="row-detail">${this.getDeleteText_(this.profile_)}</span>
      </span>
      <button class="pill" @click="${this.onDeleteCancelClick_}">
        ${i18n('cancel')}
      </button>
      <button class="pill danger" data-sync-uuid="${this.profile_.syncUuid}"
          ?hidden="${!this.profile_.syncUuid}"
          @click="${this.onRemoveEverywhereClick_}">
        ${i18n('profileSectionRemoveEverywhere')}
      </button>
      <button class="pill danger" data-profile-id="${this.profile_.id}"
          @click="${this.onDeleteConfirmClick_}">
        ${i18n('delete')}
      </button>
    </div>
  </div>
</section>` : nothing}
<!--_html_template_end_-->`;
  // clang-format on
}
