// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {SPACE_COLORS} from '../colors.js';
import type {PaletteColor} from '../colors.js';
import {i18n, i18nF} from '../i18n.js';
import type {DefaultBrowserState, SpaceColor, SpaceIcon} from '../sidebar.mojom-webui.js';
import '../compass_icon.js';
import '../glyph_picker.js';
import {findSpaceGlyph, glyphLabel, QUICK_SPACE_GLYPHS} from '../space_icons.js';
import type {SpaceGlyph} from '../space_glyphs.js';
import type {State} from '../welcome.mojom-webui.js';

import {getCss as getSitePillCss} from '/compass_ui/site_pill.css.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {WelcomeBrowserProxy} from './browser_proxy.js';

// The onboarding's steps, in order. A step the browser has nothing for
// (nothing to import, a default browser that can't be changed, no space)
// is left out.
export type Step = 'welcome'|'import'|'defaultBrowser'|'space'|'sync'|
    'adBlock'|'analytics'|'ai'|'done';

// compass://welcome (docs/design/onboarding.md): the first-run onboarding,
// a card of steps. Each step changes a setting here, or opens the settings
// window where that's done already; Skip moves on, "Skip setup" ends it.
// Finishing or skipping marks it done for good, and closes the tab.
export class CompassWelcomeAppElement extends CrLitElement {
  static get is() {
    return 'compass-welcome-app';
  }

