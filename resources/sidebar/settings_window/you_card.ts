// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import './icon.js';

import {loadTimeData} from '//resources/js/load_time_data.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {i18nF, i18nPlural} from '../i18n.js';
import type {ProfileDetails, Space, ViewportRect} from '../sidebar.mojom-webui.js';

import {SettingsWindowBrowserProxy} from './browser_proxy.js';
import {prefs} from './prefs.js';
import {getHtml} from './you_card.html.js';
import {exportSpaces, navigate} from './you_shared.js';

// The user's name (Local State; the welcome page asks for it).
const PREF_USER_NAME = 'compass.user_name';
// When they first used Compass (Local State, read-only): a base::Time,
// microseconds since 1601 as a string.
const PREF_FIRST_USE = 'compass.first_use_time';
// The card's hue (Local State, synced): -1 until it's picked.
const PREF_CARD_HUE = 'compass.card_hue';
// Milliseconds from 1601 to the Unix epoch.
const WINDOWS_EPOCH_OFFSET_MS = 11644473600000;
// The most anniversaries the card stamps (the latest ones).
const MAX_STAMPS = 3;
// The card's corners (window.css, .you-card), for its picture.
const CARD_RADIUS = 16;

// An anniversary stamp: |years| with Compass; |next| is the one to come.
export interface YouStamp {
  years: number;
  next: boolean;
}

