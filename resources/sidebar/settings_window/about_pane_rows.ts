// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {RowTemplates} from '/compass_ui/layout.js';
import type {CompassSettingsAboutPaneElement} from './about_pane.js';
import {PREF_UPDATE_CHANNEL, PREF_UPDATE_SIDEBAR_NOTICE} from './about_pane.js';

// The pane's rows, by id; the page the pane is on says which show
// (layout.ts).
export function getRows(this: CompassSettingsAboutPaneElement): RowTemplates {
  // clang-format off
  return {
    'updates': () => html`
<div class="row control-row" data-row="updates">
  <span class="tile" data-color="${this.getUpdateColor_()}">
    <compass-settings-icon name="update"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${this.getUpdateLabel_()}</span>
    <span class="row-detail" id="updateStatus">
      ${this.getUpdateText_()}
    </span>
  </span>
  <button class="pill" ?hidden="${!this.canCheck_()}"
      @click="${this.onCheckClick_}">
    ${i18n('aboutPaneCheckForUpdates')}
  </button>
  <button class="pill accent" ?hidden="${!this.isUpdateReady_()}"
      @click="${this.onInstallClick_}">
    ${i18n('aboutPaneRelaunchToUpdate')}
  </button>
</div>`,
    'channel': () => html`
<div class="row control-row" data-row="channel">
  <span class="tile" data-color="indigo">
    <compass-settings-icon name="pulse"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('aboutPaneUpdateChannel')}</span>
    <span class="row-detail">
      ${i18n('aboutPaneUpdateChannelDetail')}
    </span>
  </span>
  <select class="popup" aria-label="${i18n('aboutPaneUpdateChannel')}"
      ?disabled="${this.isEnforced_(PREF_UPDATE_CHANNEL)}"
      @change="${this.onChannelChange_}">
    ${this.updateChannels.map(channel => html`
      <option value="${channel.value}" ?selected="${
          channel.value === this.getString_(PREF_UPDATE_CHANNEL)}">
        ${channel.label}
      </option>`)}
  </select>
</div>`,
    'sidebarNotice': () => html`
<label class="row control-row" data-row="sidebarNotice">
  <span class="tile" data-color="blue">
    <compass-settings-icon name="sidebar"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('aboutPaneSidebarNotice')}</span>
    <span class="row-detail">${i18n('aboutPaneSidebarNoticeDetail')}</span>
  </span>
  <input type="checkbox" class="switch"
      .checked="${this.getBool_(PREF_UPDATE_SIDEBAR_NOTICE)}"
      ?disabled="${this.isEnforced_(PREF_UPDATE_SIDEBAR_NOTICE)}"
      @change="${this.onSidebarNoticeChange_}">
</label>`,
    'licenses': () => html`
<button class="row" data-row="licenses" @click="${this.onLicensesClick_}">
  <span class="tile" data-color="gray">
    <compass-settings-icon name="doc"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('aboutPaneLicenses')}</span>
  </span>
  <compass-settings-icon class="row-trail" name="external"
      title="${i18n('settingsWindowOpensInTab')}">
  </compass-settings-icon>
</button>`,
  };
  // clang-format on
}
