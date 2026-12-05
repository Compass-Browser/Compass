// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {ColorChangeUpdater} from '//resources/cr_components/color_change_listener/colors_css_updater.js';
import {loadTimeData} from '//resources/js/load_time_data.js';
import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import type {Result, Site} from '../command_bar.mojom-webui.js';
import {Mode, ResultKind} from '../command_bar.mojom-webui.js';
import {i18n, i18nF} from '../i18n.js';
import type {SpaceGlyph} from '../space_glyphs.js';
import '../compass_icon.js';
import type {IconName} from '../compass_icon.js';
import {findSpaceGlyph} from '../space_icons.js';

import {findCommandIcon} from './command_icons.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {CommandBarBrowserProxy} from './browser_proxy.js';

// The command bar: a field, and the browser's results for what's typed in
// it. Enter acts on the selected result, Cmd+Enter (Ctrl+Enter outside
// macOS) opens a suggestion as a new entry, Esc closes. The page stays loaded
// between openings; Open() starts it over. See docs/design/command-bar.md.
export class CompassCommandBarAppElement extends CrLitElement {
  static get is() {
    return 'compass-command-bar-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      aboutPage_: {type: Boolean},
      answer_: {type: String},
      answerDone_: {type: Boolean},
      answerError_: {type: String},
      asked_: {type: String},
      ghostTyped_: {type: String},
      ghost_: {type: String},
      mode_: {type: Number},
      results_: {type: Array},
      selectedIndex_: {type: Number},
      offeredSite_: {type: Object},
      site_: {type: Object},
      enteringSite_: {type: Boolean, reflect: true, attribute: 'entering-site'},
    };
  }

  // Ask in the command bar (docs/design/ai-sidebar.md): "About this page"
  // for the next question, the question asked (empty while there's none, and
  // the results show), and its answer so far.
  protected accessor aboutPage_: boolean = true;
  protected accessor answer_: string = '';
  protected accessor answerDone_: boolean = false;
  protected accessor answerError_: string = '';
  protected accessor asked_: string = '';
  protected accessor mode_: Mode = Mode.kNewEntry;
  protected accessor results_: Result[] = [];
  protected accessor selectedIndex_: number = 0;
  // Searching a site (docs/design/command-bar.md, "Searching a site"): the
  // site Tab would search for the typed text, and the one the field
  // searches; at most one of them is set. |enteringSite_| while Tab's
  // animation plays.
  protected accessor offeredSite_: Site|null = null;
  protected accessor site_: Site|null = null;
  protected accessor enteringSite_: boolean = false;

  private browserProxy_: CommandBarBrowserProxy =
      CommandBarBrowserProxy.getInstance();
  private listenerIds_: number[] = [];

  // What the user typed, without the inline autocompletion.
  private typed_: string = '';
  // The default match's inline autocompletion of |typed_|, if any.
  private completion_: string = '';
  // The completion as the field shows it: never in the field's value, but
  // drawn after the caret (#ghost, app.html.ts), with the typed text it
  // follows. An IME composing in the field, or a Vietnamese keyboard that
  // edits by Backspace and retyping (EVKey), then always edits what was
  // typed (docs/design/command-bar.md, "Input methods"). Empty while there's
  // none to show.
  protected accessor ghostTyped_: string = '';
  protected accessor ghost_: string = '';
  // The arrow keys moved off the first row: the field shows the selected
  // row's text (Result.fillText), as the omnibox does, until the user types
  // or comes back to the first row.
  private filled_: boolean = false;
  // Set by Open(): the browser shows the bubble once the first results for
  // the new text are rendered, so it opens at its final size.
  private showPending_: boolean = false;
  // What was typed before Tab took a site; Backspace in the empty field
  // puts it back.
  private typedBeforeSite_: string = '';
  private enteringTimer_: number = 0;
  // The pointer's screen position at its last event since Open(), or null.
  // Rows that change under a resting pointer get a pointermove without
  // movement, which mustn't select them (docs/design/command-bar.md,
  // "Pointer").
  private pointerPosition_: {x: number, y: number}|null = null;

  override connectedCallback() {
    super.connectedCallback();
    // Follows the window's theme, which follows its space.
    ColorChangeUpdater.forDocument().start();
    // The bubble's backdrop shows through the background (command_bar.html).
    document.documentElement.toggleAttribute(
        'translucent', loadTimeData.getBoolean('translucent'));
    const router = this.browserProxy_.callbackRouter;
    this.listenerIds_ = [
      router.open.addListener(this.onOpen_.bind(this)),
      router.setResults.addListener(this.onSetResults_.bind(this)),
      router.onAnswer.addListener((text: string) => {
        if (this.asked_) {
          this.answer_ = text;
        }
      }),
      router.onAnswerDone.addListener((error: string) => {
        if (this.asked_) {
          this.answerDone_ = true;
          this.answerError_ = error;
        }
      }),
    ];
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    for (const id of this.listenerIds_) {
      this.browserProxy_.callbackRouter.removeListener(id);
    }
    this.listenerIds_ = [];
  }

  private get input_(): HTMLInputElement {
    return this.shadowRoot.querySelector<HTMLInputElement>('#input')!;
  }

  private onOpen_(mode: Mode, text: string, compact: boolean, width: number) {
    // The shorter field and denser rows (app.css).
    this.toggleAttribute('compact', compact);
    // The address field's width when over it, else command_bar.html's; the
    // bubble sizes itself to the page.
    for (const element of [document.documentElement, document.body]) {
      element.style.width = width ? `${width}px` : '';
    }
    this.mode_ = mode;
    this.offeredSite_ = null;
    this.setSite_(null);
    this.typed_ = text;
    this.completion_ = '';
    this.filled_ = false;
    this.results_ = [];
    this.selectedIndex_ = 0;
    this.clearAnswer_();
    this.aboutPage_ = true;
    this.showPending_ = true;
    this.pointerPosition_ = null;
    const input = this.input_;
    input.value = text;
    input.select();
    input.focus();
    this.updateGhost_();
    // Starting from the page's URL, don't complete it into another.
    this.query_(text, text !== '');
  }

  private query_(text: string, preventInlineAutocomplete: boolean) {
    this.browserProxy_.handler.query(
        text, preventInlineAutocomplete, this.site_?.id ?? '');
  }

  private async onSetResults_(
      text: string, siteId: string, results: Result[],
      inlineAutocompletion: string, site: Site|null) {
    if (text !== this.typed_ || siteId !== (this.site_?.id ?? '')) {
      return;
    }
    if (this.site_) {
      // Its color may have come since.
      if (site) {
        this.setSite_(site);
      }
    } else {
      this.offeredSite_ = site;
    }
    // A later pass while the arrows filled the field from a row: that row
    // stays selected if it's still there; otherwise back to the first.
    const filledId =
        this.filled_ ? this.results_[this.selectedIndex_]?.id : undefined;
    this.results_ = results;
    const kept = filledId === undefined ?
        -1 :
        results.findIndex(result => result.id === filledId);
    if (kept > 0) {
      this.selectedIndex_ = kept;
      this.completion_ = inlineAutocompletion;
    } else if (this.filled_) {
      this.selectedIndex_ = 0;
      this.filled_ = false;
      this.completion_ = inlineAutocompletion;
      this.showTyped_();
    } else {
      this.selectedIndex_ = 0;
      // Shown after the typed text while the caret is at its end
      // (updateGhost_()). The field's value isn't touched: an IME may be
      // composing in it.
      this.completion_ = inlineAutocompletion;
      this.updateGhost_();
    }

    if (this.showPending_) {
      this.showPending_ = false;
      await this.updateComplete;
      this.browserProxy_.handler.showUI();
      this.input_.focus();
    }
  }

  protected onInput_(e: InputEvent) {
    // A new line: the results again.
    this.clearAnswer_();
    this.typed_ = this.input_.value;
    this.completion_ = '';
    this.filled_ = false;
    this.updateGhost_();
    // After a deletion, completing would put back what was just deleted.
    this.query_(this.typed_, e.inputType.startsWith('delete'));
  }

  // The caret moved (a click, Left, Home): the completion shows only while
  // it's at the end.
  protected onSelectionchange_() {
    this.updateGhost_();
  }

  protected onKeydown_(e: KeyboardEvent) {
    // Keys an IME is composing with are its own (Enter commits, the arrows
    // pick a candidate): they mustn't act on the results or rewrite the
    // field under the composition.
    if (e.isComposing || e.keyCode === 229) {
      return;
    }
    if (this.asked_) {
      // The answer shows: Enter (or Tab) continues in the chat; Esc closes
      // the bar, as always.
      if (e.key === 'Enter' || e.key === 'Tab') {
        e.preventDefault();
        if (e.key === 'Enter' && !e.isComposing) {
          this.continueInChat_();
        }
      } else if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
        e.preventDefault();
      }
      return;
    }
    switch (e.key) {
      case 'ArrowDown':
      case 'ArrowUp': {
        e.preventDefault();
        const count = this.results_.length;
        if (count) {
          const step = e.key === 'ArrowDown' ? 1 : -1;
          this.selectedIndex_ = (this.selectedIndex_ + step + count) % count;
          this.fillField_();
          this.scrollSelectedIntoView_();
        }
        break;
      }
      case 'Backspace': {
        // Searching a site, in the empty field: back to what was typed.
        if (this.site_ && this.input_.value === '') {
          e.preventDefault();
          this.leaveSite_();
        }
        break;
      }
      case 'Tab': {
        // Focus stays in the field; Tab searches the site the text names,
        // takes the completion to type on, or asks on the "Ask Claude" row.
        e.preventDefault();
        if (!e.shiftKey && !e.altKey && !e.ctrlKey && !e.metaKey) {
          if (this.results_[this.selectedIndex_]?.kind ===
              ResultKind.kAskClaude) {
            this.ask_(this.results_[this.selectedIndex_]!);
          } else if (this.offeredSite_ && !this.site_) {
            this.enterSite_(this.offeredSite_);
          } else {
            this.takeCompletion_();
          }
        }
        break;
      }
      case 'Enter': {
        e.preventDefault();
        const result = this.results_[this.selectedIndex_];
        if (result?.kind === ResultKind.kAskClaude) {
          this.ask_(result);
          break;
        }
        const newEntry = navigator.platform.startsWith('Mac') ? e.metaKey :
                                                                e.ctrlKey;
        this.accept_(result ? result.id : 0, newEntry);
        break;
      }
      case 'ArrowRight':
      case 'End': {
        // At the field's end, takes the shown completion, as the omnibox.
        if (this.ghost_ && !e.shiftKey && !e.altKey && !e.ctrlKey &&
            !e.metaKey) {
          e.preventDefault();
          this.takeCompletion_();
        }
        break;
      }
      case 'Delete': {
        // Removes the shown completion, as deleting it did when it was
        // selected in the field: the first row is then the typed text.
        if (this.ghost_) {
          e.preventDefault();
          this.completion_ = '';
          this.updateGhost_();
          this.query_(this.typed_, true);
        }
        break;
      }
    }
  }

  protected onResultPointermove_(e: PointerEvent) {
    const last = this.pointerPosition_;
    this.pointerPosition_ = {x: e.screenX, y: e.screenY};
    if (!last || (last.x === e.screenX && last.y === e.screenY) ||
        (e.movementX === 0 && e.movementY === 0)) {
      return;
    }
    const index = this.getResultIndex_(e);
    if (index !== -1) {
      this.selectedIndex_ = index;
    }
  }

  protected onResultClick_(e: MouseEvent) {
    if ((e.target as HTMLElement).closest('.about')) {
      // "About this page" on the Ask row: a switch, not the row.
      this.aboutPage_ = !this.aboutPage_;
      this.input_.focus();
      return;
    }
    const index = this.getResultIndex_(e);
    if (index === -1) {
      return;
    }
    const result = this.results_[index]!;
    if (result.kind === ResultKind.kAskClaude) {
      this.ask_(result);
      return;
    }
    this.accept_(result.id, e.metaKey || e.ctrlKey);
  }

  // Asks Claude the row's question; the answer streams in under the field.
  private ask_(result: Result) {
    this.clearAnswer_();
    this.asked_ = result.subtitle;
    this.browserProxy_.handler.ask(
        result.subtitle, this.aboutPage_ && result.aboutPage !== '');
    this.input_.focus();
  }

  private continueInChat_() {
    if (this.asked_) {
      this.browserProxy_.handler.continueInChat();
    }
  }

  protected onContinueClick_() {
    this.continueInChat_();
  }

  protected getAnswerText_(): string {
    if (this.answer_) {
      return this.answer_;
    }
    return this.answerDone_ ? '' : i18n('commandBarAnswering');
  }

  private clearAnswer_() {
    this.asked_ = '';
    this.answer_ = '';
    this.answerDone_ = false;
    this.answerError_ = '';
  }

  protected isAsking_(): boolean {
    return this.asked_ !== '';
  }

  // The "About this page" switch shows on the Ask row when there's a page.
  protected hasAboutPage_(result: Result): boolean {
    return result.kind === ResultKind.kAskClaude && result.aboutPage !== '';
  }

  protected getAboutTitle_(result: Result): string {
    return this.aboutPage_ ?
        i18nF('commandBarAboutPageOn', result.aboutPage) :
        i18n('commandBarAboutPageOff');
  }

  // Shows the completion after the typed text while the field holds just
  // that, caret at its end, and the text fits: past the field's edge the
  // completion wouldn't be seen, and the field would scroll under it.
  private updateGhost_() {
    const input = this.input_;
    const shown = this.completion_ !== '' && !this.filled_ &&
        input.value === this.typed_ &&
        input.selectionStart === this.typed_.length &&
        input.selectionEnd === this.typed_.length &&
        input.scrollWidth <= input.clientWidth;
    this.ghostTyped_ = shown ? this.typed_ : '';
    this.ghost_ = shown ? this.completion_ : '';
  }

  // The typed text, caret at its end, and its completion after it, as the
  // first row (the default match) has them.
  private showTyped_() {
    const input = this.input_;
    if (input.value !== this.typed_) {
      input.value = this.typed_;
    }
    input.setSelectionRange(this.typed_.length, this.typed_.length);
    this.updateGhost_();
  }

  // Up and Down, as the omnibox: the field shows the selected row's text
  // (a search's query, a page's URL; the typed text for rows without one),
  // caret at its end, without querying it; the first row brings back the
  // typed text and its completion. Typing goes on from what the field shows.
  private fillField_() {
    if (this.selectedIndex_ === 0) {
      if (this.filled_) {
        this.filled_ = false;
        this.showTyped_();
      }
      return;
    }
    const input = this.input_;
    input.value =
        this.results_[this.selectedIndex_]?.fillText || this.typed_;
    input.setSelectionRange(input.value.length, input.value.length);
    this.filled_ = true;
    this.updateGhost_();
  }

  // Tab: the shown inline completion becomes typed text, caret at its end;
  // without one, a selected search suggestion fills the field. Then queries
  // the new text, so more words can follow.
  private takeCompletion_() {
    const input = this.input_;
    let text = '';
    if (this.ghost_) {
      text = this.typed_ + this.completion_;
    } else if (this.filled_ && input.value !== this.typed_) {
      // The row the arrows filled the field from.
      text = input.value;
    } else {
      const result = this.results_[this.selectedIndex_];
      if (result?.kind === ResultKind.kSearch &&
          result.title !== this.typed_) {
        text = result.title;
      }
    }
    if (!text) {
      return;
    }
    input.value = text;
    input.setSelectionRange(text.length, text.length);
    this.typed_ = text;
    this.completion_ = '';
    this.filled_ = false;
    this.updateGhost_();
    this.query_(text, false);
  }

  // Tab on a site's name: the field searches it, empty, with the site's chip
  // before it, and the bar glows in its color for a moment.
  private enterSite_(site: Site) {
    this.typedBeforeSite_ = this.typed_;
    this.offeredSite_ = null;
    this.setSite_(site);
    this.typed_ = '';
    this.completion_ = '';
    this.filled_ = false;
    this.results_ = [];
    this.selectedIndex_ = 0;
    const input = this.input_;
    input.value = '';
    this.updateGhost_();
    this.enteringSite_ = false;
    clearTimeout(this.enteringTimer_);
    // A frame later, so the animation starts over.
    requestAnimationFrame(() => {
      this.enteringSite_ = true;
      this.enteringTimer_ =
          setTimeout(() => this.enteringSite_ = false, 900);
    });
    this.query_('', false);
  }

  // Backspace in the empty field: the site goes, and what was typed before
  // Tab comes back.
  private leaveSite_() {
    const text = this.typedBeforeSite_;
    this.setSite_(null);
    this.enteringSite_ = false;
    this.typed_ = text;
    this.completion_ = '';
    this.filled_ = false;
    const input = this.input_;
    input.value = text;
    input.setSelectionRange(text.length, text.length);
    this.updateGhost_();
    this.query_(text, true);
  }

  // The site the field searches, and its color for the chip, the glow and
  // the selected row (app.css).
  private setSite_(site: Site|null) {
    this.site_ = site;
    this.toggleAttribute('site', site !== null);
    const color = site?.hasColor ? site.color : null;
    this.toggleAttribute('site-color', color !== null);
    if (color === null) {
      this.style.removeProperty('--site-color');
      this.style.removeProperty('--site-on-color');
      return;
    }
    const r = (color >> 16) & 0xff;
    const g = (color >> 8) & 0xff;
    const b = color & 0xff;
    this.style.setProperty('--site-color', `rgb(${r} ${g} ${b})`);
    // Text on it: black on light colors, white on dark ones (relative
    // luminance, as WCAG's).
    const channel = (c: number) => {
      const v = c / 255;
      return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
    };
    const luminance =
        0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b);
    this.style.setProperty(
        '--site-on-color', luminance > 0.4 ? 'black' : 'white');
  }

  protected getSiteHint_(): string {
    return this.offeredSite_ && !this.site_ && !this.isAsking_() ?
        i18nF('commandBarSearchSite', this.offeredSite_.name) :
        '';
  }

  private accept_(id: number, newEntry: boolean) {
    this.browserProxy_.handler.accept(id, this.typed_, newEntry);
  }

  private getResultIndex_(e: Event): number {
    const row = (e.target as HTMLElement).closest<HTMLElement>('.result');
    return row ? Number(row.dataset['index']) : -1;
  }

  private async scrollSelectedIntoView_() {
    await this.updateComplete;
    this.shadowRoot.querySelector('.result[selected]')
        ?.scrollIntoView({block: 'nearest'});
  }

  protected getPlaceholder_(): string {
    if (this.site_) {
      return i18nF('commandBarSearchSite', this.site_.name);
    }
    return this.mode_ === Mode.kNewEntry ? i18n('commandBarPlaceholderNew') :
                                           i18n('commandBarPlaceholder');
  }

  protected isSelected_(index: number): boolean {
    return index === this.selectedIndex_;
  }

  protected hasFavicon_(result: Result): boolean {
    return result.iconUrl !== '';
  }

  protected getFaviconUrl_(result: Result): string {
    const params = new URLSearchParams({
      size: '16',
      scaleFactor: `${window.devicePixelRatio}x`,
      pageUrl: result.iconUrl,
      allowGoogleServerFallback: '0',
    });
    return `chrome://favicon2/?${params.toString()}`;
  }

  // A space's symbol (docs/design/spaces.md, "Space icons"); an unknown one
  // (from a later version) shows the glyph.
  protected getSpaceSymbol_(result: Result): SpaceGlyph|null {
    return result.spaceSymbol ? findSpaceGlyph(result.spaceSymbol) : null;
  }

  // A command's symbol (command_icons.ts); null for other rows and for one
  // the page doesn't know, which show the glyph.
  protected getCommandIcon_(result: Result): IconName|null {
    return result.commandSymbol ? findCommandIcon(result.commandSymbol) : null;
  }

  // A search row shows the field's magnifier, not a glyph.
  protected isSearch_(result: Result): boolean {
    return result.kind === ResultKind.kSearch;
  }

  // The icon rows without a favicon or a space icon show.
  protected getGlyph_(result: Result): IconName {
    switch (result.kind) {
      case ResultKind.kSpace:
        return 'spaces';
      case ResultKind.kCommand:
        return 'chevron';
      case ResultKind.kAskClaude:
        return 'ai';
      default:
        return 'globe';
    }
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-command-bar-app': CompassCommandBarAppElement;
  }
}

customElements.define(
    CompassCommandBarAppElement.is, CompassCommandBarAppElement);