// Settings › You's card (docs/design/settings-window.md, "You"), a member
// card: an arc in a gradient of a random hue that keeps turning (a click
// picks another), the user's name (the window's profile's until they give
// one), how many profiles and spaces there are, a stamp per anniversary of
// the first use and the next one faint, and since when; quick actions
// under it.
export class CompassSettingsYouCardElement extends CrLitElement {
  static get is() {
    return 'compass-settings-you-card';
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      profiles_: {type: Array},
      spaces_: {type: Array},
      copied_: {type: Boolean},
      userName_: {type: String},
      firstUse_: {type: Number},
      hue_: {type: Number},
    };
  }

  protected accessor profiles_: ProfileDetails[] = [];
  protected accessor spaces_: Space[] = [];
  protected accessor copied_: boolean = false;
  protected accessor userName_: string = '';
  // Milliseconds since the Unix epoch; 0 until it's known.
  protected accessor firstUse_: number = 0;
  // The saved hue; -1 until it's read.
  protected accessor hue_: number = -1;

  private listeners_: number[] = [];
  private readonly onPref_ = (name: string) => {
    if (name === PREF_USER_NAME) {
      this.userName_ = String(prefs.get(PREF_USER_NAME)?.value ?? '');
    } else if (name === PREF_CARD_HUE) {
      const hue = Number(prefs.get(PREF_CARD_HUE)?.value ?? -1);
      if (hue >= 0) {
        this.hue_ = hue;
      } else {
        // The first time: one at random, kept (and synced).
        this.setHue_(randomHue());
      }
    } else if (name === PREF_FIRST_USE) {
      this.firstUse_ = parseTime(prefs.get(PREF_FIRST_USE)?.value);
    }
  };

  override createRenderRoot() {
    return this;
  }

  override connectedCallback() {
    super.connectedCallback();
    const proxy = SettingsWindowBrowserProxy.getInstance();
    prefs.addListener(this.onPref_);
    prefs.load([PREF_USER_NAME, PREF_FIRST_USE, PREF_CARD_HUE]);
    proxy.handler.getProfiles().then(
        ({profiles}: {profiles: ProfileDetails[]}) => this.profiles_ =
            profiles);
    proxy.handler.getSpaces().then(
        ({spaces}: {spaces: Space[]}) => this.spaces_ = spaces);
    this.listeners_ = [
      proxy.callbackRouter.profilesChanged.addListener(
          (profiles: ProfileDetails[]) => this.profiles_ = profiles),
      proxy.callbackRouter.spacesChanged.addListener(
          (spaces: Space[]) => this.spaces_ = spaces),
    ];
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    prefs.removeListener(this.onPref_);
    const router = SettingsWindowBrowserProxy.getInstance().callbackRouter;
    for (const id of this.listeners_) {
      router.removeListener(id);
    }
    this.listeners_ = [];
  }

  protected getProfile_(): ProfileDetails|undefined {
    return this.profiles_.find(profile => profile.current);
  }

  protected getOwnSpaces_(): Space[] {
    return this.spaces_.filter(space => space.ownProfile);
  }

  // Until the saved hue is read, the stylesheet's.
  protected getCardStyle_(): string {
    return this.hue_ >= 0 ? `--you-seed: ${this.hue_}` : '';
  }

  // Another hue, far enough from this one to tell.
  protected onShuffleClick_() {
    this.setHue_(Math.floor(
        (Math.max(this.hue_, 0) + 90 + Math.random() * 180) % 360));
  }

  private setHue_(hue: number) {
    this.hue_ = hue;
    prefs.set(PREF_CARD_HUE, hue);
  }

  // The user's name, else the profile's.
  protected getName_(): string {
    return this.userName_ || this.getProfile_()?.name || '';
  }

  // Saved as it's left; emptied, the card shows the profile's name again.
  protected onNameChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const name = input.value.trim();
    prefs.set(PREF_USER_NAME, name);
    this.userName_ = name;
    input.value = this.getName_();
  }

  protected onNameKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      (e.target as HTMLInputElement).blur();
    }
  }

  protected getAbout_(): string {
    const profiles = this.profiles_.filter(profile => !profile.elsewhere);
    return [
      i18nPlural('settingsWindowYouProfileCount', profiles.length),
      i18nPlural('settingsWindowYouSpaceCount', this.getOwnSpaces_().length),
    ].join(' · ');
  }

  // Whole years since the first use.
  private getYears_(): number {
    if (!this.firstUse_) {
      return 0;
    }
    const start = new Date(this.firstUse_);
    const now = new Date();
    let years = now.getFullYear() - start.getFullYear();
    if (now.getMonth() < start.getMonth() ||
        (now.getMonth() === start.getMonth() &&
         now.getDate() < start.getDate())) {
      years--;
    }
    return Math.max(years, 0);
  }

  // The latest anniversaries, oldest first, then the next one.
  protected getStamps_(): YouStamp[] {
    if (!this.firstUse_) {
      return [];
    }
    const years = this.getYears_();
    const stamps: YouStamp[] = [];
    for (let year = Math.max(1, years - MAX_STAMPS + 1); year <= years;
         year++) {
      stamps.push({years: year, next: false});
    }
    stamps.push({years: years + 1, next: true});
    return stamps;
  }

  // Older stamps fade; each is turned a little, the same way every time.
  protected getStampStyle_(stamp: YouStamp): string {
    const tilt = ((stamp.years * 37) % 17) - 8;
    return `--tilt: ${tilt}deg; --age: ${
        stamp.next ? 0 : this.getYears_() - stamp.years}`;
  }

  protected getStampLabel_(stamp: YouStamp): string {
    return i18nPlural('settingsWindowYouStampYears', stamp.years);
  }

  protected getStampTitle_(stamp: YouStamp): string {
    if (!stamp.next) {
      return i18nPlural('settingsWindowYouStampTitle', stamp.years);
    }
    const date = new Date(this.firstUse_);
    date.setFullYear(date.getFullYear() + stamp.years);
    return i18nF('settingsWindowYouNextStamp', formatDate(date.getTime()));
  }

  protected getSince_(): string {
    return this.firstUse_ ? formatDate(this.firstUse_) : '';
  }

  protected getSinceTitle_(): string {
    return i18nF('settingsWindowYouSince', this.getSince_());
  }

  // A picture of the card as it shows now (its colors where they've turned
  // to): the system's share picker on macOS, copied elsewhere.
  protected async onShareClick_(e: Event) {
    const card = this.querySelector<HTMLElement>('.you-card');
    if (!card) {
      return;
    }
    (document.activeElement as HTMLElement | null)?.blur();
    const {copied} =
        await SettingsWindowBrowserProxy.getInstance().handler.shareCard(
            viewportRect(card), CARD_RADIUS,
            viewportRect(e.currentTarget as HTMLElement));
    this.copied_ = copied;
  }

  protected onExportClick_() {
    exportSpaces();
  }

  protected onImportClick_() {
    navigate(this, 'you/import');
  }

}

function viewportRect(element: HTMLElement): ViewportRect {
  const rect = element.getBoundingClientRect();
  return {x: rect.x, y: rect.y, width: rect.width, height: rect.height};
}

// A hue for a card that has none yet.
function randomHue(): number {
  return Math.floor(Math.random() * 360);
}

// A base::Time pref's value as milliseconds since the Unix epoch; 0 if it
// isn't one or is null.
function parseTime(value: unknown): number {
  if (typeof value !== 'string' || !/^\d+$/.test(value) || value === '0') {
    return 0;
  }
  return Number(BigInt(value) / 1000n) - WINDOWS_EPOCH_OFFSET_MS;
}

// "19 Dec 2026", in the UI's language; "2026/12/19" in Chinese, Japanese and
// Korean, whose form with words is too wide for the card.
function formatDate(ms: number): string {
  const language = loadTimeData.valueExists('language') ?
      loadTimeData.getString('language') :
      undefined;
  const month = /^(zh|ja|ko)/.test(language ?? '') ? 'numeric' : 'short';
  return new Date(ms).toLocaleDateString(
      language, {day: 'numeric', month, year: 'numeric'});
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-settings-you-card': CompassSettingsYouCardElement;
  }
}

customElements.define(
    CompassSettingsYouCardElement.is, CompassSettingsYouCardElement);
