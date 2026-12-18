// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {html, nothing} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';

import type {RowTemplates} from '/compass_ui/layout.js';
import type {CompassSettingsAdvancedPaneElement} from './advanced_pane.js';
import {HIBERNATE_AUTO, HIBERNATE_CUSTOM, HIBERNATE_NEVER, hibernateLabel, PREF_CARET_BROWSING, PREF_ENERGY_SAVER, PREF_FOCUS_HIGHLIGHT, PREF_KEEP_PINNED_ACTIVE, PREF_LIVE_CAPTION} from './advanced_pane.js';

// The pane's rows, by id; the page the pane is on says which show
// (layout.ts).
export function getRows(this: CompassSettingsAdvancedPaneElement): RowTemplates {
  // clang-format off
  return {
    'reset': () => html`
<div class="row control-row" data-row="reset">
  <span class="tile" data-color="red">
    <compass-settings-icon name="reset"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneResetSettings')}</span>
    <span class="row-detail">${this.getResetText_()}</span>
  </span>
  <button class="pill" ?hidden="${this.confirmingReset_}"
      ?disabled="${this.resetting_}" @click="${this.onResetClick_}">
    ${i18n('advancedPaneResetEllipsis')}
  </button>
</div>
<div class="row control-row confirm-row" ?hidden="${!this.confirmingReset_}">
  <span class="row-text">
    <span class="row-detail">
      ${i18n('advancedPaneResetConfirm')}
    </span>
  </span>
  <button class="pill" @click="${this.onResetCancelClick_}">
    ${i18n('cancel')}
  </button>
  <button class="pill danger" @click="${this.onResetConfirmClick_}">
    ${i18n('advancedPaneReset')}`,
    'memorySaver': () => html`
<div class="row control-row" data-row="memorySaver">
  <span class="tile" data-color="green">
    <compass-settings-icon name="leaf"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneHibernate')}</span>
    <span class="row-detail">${i18n('advancedPaneHibernateDetail')}</span>
  </span>
  <select class="popup" aria-label="${i18n('advancedPaneHibernate')}"
      ?disabled="${this.isHibernateEnforced_()}"
      @change="${this.onHibernateChange_}">
    <option value="${HIBERNATE_NEVER}"
        ?selected="${this.getHibernateChoice_() === HIBERNATE_NEVER}">
      ${i18n('advancedPaneHibernateNever')}
    </option>
    <option value="${HIBERNATE_AUTO}"
        ?selected="${this.getHibernateChoice_() === HIBERNATE_AUTO}">
      ${i18n('advancedPaneHibernateAuto')}
    </option>
    ${this.hibernatePresets.map(minutes => html`
      <option value="${minutes}"
          ?selected="${this.getHibernateChoice_() === String(minutes)}">
        ${hibernateLabel(minutes)}
      </option>`)}
    <option value="${HIBERNATE_CUSTOM}"
        ?selected="${this.getHibernateChoice_() === HIBERNATE_CUSTOM}">
      ${i18n('advancedPaneHibernateCustom')}
    </option>
  </select>
</div>
${this.getHibernateChoice_() === HIBERNATE_CUSTOM ? html`
<div class="row control-row" data-row="hibernateMinutes">
  <span class="row-text">
    <span class="row-label">
      ${i18n('advancedPaneHibernateCustomMinutes')}
    </span>
    <span class="row-detail">
      ${i18n('advancedPaneHibernateCustomDetail')}
    </span>
  </span>
  <input class="field number" type="number" min="1"
      max="${this.hibernateMaxMinutes}" step="1"
      aria-label="${i18n('advancedPaneHibernateCustomMinutes')}"
      .value="${String(this.getHibernateMinutes_())}"
      ?disabled="${this.isHibernateEnforced_()}"
      @change="${this.onHibernateMinutesChange_}">
</div>` : nothing}`,
    'keepPinnedActive': () => html`
<label class="row control-row" data-row="keepPinnedActive">
  <span class="tile" data-color="orange">
    <compass-settings-icon name="pin"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneKeepPinnedActive')}</span>
    <span class="row-detail">
      ${i18n('advancedPaneKeepPinnedActiveDetail')}
    </span>
  </span>
  <input type="checkbox" class="switch" data-pref="${PREF_KEEP_PINNED_ACTIVE}"
      .checked="${this.getBool_(PREF_KEEP_PINNED_ACTIVE)}"
      ?disabled="${!this.isMemorySaverOn_() ||
                   this.isEnforced_(PREF_KEEP_PINNED_ACTIVE)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'energySaver': () => html`
<div class="row control-row" data-row="energySaver">
  <span class="tile" data-color="yellow">
    <compass-settings-icon name="bolt"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneEnergySaver')}</span>
    <span class="row-detail">
      ${i18n('advancedPaneEnergySaverDetail')}
    </span>
  </span>
  <select class="popup" aria-label="${i18n('advancedPaneEnergySaver')}"
      ?disabled="${this.isEnforced_(PREF_ENERGY_SAVER)}"
      @change="${this.onEnergySaverChange_}">
    ${this.energySaverModes.map(mode => html`
      <option value="${mode.value}" ?selected="${
          mode.value === this.getNumber_(PREF_ENERGY_SAVER)}">
        ${mode.label}
      </option>`)}
  </select>
</div>`,
    'liveCaption': () => html`
<label class="row control-row" data-row="liveCaption">
  <span class="tile" data-color="blue">
    <compass-settings-icon name="caption"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneLiveCaption')}</span>
    <span class="row-detail">${i18n('advancedPaneLiveCaptionDetail')}</span>
  </span>
  <input type="checkbox" class="switch" data-pref="${PREF_LIVE_CAPTION}"
      .checked="${this.getBool_(PREF_LIVE_CAPTION)}"
      ?disabled="${this.isEnforced_(PREF_LIVE_CAPTION)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'focusHighlight': () => html`
<label class="row control-row" data-row="focusHighlight">
  <span class="tile" data-color="purple">
    <compass-settings-icon name="focus"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneFocusHighlight')}</span>
  </span>
  <input type="checkbox" class="switch" data-pref="${PREF_FOCUS_HIGHLIGHT}"
      .checked="${this.getBool_(PREF_FOCUS_HIGHLIGHT)}"
      ?disabled="${this.isEnforced_(PREF_FOCUS_HIGHLIGHT)}"
      @change="${this.onSwitchChange_}">
</label>`,
    'caretBrowsing': () => html`
<label class="row control-row" data-row="caretBrowsing">
  <span class="tile" data-color="slate">
    <compass-settings-icon name="cursor"></compass-settings-icon>
  </span>
  <span class="row-text">
    <span class="row-label">${i18n('advancedPaneCaretBrowsing')}</span>
    <span class="row-detail">${i18n('advancedPaneCaretBrowsingDetail')}</span>
  </span>
  <input type="checkbox" class="switch" data-pref="${PREF_CARET_BROWSING}"
      .checked="${this.getBool_(PREF_CARET_BROWSING)}"
      ?disabled="${this.isEnforced_(PREF_CARET_BROWSING)}"
      @change="${this.onSwitchChange_}">
</label>`,
  };
  // clang-format on
}
