// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {PropertyValues} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nPlural} from '../i18n.js';

import {getHtml} from './advanced_pane.html.js';
import type {LayoutGroup} from '/compass_ui/layout.js';
import {applyPics} from '/compass_ui/layout.js';
import {SettingsWindowBrowserProxy} from './browser_proxy.js';
import type {PrefValue} from './prefs.js';
import {prefs} from './prefs.js';

export const PREF_MEMORY_SAVER =
    'performance_tuning.high_efficiency_mode.state';
export const PREF_ENERGY_SAVER = 'performance_tuning.battery_saver_mode.state';
// compass::kHibernateAfterMinutes and kKeepPinnedTabsActive
// (browser/window_sync/tab_hibernation_hooks.h), in Local State.
export const PREF_HIBERNATE_AFTER = 'compass.tabs.hibernate_after_minutes';
export const PREF_KEEP_PINNED_ACTIVE = 'compass.tabs.keep_pinned_active';
export const PREF_LIVE_CAPTION = 'accessibility.captions.live_caption_enabled';
export const PREF_FOCUS_HIGHLIGHT = 'settings.a11y.focus_highlight';
export const PREF_CARET_BROWSING = 'settings.a11y.caretbrowsing.enabled';

export interface Choice<T> {
  value: T;
  label: string;
}

// performance_manager::user_tuning::prefs::BatterySaverModeState.
export const ENERGY_SAVER_MODES: Array<Choice<number>> = [
  {value: 0, label: i18n('advancedPaneEnergySaverOff')},
  {value: 1, label: i18n('advancedPaneEnergySaverBatteryLow')},
  {value: 2, label: i18n('advancedPaneEnergySaverUnplugged')},
  {value: 3, label: i18n('advancedPaneEnergySaverAlways')},
];

// "Hibernate inactive tabs": Memory Saver off, on with upstream's timing, or
// on after a number of minutes. The menu's values.
export const HIBERNATE_NEVER = 'never';
export const HIBERNATE_AUTO = 'auto';
export const HIBERNATE_CUSTOM = 'custom';
// The delays the menu offers, in minutes; others show as Custom.
export const HIBERNATE_PRESETS = [3, 5, 10, 15, 30, 60, 120];
// compass::kMaxHibernateAfterMinutes.
export const HIBERNATE_MAX_MINUTES = 24 * 60;

export function hibernateLabel(minutes: number): string {
  return minutes % 60 === 0 ?
      i18nPlural('advancedPaneHibernateAfterHours', minutes / 60) :
      i18nPlural('advancedPaneHibernateAfterMinutes', minutes);
}

// The pane's rows as it grouped them before the window had pages: shown
// where no page says otherwise.
const DEFAULT_LAYOUT: LayoutGroup[] = [
  {
    title: i18n('advancedPanePerformance'),
    rows: ['memorySaver', 'keepPinnedActive', 'energySaver'],
  },
  {
    title: i18n('advancedPaneAccessibility'),
    rows: ['liveCaption', 'focusHighlight', 'caretBrowsing'],
  },
  {title: i18n('advancedPaneReset'), rows: ['reset']},
];

