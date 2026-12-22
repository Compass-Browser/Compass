// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {CrLitElement} from '//resources/lit/v3_0/lit.rollup.js';

import {i18n} from '../i18n.js';
import type {Crash, Draft, State} from '../feedback.mojom-webui.js';

import {getCss} from './app.css.js';
import {getHtml} from './app.html.js';
import {FeedbackBrowserProxy} from './browser_proxy.js';
import {joinPictures, readPicture} from './pictures.js';

// The user's own images in a report, at most.
const MAX_IMAGES = 4;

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
      images_: {type: Array},
      imageFailed_: {type: Boolean},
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
  // The user's own images, as data: URLs: picked, pasted or dropped.
  protected accessor images_: string[] = [];
  protected accessor imageFailed_: boolean = false;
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
    document.addEventListener('paste', e => this.onPaste_(e));
    document.addEventListener('dragover', e => this.onDragOver_(e));
    document.addEventListener('drop', e => this.onDrop_(e));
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

  protected get canAddImages_(): boolean {
    return !!this.state_ && !this.crashesMode_ &&
        this.status_ === 'editing' && this.images_.length < MAX_IMAGES;
  }

  protected onAddImagesClick_() {
    this.shadowRoot.querySelector<HTMLInputElement>('#imageFiles')!.click();
  }

  protected onImageFilesChange_(e: Event) {
    const input = e.target as HTMLInputElement;
    const files = Array.from(input.files ?? []);
    // The same file can be picked again.
    input.value = '';
    this.addImages_(files);
  }

  protected onRemoveImageClick_(e: Event) {
    const index = Number((e.currentTarget as HTMLElement).dataset['index']);
    this.images_ = this.images_.filter((_, i) => i !== index);
  }

  private onPaste_(e: ClipboardEvent) {
    const files = Array.from(e.clipboardData?.files ?? [])
                      .filter(file => file.type.startsWith('image/'));
    if (files.length && this.canAddImages_) {
      e.preventDefault();
      this.addImages_(files);
    }
  }

  // Files never replace the form, taken or not.
  private onDragOver_(e: DragEvent) {
    if (e.dataTransfer?.types.includes('Files')) {
      e.preventDefault();
      e.dataTransfer.dropEffect = this.canAddImages_ ? 'copy' : 'none';
    }
  }

  private onDrop_(e: DragEvent) {
    if (e.dataTransfer?.types.includes('Files')) {
      e.preventDefault();
      if (this.canAddImages_) {
        this.addImages_(Array.from(e.dataTransfer.files));
      }
    }
  }

  private async addImages_(files: File[]) {
    this.imageFailed_ = false;
    for (const file of files) {
      try {
        const image = await readPicture(file);
        if (!this.canAddImages_) {
          return;
        }
        this.images_ = [...this.images_, image];
      } catch {
        this.imageFailed_ = true;
      }
    }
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
        await this.sendFeedback_();
    this.status_ = ok ? 'sent' : 'failed';
  }

  private async sendFeedback_(): Promise<{ok: boolean}> {
    const draft = this.draft_();
    let picture: number[] = [];
    if (this.images_.length) {
      const shot = draft.screenshot ? [this.state_!.screenshot] : [];
      try {
        picture = await joinPictures([...shot, ...this.images_]);
      } catch {
        return {ok: false};
      }
    }
    return this.proxy_.handler.sendFeedback(draft, picture);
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
