// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';
import type {TemplateResult} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n, i18nPlural} from '../i18n.js';
import type {Item, Notes, Release} from '../whats_new.mojom-webui.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {WhatsNewBrowserProxy} from './browser_proxy.js';
import {glyph} from './glyphs.js';
import {scene} from './scenes.js';

// The tints the cards take in turn (whats_new.html's --tint1 to --tint5).
const TINTS = 5;

// Where the compass's needle rests (degrees): toward the headline.
const NEEDLE_REST = 28;

// A stop on the route from the version the user had to the running one.
export interface RouteStop {
  version: string;
  // Short, "Nov 30"; empty for the version the user had (no notes).
  date: string;
  // "You were here", "You're here", or empty.
  label: string;
  // The release it jumps to; null for the version the user had.
  release: Release|null;
}

// compass://whats-new (docs/design/whats-new.md): the releases since the
// version the user last saw, newest first.
// - The header: the newest lead in the serif over a drifting aurora, how
//   many releases and new things since, and a compass whose needle follows
//   the pointer.
// - The route: the version the user had, each release since, and the
//   running one, as stops; a stop scrolls to its release.
// - The releases: titled items are cards with their glyph (glyphs.ts) as
//   art; the newest release's first card is the big tile. A light follows
//   the pointer over the cards. Untitled items (fixes, footnotes) are a
//   list under their release's cards.
export class CompassWhatsNewAppElement extends CrLitElement {
  static get is() {
    return 'compass-whats-new-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      notes_: {type: Object},
      state_: {type: String, reflect: true},
      needle_: {type: Number},
    };
  }

  protected accessor notes_: Notes|null = null;
  // 'loading', 'ready' or 'failed'.
  protected accessor state_: string = 'loading';
  // The needle's angle while the pointer is over the page, or null at rest.
  protected accessor needle_: number|null = null;

  private readonly proxy_ = WhatsNewBrowserProxy.getInstance();
  private readonly reducedMotion_ =
      window.matchMedia('(prefers-reduced-motion: reduce)');
  private readonly onPointerMove_ = (e: PointerEvent) => this.aimNeedle_(e);
  private readonly onPointerLeave_ = () => this.needle_ = null;

  override connectedCallback() {
    super.connectedCallback();
    this.load_();
    document.addEventListener('pointermove', this.onPointerMove_);
    document.documentElement.addEventListener(
        'pointerleave', this.onPointerLeave_);
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    document.removeEventListener('pointermove', this.onPointerMove_);
    document.documentElement.removeEventListener(
        'pointerleave', this.onPointerLeave_);
  }

  private async load_() {
    this.state_ = 'loading';
    const {notes} = await this.proxy_.handler.getNotes();
    this.notes_ = notes;
    this.state_ = notes ? 'ready' : 'failed';
  }

  protected onRetryClick_() {
    this.load_();
  }

  // The compass ------------------------------------------------------------

  // Points the needle at the pointer, the short way round from where it is.
  private aimNeedle_(e: PointerEvent) {
    if (this.reducedMotion_.matches) {
      return;
    }
    const rose = this.shadowRoot?.querySelector('.rose');
    if (!rose) {
      return;
    }
    const box = rose.getBoundingClientRect();
    const x = e.clientX - (box.left + box.width / 2);
    const y = e.clientY - (box.top + box.height / 2);
    const target = Math.atan2(x, -y) * 180 / Math.PI;
    const from = this.needle_ ?? NEEDLE_REST;
    const turn = ((target - from) % 360 + 540) % 360 - 180;
    this.needle_ = from + turn;
  }

  protected get needleStyle_(): string {
    return this.needle_ === null ? '' : `--needle: ${this.needle_}deg`;
  }

  // The header -------------------------------------------------------------

  protected get newest_(): Release|null {
    return this.notes_?.releases[0] ?? null;
  }

  // The version in the header: the running one (dev builds: the newest).
  protected get shownVersion_(): string {
    return this.notes_?.toVersion || this.newest_?.version || '';
  }

  // The headline: the newest lead since the version seen.
  protected get headline_(): string {
    const withLead = this.notes_?.releases.find(release => release.lead);
    return withLead?.lead || i18n('whatsNewTitle');
  }

  protected get isUpdate_(): boolean {
    return !!this.notes_?.fromVersion;
  }

  protected get releaseCount_(): number {
    return this.notes_?.releases.length ?? 0;
  }

  protected get thingCount_(): number {
    return (this.notes_?.releases ?? [])
        .reduce((count, release) => count + release.items.length, 0);
  }

  protected get releaseNoun_(): string {
    return i18nPlural('whatsNewReleaseNoun', this.releaseCount_);
  }

  protected get thingNoun_(): string {
    return i18nPlural('whatsNewThingNoun', this.thingCount_);
  }

  // Notes are in English; say so in other languages.
  protected get showsEnglishNote_(): boolean {
    return !document.documentElement.lang.startsWith('en');
  }

  // The route --------------------------------------------------------------

  // Oldest first: the version the user had, then each release.
  protected get route_(): RouteStop[] {
    const releases = [...(this.notes_?.releases ?? [])].reverse();
    const stops: RouteStop[] = releases.map((release, index) => ({
      version: release.version,
      date: this.formatDate_(release.date, 'short'),
      label: index === releases.length - 1 && this.isUpdate_ ?
          i18n('whatsNewRouteTo') :
          '',
      release,
    }));
    if (this.isUpdate_) {
      stops.unshift({
        version: this.notes_!.fromVersion,
        date: '',
        label: i18n('whatsNewRouteFrom'),
        release: null,
      });
    }
    return stops;
  }

  protected get showsRoute_(): boolean {
    return this.route_.length > 1;
  }

  protected onStopClick_(e: Event) {
    const version = (e.currentTarget as HTMLElement).dataset['version'];
    this.shadowRoot?.querySelector(`section[data-version="${version}"]`)
        ?.scrollIntoView({
          behavior: this.reducedMotion_.matches ? 'auto' : 'smooth',
          block: 'start',
        });
  }

  // The cards --------------------------------------------------------------

  protected titled_(release: Release): Item[] {
    return release.items.filter(item => item.title);
  }

  protected untitled_(release: Release): Item[] {
    return release.items.filter(item => !item.title);
  }

  // The card's tint, counted across the page so neighbors differ.
  protected tint_(release: Release, index: number): string {
    let before = 0;
    for (const other of this.notes_?.releases ?? []) {
      if (other === release) {
        break;
      }
      before += this.titled_(other).length;
    }
    return `t${(before + index) % TINTS + 1}`;
  }

  // The newest release's first card is the big tile.
  protected isWide_(release: Release, index: number): boolean {
    return release === this.newest_ && index === 0;
  }

  protected cardClass_(release: Release, index: number): string {
    const wide = this.isWide_(release, index) ? ' wide' : '';
    return `feature ${this.tint_(release, index)}${wide}`;
  }

  // A card's icon (glyphs.ts), an <svg>, beside its title.
  protected glyph_(item: Item): TemplateResult {
    return glyph(item.glyph);
  }

  // A card's picture (scenes.ts): its glyph's own little animated scene.
  protected scene_(item: Item): TemplateResult {
    return scene(item.glyph);
  }

  // The newest release's cards rise in order as the page opens; older ones
  // as they scroll in (app.css).
  protected riseStyle_(release: Release, index: number): string {
    return release === this.newest_ ? `--i: ${index + 2}` : '';
  }

  // The light under the pointer, in the card's own coordinates.
  protected onCardPointermove_(e: PointerEvent) {
    const card = e.currentTarget as HTMLElement;
    const box = card.getBoundingClientRect();
    card.style.setProperty('--mx', `${e.clientX - box.left}px`);
    card.style.setProperty('--my', `${e.clientY - box.top}px`);
  }

  protected formatDate_(date: string, length: 'long'|'short' = 'long'):
      string {
    if (!/^\d{4}-\d{2}-\d{2}$/.test(date)) {
      return '';
    }
    const [year = 0, month = 1, day = 1] = date.split('-').map(Number);
    const options: Intl.DateTimeFormatOptions = length === 'long' ?
        {day: 'numeric', month: 'long', year: 'numeric'} :
        {day: 'numeric', month: 'short'};
    return new Intl.DateTimeFormat(document.documentElement.lang, options)
        .format(new Date(year, month - 1, day));
  }

  protected channelName_(channel: string): string {
    switch (channel) {
      case 'stable':
        return i18n('aboutPaneChannelStable');
      case 'beta':
        return i18n('aboutPaneChannelBeta');
      case 'canary':
        return i18n('aboutPaneChannelCanary');
      default:
        return '';
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-whats-new-app': CompassWhatsNewAppElement;
  }
}

customElements.define(
    CompassWhatsNewAppElement.is, CompassWhatsNewAppElement);