// Advanced (docs/design/settings-window.md, phase 5): performance,
// accessibility, and resetting upstream's settings. Development Mode is a row
// under it that opens its own page (panes.ts); Compass's version and updates
// are the About pane's (about_pane.ts).
export class CompassSettingsAdvancedPaneElement extends CrLitElement {
  static get is() {
    return 'compass-settings-advanced-pane';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      prefsVersion_: {type: Number},
      confirmingReset_: {type: Boolean},
      resetting_: {type: Boolean},
      resetDone_: {type: Boolean},
      layout: {type: Array},
      customHibernate_: {type: Boolean},
    };
  }

  protected accessor prefsVersion_: number = 0;
  protected accessor confirmingReset_: boolean = false;
  protected accessor resetting_: boolean = false;
  protected accessor resetDone_: boolean = false;
  // Custom… was chosen: the minutes field shows, whatever the pref holds.
  protected accessor customHibernate_: boolean = false;

  protected readonly energySaverModes = ENERGY_SAVER_MODES;
  protected readonly hibernatePresets = HIBERNATE_PRESETS;
  protected readonly hibernateMaxMinutes = HIBERNATE_MAX_MINUTES;

  private handler_ = SettingsWindowBrowserProxy.getInstance().handler;
  private prefListener_ = (_name: string, _pref: PrefValue) =>
      this.prefsVersion_++;
  // What the path asked to scroll to ("performance", "reset"...).
  private focus_ = '';

  // The page's groups of this pane's rows (layout.ts), set by the window;
  // the pane's own grouping without one.
  accessor layout: LayoutGroup[]|null = null;

  protected getLayout_(): LayoutGroup[] {
    return this.layout || DEFAULT_LAYOUT;
  }

  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    this.focus_ =
        new URLSearchParams(window.location.search).get('focus') || '';
    prefs.addListener(this.prefListener_);
    prefs
        .load([
          PREF_MEMORY_SAVER,
          PREF_HIBERNATE_AFTER,
          PREF_KEEP_PINNED_ACTIVE,
          PREF_ENERGY_SAVER,
          PREF_LIVE_CAPTION,
          PREF_FOCUS_HIGHLIGHT,
          PREF_CARET_BROWSING,
        ])
        .then(() => this.prefsVersion_++);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    prefs.removeListener(this.prefListener_);
  }

  override updated(changedProperties: PropertyValues<this>) {
    super.updated(changedProperties);
    applyPics(this, this.getLayout_(), '/settings_window/pics/');
    if (this.focus_) {
      this.querySelector(`[data-row="${CSS.escape(this.focus_)}"]`)
          ?.scrollIntoView({block: 'start'});
      this.focus_ = '';
    }
  }

  // Template helpers.

  protected getBool_(name: string): boolean {
    return prefs.get(name)?.value === true;
  }

  protected getNumber_(name: string): number {
    const value = prefs.get(name)?.value;
    return typeof value === 'number' ? value : 0;
  }

  protected isEnforced_(name: string): boolean {
    return !!prefs.get(name)?.enforced;
  }

  protected isMemorySaverOn_(): boolean {
    return this.getNumber_(PREF_MEMORY_SAVER) === 2;
  }

  protected getHibernateMinutes_(): number {
    return this.getNumber_(PREF_HIBERNATE_AFTER);
  }

  // The menu's value for the prefs, or Custom while it's chosen.
  protected getHibernateChoice_(): string {
    if (!this.isMemorySaverOn_()) {
      return HIBERNATE_NEVER;
    }
    const minutes = this.getHibernateMinutes_();
    if (minutes <= 0) {
      return HIBERNATE_AUTO;
    }
    if (this.customHibernate_ || !HIBERNATE_PRESETS.includes(minutes)) {
      return HIBERNATE_CUSTOM;
    }
    return String(minutes);
  }

  protected isHibernateEnforced_(): boolean {
    return this.isEnforced_(PREF_MEMORY_SAVER) ||
        this.isEnforced_(PREF_HIBERNATE_AFTER);
  }

  protected getResetText_(): string {
    if (this.resetting_) {
      return i18n('advancedPaneResetting');
    }
    return this.resetDone_ ? i18n('advancedPaneResetDone') :
                             i18n('advancedPaneResetSettingsDetail');
  }

  // Events.

  protected onHibernateChange_(e: Event) {
    const value = (e.target as HTMLSelectElement).value;
    this.customHibernate_ = value === HIBERNATE_CUSTOM;
    if (value === HIBERNATE_NEVER) {
      prefs.set(PREF_MEMORY_SAVER, 0);
      return;
    }
    if (value === HIBERNATE_CUSTOM) {
      // The field starts from the delay in use, else from 20 minutes.
      const minutes = this.getHibernateMinutes_();
      prefs.set(PREF_HIBERNATE_AFTER, minutes > 0 ? minutes : 20);
    } else {
      prefs.set(
          PREF_HIBERNATE_AFTER, value === HIBERNATE_AUTO ? 0 : Number(value));
    }
    prefs.set(PREF_MEMORY_SAVER, 2);
  }

  protected onHibernateMinutesChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const minutes = Math.round(Number(input.value));
    if (!Number.isFinite(minutes) || minutes < 1 ||
        minutes > HIBERNATE_MAX_MINUTES) {
      // Back to the delay in use.
      input.value = String(this.getHibernateMinutes_());
      return;
    }
    prefs.set(PREF_HIBERNATE_AFTER, minutes);
  }

  protected onEnergySaverChange_(e: Event) {
    prefs.set(PREF_ENERGY_SAVER, Number((e.target as HTMLSelectElement).value));
  }

  protected onSwitchChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    prefs.set(input.dataset['pref']!, input.checked);
  }

  protected onResetClick_() {
    this.confirmingReset_ = true;
    this.resetDone_ = false;
  }

  protected onResetCancelClick_() {
    this.confirmingReset_ = false;
  }

  protected async onResetConfirmClick_() {
    this.confirmingReset_ = false;
    this.resetting_ = true;
    await this.handler_.resetSettings();
    this.resetting_ = false;
    this.resetDone_ = true;
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-advanced-pane': CompassSettingsAdvancedPaneElement;
  }
}

customElements.define(
    CompassSettingsAdvancedPaneElement.is, CompassSettingsAdvancedPaneElement);
