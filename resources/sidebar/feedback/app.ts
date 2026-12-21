// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';
import type {Crash, Draft, State} from '../feedback.mojom-webui.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {FeedbackBrowserProxy} from './browser_proxy.js';

export type Kind = 'bug'|'idea';
export type Status = 'editing'|'sending'|'sent'|'failed';

// compass://compass-feedback (docs/design/analytics.md), in a dialog: "Send
// feedback" (a bug or an idea; a picture of the window only if ticked,
// system info unless unticked) or, after crashes, which of them to send. Nothing leaves until
// Send; "See what's sent" shows the exact report first.
export class CompassFeedbackAppElement extends CrLitElement {
  static get is() {
    return 'compass-feedback-app';
  }

  static override get styles() {
    return getCss();
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      state_: {type: Object},
      kind_: {type: String},
      text_: {type: String},
      contact_: {type: String},
      screenshot_: {type: Boolean},
      system_: {type: Boolean},
      chosen_: {type: Array},
      note_: {type: String},
      preview_: {type: String},
      previewOpen_: {type: Boolean},
      status_: {type: String},
    };
  }

  protected accessor state_: State|null = null;
  protected accessor kind_: Kind = 'bug';
  protected accessor text_: string = '';
  protected accessor contact_: string = '';
  // Both off until the user ticks them.
  protected accessor screenshot_: boolean = false;
  // System info is ticked to start with; the picture isn't.
  protected accessor system_: boolean = true;
  // The crashes to send; none until ticked.
  protected accessor chosen_: string[] = [];
  protected accessor note_: string = '';
  protected accessor preview_: string = '';
  protected accessor previewOpen_: boolean = false;
  protected accessor status_: Status = 'editing';

  private readonly proxy_ = FeedbackBrowserProxy.getInstance();

  override connectedCallback() {
    super.connectedCallback();
    // macOS: the traffic lights sit on the page's top row.
    this.toggleAttribute('mac', navigator.userAgent.includes('Mac OS X'));
    this.load_();
  }

  private async load_() {
    const {state} = await this.proxy_.handler.getState();
    this.state_ = state;
  }

  protected get crashesMode_(): boolean {
    return !!this.state_?.crashesMode;
  }

  protected get canSend_(): boolean {
    if (this.status_ === 'sending' || !this.state_) {
      return false;
    }
    return this.crashesMode_ ? this.chosen_.length > 0 :
                               this.text_.trim().length > 0;
  }

  private draft_(): Draft {
    return {
      kind: this.kind_,
      text: this.text_,
      contact: this.contact_,
      screenshot: this.screenshot_ && !!this.state_?.screenshot,
      system: this.system_,
    };
  }

  // The preview follows the form while it's open.
  private async refreshPreview_() {
    if (!this.previewOpen_) {
      return;
    }
    if (this.crashesMode_) {
      const id = this.chosen_[0] ?? this.state_?.crashes[0]?.id ?? '';
      const {json} = await this.proxy_.handler.previewCrash(id, this.note_);
      this.preview_ = json;
    } else {
      const {json} = await this.proxy_.handler.previewFeedback(this.draft_());
      this.preview_ = json;
    }
  }

  protected onPreviewToggle_(e: Event) {
    this.previewOpen_ = (e.target as HTMLDetailsElement).open;
    this.refreshPreview_();
  }

  protected onKindClick_(e: Event) {
    this.kind_ = (e.currentTarget as HTMLElement).dataset['kind'] as Kind;
    this.refreshPreview_();
  }

  protected onTextInput_(e: Event) {
    this.text_ = (e.target as HTMLTextAreaElement).value;
    this.refreshPreview_();
  }

  protected onContactInput_(e: Event) {
    this.contact_ = (e.target as HTMLInputElement).value;
    this.refreshPreview_();
  }

  protected onScreenshotChange_(e: Event) {
    this.screenshot_ = (e.target as HTMLInputElement).checked;
    this.refreshPreview_();
  }

  protected onSystemChange_(e: Event) {
    this.system_ = (e.target as HTMLInputElement).checked;
    this.refreshPreview_();
  }

  protected onCrashChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const id = input.dataset['id']!;
    this.chosen_ = input.checked ? [...this.chosen_, id] :
                                   this.chosen_.filter(c => c !== id);
    this.refreshPreview_();
  }

  protected onNoteInput_(e: Event) {
    this.note_ = (e.target as HTMLTextAreaElement).value;
    this.refreshPreview_();
  }

  // Sent, or sending failed: the card says so.
  protected get finished_(): boolean {
    return this.status_ === 'sent' || this.status_ === 'failed';
  }

  // The crashed process, as the prompt names it.
  protected processLabel_(process: string): string {
    switch (process) {
      case 'browser':
        return i18n('feedbackCrashBrowser');
      case 'renderer':
      case 'extension':
        return i18n('feedbackCrashPage');
      case 'gpu':
        return i18n('feedbackCrashGpu');
      default:
        return i18n('feedbackCrashOther');
    }
  }

  protected isChosen_(crash: Crash): boolean {
    return this.chosen_.includes(crash.id);
  }

  protected crashTime_(crash: Crash): string {
    return new Date(crash.time).toLocaleString(
        undefined, {dateStyle: 'medium', timeStyle: 'short'});
  }

  protected async onSendClick_() {
    if (!this.canSend_) {
      return;
    }
    this.status_ = 'sending';
    const {ok} = this.crashesMode_ ?
        await this.proxy_.handler.sendCrashes(this.chosen_, this.note_) :
        await this.proxy_.handler.sendFeedback(this.draft_());
    this.status_ = ok ? 'sent' : 'failed';
  }

  protected onCloseClick_() {
    this.proxy_.handler.close();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'compass-feedback-app': CompassFeedbackAppElement;
  }
}

customElements.define(
    CompassFeedbackAppElement.is, CompassFeedbackAppElement);