  static override get styles() {
    return [getSitePillCss(), getCss()];
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      state_: {type: Object},
      step_: {type: String, reflect: true},
      userName_: {type: String},
      spaceName_: {type: String},
      spaceColor_: {type: Object},
      spaceIcon_: {type: Object},
      defaultBrowser_: {type: Object},
      adBlock_: {type: Boolean},
      analytics_: {type: Boolean},
      analyticsPreview_: {type: String},
      settingDefault_: {type: Boolean},
      opened_: {type: Array},
      glyphOpen_: {type: Boolean},
      skipping_: {type: Boolean},
    };
  }

  // Null until the browser answers.
  protected accessor state_: State|null = null;
  protected accessor step_: Step = 'welcome';
  // The first step's name field (compass.user_name).
  protected accessor userName_: string = '';
  protected accessor spaceName_: string = '';
  protected accessor spaceColor_: SpaceColor|null = null;
  protected accessor spaceIcon_: SpaceIcon|null = null;
  protected accessor defaultBrowser_: DefaultBrowserState|null = null;
  protected accessor adBlock_: boolean = true;
  // compass.analytics.enabled: off until the user turns it on here.
  protected accessor analytics_: boolean = false;
  // "See what's sent": the ping as it would be sent, once opened.
  protected accessor analyticsPreview_: string = '';
  // The system is being asked to make Compass the default.
  protected accessor settingDefault_: boolean = false;
  // The steps whose page the user opened (import, sync, AI).
  protected accessor opened_: Step[] = [];
  // The glyph picker is open below the row.
  protected accessor glyphOpen_: boolean = false;
  // The analytics step showed, so Skip setup can end the onboarding.
  private analyticsSeen_ = false;
  // Skip setup came before the analytics step: it shows that step, which
  // Done ends, as when it's asked alone.
  protected accessor skipping_: boolean = false;

  protected readonly colors_: PaletteColor[] = SPACE_COLORS;
  protected readonly symbols_: SpaceGlyph[] = QUICK_SPACE_GLYPHS;
  private readonly proxy_ = WelcomeBrowserProxy.getInstance();

  override connectedCallback() {
    super.connectedCallback();
    this.load_();
  }

  private async load_() {
    const {state} = await this.proxy_.handler.getState();
    this.state_ = state;
    this.userName_ = state.userName;
    this.spaceName_ = state.spaceName;
    this.spaceColor_ = state.spaceColor;
    this.spaceIcon_ = state.spaceIcon;
    this.defaultBrowser_ = state.defaultBrowser;
    this.adBlock_ = state.adBlockEnabled;
    this.analytics_ = state.analyticsEnabled;
    // Asked on its own (an install from before the step): only that step.
    if (state.analyticsOnly) {
      this.step_ = 'analytics';
    }
  }

  // The steps --------------------------------------------------------------

  protected get steps_(): Step[] {
    const state = this.state_;
    if (!state) {
      return ['welcome'];
    }
    if (state.analyticsOnly) {
      return ['analytics'];
    }
    const steps: Step[] = ['welcome'];
    if (state.hasImportSources) {
      steps.push('import');
    }
    const browser = state.defaultBrowser;
    // Left out when nothing can change it; kept once it's done, to say so.
    if (browser.isDefault ||
        (browser.canBeDefault && !browser.disabledByPolicy)) {
      steps.push('defaultBrowser');
    }
    if (state.spaceId) {
      steps.push('space');
    }
    steps.push('sync', 'adBlock', 'analytics', 'ai', 'done');
    return steps;
  }

  // "Step 2 of 6", counting neither the welcome nor the end.
  protected get progress_(): string {
    const steps: Step[] =
        this.steps_.filter(s => s !== 'welcome' && s !== 'done');
    const index = steps.indexOf(this.step_);
    return index < 0 ? '' :
                       i18nF('welcomeStepOf', index + 1, steps.length);
  }

  protected get progressFraction_(): number {
    const steps = this.steps_;
    return steps.length < 2 ?
        0 :
        steps.indexOf(this.step_) / (steps.length - 1);
  }

  protected get canGoBack_(): boolean {
    return this.steps_.indexOf(this.step_) > 0 && this.step_ !== 'done' &&
        !this.skipping_;
  }

  // Asked about analytics only: one step, which Done ends.
  protected get analyticsOnly_(): boolean {
    return !!this.state_?.analyticsOnly;
  }

  // The analytics step ends the onboarding: asked alone, or reached by
  // Skip setup.
  protected get analyticsLast_(): boolean {
    return this.analyticsOnly_ || this.skipping_;
  }

  // Whether the step did its thing, so moving on is Continue, not Skip.
  protected get stepDone_(): boolean {
    return this.step_ === 'defaultBrowser' ? this.isDefault_ :
                                             this.opened_.includes(this.step_);
  }

  // Get started on the welcome; Continue where the choice is made in the
  // step (space, ad blocking) or once it did its thing; Skip until then.
  protected get nextLabel_(): string {
    switch (this.step_) {
      case 'welcome':
        return i18n('welcomeStart');
      case 'space':
      case 'adBlock':
      case 'analytics':
        return i18n('welcomeNext');
      default:
        return this.stepDone_ ? i18n('welcomeNext') : i18n('welcomeSkip');
    }
  }

  private markOpened_() {
    if (!this.opened_.includes(this.step_)) {
      this.opened_ = [...this.opened_, this.step_];
    }
  }

  protected onNextClick_() {
    this.leaveStep_();
    const steps = this.steps_;
    const next = steps[steps.indexOf(this.step_) + 1];
    if (next) {
      this.step_ = next;
      this.analyticsSeen_ ||= next === 'analytics';
    }
  }

  protected onBackClick_() {
    const steps = this.steps_;
    const index = steps.indexOf(this.step_);
    if (index > 0) {
      this.step_ = steps[index - 1]!;
    }
  }

  protected onFinishClick_() {
    this.leaveStep_();
    this.proxy_.handler.finish();
  }

  // Skip setup: the analytics question still comes first, unless it
  // showed already (its switch stays off unless the user turns it on).
  protected onSkipSetupClick_() {
    if (this.analyticsSeen_ || !this.steps_.includes('analytics')) {
      this.onFinishClick_();
      return;
    }
    this.leaveStep_();
    this.skipping_ = true;
    this.step_ = 'analytics';
  }

  // What a step keeps when the user moves on from it.
  private leaveStep_() {
    if (this.step_ === 'welcome' && this.state_) {
      // The user's name, which the profile takes too.
      const userName = this.userName_.trim();
      if (userName && userName !== this.state_.userName) {
        this.proxy_.handler.setUserName(userName);
        this.state_ = {...this.state_, userName};
      }
      return;
    }
    if (this.step_ !== 'space' || !this.state_) {
      return;
    }
    const name = this.spaceName_.trim();
    if (name && name !== this.state_.spaceName) {
      this.proxy_.handler.renameSpace(this.state_.spaceId, name);
      this.state_ = {...this.state_, spaceName: name};
    }
  }

  // Name -------------------------------------------------------------------

  protected onUserNameInput_(e: Event) {
    this.userName_ = (e.target as HTMLInputElement).value;
  }

  protected onUserNameKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && this.state_) {
      this.onNextClick_();
    }
  }

  // Import -----------------------------------------------------------------

  protected onImportClick_() {
    this.proxy_.handler.openImport();
    this.markOpened_();
  }

  // Default browser --------------------------------------------------------

  protected get isDefault_(): boolean {
    return !!this.defaultBrowser_?.isDefault;
  }

  protected async onMakeDefaultClick_() {
    this.settingDefault_ = true;
    const {state} = await this.proxy_.handler.setAsDefaultBrowser();
    this.defaultBrowser_ = state;
    this.settingDefault_ = false;
  }

  // Space ------------------------------------------------------------------

  protected onSpaceNameInput_(e: Event) {
    this.spaceName_ = (e.target as HTMLInputElement).value;
  }

  protected onSpaceNameKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter') {
      this.onNextClick_();
    }
  }

  protected isSelectedColor_(color: SpaceColor|null): boolean {
    const current = this.spaceColor_;
    if (!color || !current) {
      return !color && !current;
    }
    return color.red === current.red && color.green === current.green &&
        color.blue === current.blue;
  }

  // A swatch: its data-index is in colors_.
  protected onColorClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    const swatch = this.colors_[index];
    if (!this.state_ || !swatch) {
      return;
    }
    const color = swatch.color;
    this.spaceColor_ = color;
    this.proxy_.handler.setSpaceColor(this.state_.spaceId, color);
  }

  protected swatchStyle_(color: SpaceColor|null): string {
    return color ? `background: rgb(${color.red}, ${color.green}, ${
                       color.blue})` :
                   '';
  }

  // Whether |symbol| is the space's icon; '' for none. An emoji (set in the
  // space editor) is neither.
  protected isIcon_(symbol: string): boolean {
    const icon = this.spaceIcon_;
    return symbol ? icon?.symbol === symbol : !icon;
  }

  protected getGlyphLabel_(glyph: SpaceGlyph): string {
    return glyphLabel(glyph.label);
  }

  // The space's glyph when the row doesn't offer it (the glyph picker's
  // button shows it), else null.
  protected getOtherGlyph_(): SpaceGlyph|null {
    const name = this.spaceIcon_?.symbol;
    if (!name || this.symbols_.some(glyph => glyph.name === name)) {
      return null;
    }
    return findSpaceGlyph(name);
  }

  // An icon choice: its data-symbol is a glyph's name, or '' for none.
  protected onSymbolClick_(e: Event) {
    this.setSymbol_((e.currentTarget as HTMLElement).dataset['symbol'] ?? '');
  }

  protected onGlyphButtonClick_() {
    this.glyphOpen_ = !this.glyphOpen_;
  }

  // Sets the glyph and closes the picker.
  protected onGlyphPick_(e: CustomEvent<{name: string}>) {
    this.setSymbol_(e.detail.name);
    this.glyphOpen_ = false;
  }

  // Esc in the picker (after clearing its search) closes it.
  protected onGlyphKeydown_(e: KeyboardEvent) {
    if (e.key === 'Escape') {
      e.stopPropagation();
      this.glyphOpen_ = false;
    }
  }

  private setSymbol_(name: string) {
    if (!this.state_) {
      return;
    }
    const icon: SpaceIcon|null = name ? {symbol: name} : null;
    this.spaceIcon_ = icon;
    this.proxy_.handler.setSpaceIcon(this.state_.spaceId, icon);
  }

  // Sync, ad blocking, AI --------------------------------------------------

  protected onSyncClick_() {
    this.proxy_.handler.openSync();
    this.markOpened_();
  }

  protected onAdBlockChange_(e: Event) {
    this.adBlock_ = (e.target as HTMLInputElement).checked;
    this.proxy_.handler.setAdBlockEnabled(this.adBlock_);
  }

  // The switch starts off; only the user turns it on.
  protected onAnalyticsChange_(e: Event) {
    this.analytics_ = (e.target as HTMLInputElement).checked;
    this.proxy_.handler.setAnalyticsEnabled(this.analytics_);
  }

  // "See what's sent" opens the ping as it would be sent now.
  protected async onAnalyticsDetailsToggle_(e: Event) {
    if ((e.target as HTMLDetailsElement).open && !this.analyticsPreview_) {
      const {json} = await this.proxy_.handler.getAnalyticsPreview();
      this.analyticsPreview_ = json;
    }
  }

  protected onAiClick_() {
    this.proxy_.handler.openAiSettings();
    this.markOpened_();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-welcome-app': CompassWelcomeAppElement;
  }
}

customElements.define(CompassWelcomeAppElement.is, CompassWelcomeAppElement);
